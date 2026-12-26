// license:BSD-3-Clause
//============================================================
//
//  ps5lib.cpp - low level OS routines for the PS5
//
//============================================================

#include "osdcore.h"
#include "modules/lib/osdlib.h"

#include "modules/file/posixfile.h"

#include "osdps5.h"
#include "ps5sys.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

#include <dlfcn.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <unistd.h>


//============================================================
//  environment and process
//============================================================

const char *osd_getenv(const char *name)
{
	return getenv(name);
}


int osd_setenv(const char *name, const char *value, int overwrite)
{
	return setenv(name, value, overwrite);
}


void osd_process_kill()
{
	kill(getpid(), SIGKILL);
}


int osd_getpid() noexcept
{
	return getpid();
}


void osd_break_into_debugger(const char *message)
{
	std::printf("Ignoring MAME exception: %s\n", message);
}


std::pair<std::error_condition, unsigned> osd_get_cache_line_size() noexcept
{
	// Zen 2
	return std::make_pair(std::error_condition(), 64U);
}


//============================================================
//  clipboard - there is no clipboard on the console
//============================================================

std::string osd_get_clipboard_text() noexcept
{
	return std::string();
}


std::error_condition osd_set_clipboard_text(std::string_view text) noexcept
{
	return std::errc::not_supported;
}


//============================================================
//  pseudo terminals - not available to payloads
//============================================================

bool posix_check_ptty_path(std::string const &path) noexcept
{
	return false;
}


std::error_condition posix_open_ptty(std::uint32_t openflags, osd_file::ptr &file, std::uint64_t &filesize, std::string &name) noexcept
{
	return std::errc::not_supported;
}


namespace osd {

namespace {

class dynamic_module_ps5_impl : public dynamic_module
{
public:
	dynamic_module_ps5_impl(std::vector<std::string> &&libraries) : m_libraries(std::move(libraries))
	{
	}

	virtual ~dynamic_module_ps5_impl() override
	{
		if (m_module)
			dlclose(m_module);
	}

protected:
	virtual generic_fptr_t get_symbol_address(char const *symbol) override
	{
		if (m_module)
			return reinterpret_cast<generic_fptr_t>(dlsym(m_module, symbol));

		for (auto const &library : m_libraries)
		{
			void *const module = dlopen(library.c_str(), RTLD_LAZY);
			if (!module)
				continue;

			generic_fptr_t const function = reinterpret_cast<generic_fptr_t>(dlsym(module, symbol));
			if (function)
			{
				m_module = module;
				return function;
			}
			dlclose(module);
		}
		return nullptr;
	}

private:
	std::vector<std::string> m_libraries;
	void *m_module = nullptr;
};

} // anonymous namespace


bool invalidate_instruction_cache(void const *start, std::size_t size) noexcept
{
	char const *const begin(reinterpret_cast<char const *>(start));
	char const *const end(begin + size);
	__builtin___clear_cache(const_cast<char *>(begin), const_cast<char *>(end));
	return true;
}


//============================================================
//  virtual memory and JIT
//
//  Executable memory comes from the kernel's JIT shared memory:
//  its executable handle may only be mapped read/execute and its
//  alias handle read/write.  The DRC cache works in W^X mode
//  (RWX is refused below), and switching a range between
//  writable and executable maps the matching handle over the same
//  addresses, so generated code keeps one address throughout.
//============================================================

namespace {

constexpr std::size_t PAGE_SIZE_PS5 = 0x4000;

struct jit_region
{
	std::uintptr_t base;
	std::size_t size;
	int exec_handle;
	int write_handle;
	// true when sceKernelJitMapSharedMemory accepted PROT_READ|PROT_WRITE|PROT_EXEC
	// on the exec handle, so the whole region is already RWX and the write/execute
	// flip is a no-op
	bool rwx;
};

std::mutex s_jit_lock;
std::vector<jit_region> s_jit_regions;


int to_prot(unsigned access)
{
	int prot = PROT_NONE;
	if (access & virtual_memory_allocation::READ)
		prot |= PROT_READ;
	if (access & virtual_memory_allocation::WRITE)
		prot |= PROT_WRITE;
	if (access & virtual_memory_allocation::EXECUTE)
		prot |= PROT_EXEC;
	return prot;
}


// the step of the last JIT setup that failed and its error code, for the
// probe's report
char const *s_jit_failed_step = nullptr;
int s_jit_error = 0;

bool jit_failed(char const *step, int error)
{
	// MAME ignores a failed protection change and would then run code from
	// a page that is not executable, so every failure goes to the klog
	static std::atomic<int> s_reported(0);
	if (s_reported++ < 16)
		ps5_log("ProsperoArcade: JIT: %s failed (0x%08x)\n", step, unsigned(error));

	s_jit_failed_step = step;
	s_jit_error = error;
	return false;
}


// map a JIT region's handle over [address, address + size).  The PS5 kernel
// refuses MAP_FIXED when the existing mapping comes from a different handle,
// so the sub-range is unmapped first and then remapped from the correct view.
// When the region was created in RWX mode the flip is a no-op.
bool jit_map(jit_region const &region, void *address, std::size_t size, unsigned access)
{
	if (region.rwx)
		return true;

	std::int64_t const offset = std::uintptr_t(address) - region.base;
	if (!access)
		return !sceKernelMprotect(address, size, PROT_NONE);

	bool const exec = access & virtual_memory_allocation::EXECUTE;
	int const handle = exec ? region.exec_handle : region.write_handle;
	int const prot = exec ? (PROT_READ | PROT_EXEC) : to_prot(access);

	(void)sceKernelMunmap(address, size);

	void *result = nullptr;
	int const err = sceKernelMmap(address, size, prot, MAP_SHARED | MAP_FIXED, handle, offset, &result);
	if (err)
		return jit_failed(exec ? "sceKernelMmap (read/execute)" : "sceKernelMmap (read/write)", err);
	if (result != address)
		return jit_failed("sceKernelMmap (address moved)", 0);
	return true;
}


// create a JIT region of [size] bytes.  Preferred layout is a single RWX
// mapping of the exec handle (the DRC cache then skips the W^X flip); when
// the kernel refuses RWX, fall back to a read/write alias and the W^X flip
// path.
bool jit_create(std::size_t size, jit_region &region)
{
	region.exec_handle = region.write_handle = -1;
	region.rwx = false;
	int err = sceKernelJitCreateSharedMemory("ProsperoArcade", size, PROT_READ | PROT_WRITE | PROT_EXEC, &region.exec_handle);
	if (err)
		return jit_failed("sceKernelJitCreateSharedMemory", err);

	void *base = nullptr;
	err = sceKernelJitMapSharedMemory(region.exec_handle, PROT_READ | PROT_WRITE | PROT_EXEC, &base);
	if (!err)
	{
		region.rwx = true;
		region.base = std::uintptr_t(base);
		region.size = size;
		ps5_log("ProsperoArcade: JIT: RWX mapping accepted at %p\n", base);
		return true;
	}

	ps5_log("ProsperoArcade: JIT: RWX mapping refused (0x%08x), falling back to W^X\n", unsigned(err));

	err = sceKernelJitCreateAliasOfSharedMemory(region.exec_handle, PROT_READ | PROT_WRITE, &region.write_handle);
	if (err)
	{
		sceKernelClose(region.exec_handle);
		return jit_failed("sceKernelJitCreateAliasOfSharedMemory", err);
	}

	base = nullptr;
	err = sceKernelJitMapSharedMemory(region.write_handle, PROT_READ | PROT_WRITE, &base);
	if (err)
	{
		sceKernelClose(region.write_handle);
		sceKernelClose(region.exec_handle);
		return jit_failed("sceKernelJitMapSharedMemory (alias, read/write)", err);
	}
	region.base = std::uintptr_t(base);
	region.size = size;
	return true;
}


void jit_destroy(jit_region const &region)
{
	sceKernelMunmap(reinterpret_cast<void *>(region.base), region.size);
	if (region.write_handle >= 0)
		sceKernelClose(region.write_handle);
	sceKernelClose(region.exec_handle);
}


bool find_jit_region(void const *address, jit_region &region)
{
	std::lock_guard<std::mutex> guard(s_jit_lock);
	for (jit_region const &candidate : s_jit_regions)
	{
		if ((std::uintptr_t(address) >= candidate.base) && (std::uintptr_t(address) < (candidate.base + candidate.size)))
		{
			region = candidate;
			return true;
		}
	}
	return false;
}

} // anonymous namespace


void *virtual_memory_allocation::do_alloc(std::initializer_list<std::size_t> blocks, unsigned intent, std::size_t &size, std::size_t &page_size) noexcept
{
	std::size_t s(0);
	for (std::size_t b : blocks)
		s += (b + PAGE_SIZE_PS5 - 1) / PAGE_SIZE_PS5;
	s *= PAGE_SIZE_PS5;
	if (!s)
		return nullptr;

	if (intent & EXECUTE)
	{
		jit_region region;
		if (jit_create(s, region))
		{
			{
				std::lock_guard<std::mutex> guard(s_jit_lock);
				s_jit_regions.push_back(region);
			}
			ps5_log("ProsperoArcade: JIT: %u KB of code cache at %p\n", unsigned(s >> 10), reinterpret_cast<void *>(region.base));
			size = s;
			page_size = PAGE_SIZE_PS5;
			return reinterpret_cast<void *>(region.base);
		}
		ps5_log("ProsperoArcade: JIT: no JIT memory for a %u KB code cache, executable pages will be refused\n", unsigned(s >> 10));
	}

	void *result = nullptr;
	if (sceKernelMmap(nullptr, s, PROT_NONE, MAP_ANON | MAP_PRIVATE, -1, 0, &result))
		return nullptr;
	size = s;
	page_size = PAGE_SIZE_PS5;
	return result;
}


void virtual_memory_allocation::do_free(void *start, std::size_t size) noexcept
{
	{
		std::lock_guard<std::mutex> guard(s_jit_lock);
		auto const found = std::find_if(
				s_jit_regions.begin(),
				s_jit_regions.end(),
				[start] (jit_region const &region) { return region.base == std::uintptr_t(start); });
		if (found != s_jit_regions.end())
		{
			jit_destroy(*found);
			s_jit_regions.erase(found);
			return;
		}
	}
	sceKernelMunmap(start, size);
}


bool virtual_memory_allocation::do_set_access(void *start, std::size_t size, unsigned access) noexcept
{
	jit_region region;
	if (find_jit_region(start, region))
	{
		// With an RWX mapping any access combination is already satisfied; the
		// drc_cache will take the fast path (m_rwx) and never flip pages.
		// Otherwise W and X cannot coexist and the caller must flip.
		if (region.rwx)
			return true;
		if ((access & WRITE) && (access & EXECUTE))
			return false;
		return jit_map(region, start, size, access);
	}

	// ordinary memory never becomes executable
	if (access & EXECUTE)
		return false;
	return !sceKernelMprotect(start, size, to_prot(access));
}


dynamic_module::ptr dynamic_module::open(std::vector<std::string> &&names)
{
	return std::make_unique<dynamic_module_ps5_impl>(std::move(names));
}

} // namespace osd


//============================================================
//  ps5_jit_probe - can generated code run here?
//
//  Creates a small JIT region, writes "mov eax, 0x50533521; ret"
//  through the writable view, switches it to executable at the
//  same address and calls it.  Only when every step works does
//  MAME use its native recompilers; otherwise it falls back to
//  the C back end (drc_use_c).
//============================================================

bool ps5_jit_probe(std::string &report)
{
	using namespace osd;

	s_jit_failed_step = nullptr;
	s_jit_error = 0;

	// same shape as a drc_cache: a large region (the MIPS III cache is 40 MB),
	// all of it read/write, and the code after the 128 KB data area
	// switched to read/execute at a non-zero offset
	constexpr std::size_t PROBE_SIZE = 48 * 1024 * 1024;
	constexpr std::size_t PROBE_CODE_OFFSET = 128 * 1024;

	jit_region region;
	bool ok = jit_create(PROBE_SIZE, region);
	if (ok)
	{
		auto *const base = reinterpret_cast<std::uint8_t *>(region.base);
		std::uint8_t *const code = base + PROBE_CODE_OFFSET;

		// With an RWX region the base is already writable AND executable; the
		// writable-only step is only meaningful in the W^X fallback path.
		if (!region.rwx)
			ok = jit_map(region, base, PROBE_SIZE, osd::virtual_memory_allocation::READ_WRITE);
		if (ok)
		{
			static std::uint8_t const opcodes[] = { 0xb8, 0x21, 0x35, 0x53, 0x50, 0xc3 };
			std::memcpy(code, opcodes, sizeof(opcodes));
			if (!region.rwx)
				ok = jit_map(region, code, PAGE_SIZE_PS5, osd::virtual_memory_allocation::READ_EXECUTE);
		}
		if (ok)
		{
			auto const function = reinterpret_cast<std::uint32_t (*)()>(code);
			ok = function() == 0x50533521U;
			if (!ok)
				jit_failed("generated code returned a wrong value", 0);
		}
		if (ok && !region.rwx)
			ok = jit_map(region, code, PAGE_SIZE_PS5, osd::virtual_memory_allocation::READ_WRITE);

		jit_destroy(region);
	}

	char buffer[160];
	if (ok)
		std::snprintf(buffer, sizeof(buffer), "ok");
	else
		std::snprintf(buffer, sizeof(buffer), "%s failed (0x%08x)", s_jit_failed_step ? s_jit_failed_step : "?", unsigned(s_jit_error));
	report = buffer;
	return ok;
}
