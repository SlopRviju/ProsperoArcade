/*
 * MAME for PS5 - runtime for the title (eboot.bin) build
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A title is started by the system loader rather than by an ELF loader, so
 * it brings its own entry point:
 *
 *   - _start: reads argc/argv from the process parameters, sets the IEEE
 *     floating point state (titles start with flush-to-zero and
 *     denormals-are-zero on), initialises libc, runs the constructors and
 *     main, and ends the process through libc's exit;
 *   - a heap in direct memory: MAME allocates hundreds of megabytes and a
 *     title's private libc heap is small, so malloc and friends are wrapped
 *     (--wrap=...) onto a libc mspace created over mapped direct memory.
 *     Blocks libc allocated itself (strdup, getcwd(NULL)...) still go back
 *     to libc, by address.
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>

typedef void (*initializer_t)(void);
typedef void *SceLibcMspace;

/* tells the OSD (src/osd/ps5/ps5main.cpp) it runs as a title */
int ps5_title_build = 1;

/* libc / libkernel imports */
void _init_env(void *process_parameters);
int atexit(void (*callback)(void));
void exit(int status) __attribute__((noreturn));
int main(int argc, char **argv, char **envp);

size_t sceKernelGetDirectMemorySize(void);
int sceKernelAllocateMainDirectMemory(size_t size, size_t alignment, int memory_type, intptr_t *physical_address);
int sceKernelMapDirectMemory(void **address, size_t size, int protection, int flags, intptr_t physical_address, size_t alignment);

SceLibcMspace sceLibcMspaceCreate(const char *name, void *base, size_t capacity, unsigned int flags);
void *sceLibcMspaceMalloc(SceLibcMspace msp, size_t size);
void sceLibcMspaceFree(SceLibcMspace msp, void *ptr);
void *sceLibcMspaceCalloc(SceLibcMspace msp, size_t count, size_t size);
void *sceLibcMspaceRealloc(SceLibcMspace msp, void *ptr, size_t size);
void *sceLibcMspaceMemalign(SceLibcMspace msp, size_t alignment, size_t size);
int sceLibcMspacePosixMemalign(SceLibcMspace msp, void **ptr, size_t alignment, size_t size);
size_t sceLibcMspaceMallocUsableSize(void *ptr);

void *__real_malloc(size_t size);
void __real_free(void *ptr);
void *__real_calloc(size_t count, size_t size);
void *__real_realloc(void *ptr, size_t size);
size_t __real_malloc_usable_size(void *ptr);

extern initializer_t __preinit_array_start[] __attribute__((weak));
extern initializer_t __preinit_array_end[] __attribute__((weak));
extern initializer_t __init_array_start[] __attribute__((weak));
extern initializer_t __init_array_end[] __attribute__((weak));
extern initializer_t __fini_array_start[] __attribute__((weak));
extern initializer_t __fini_array_end[] __attribute__((weak));


/*--------------------------------------------------------------------------
 *  heap
 *------------------------------------------------------------------------*/

#define HEAP_ALIGN        0x200000ULL
#define HEAP_MAX          (6ULL << 30)   /* never more than this */
#define HEAP_MIN          (256ULL << 20) /* give up below this */
#define HEAP_RESERVE      (1ULL << 30)   /* left for VideoOut, AudioOut, system */
#define MEMORY_TYPE_WB    0              /* write-back, CPU cached */
#define PROT_CPU_RW       0x03

static SceLibcMspace s_heap;
static uintptr_t s_heap_begin;
static uintptr_t s_heap_end;
static volatile int s_heap_state; /* 0 untouched, 1 creating, 2 ready, 3 failed */

static void heap_create(void)
{
	size_t total = sceKernelGetDirectMemorySize();
	size_t size = total > HEAP_RESERVE ? total - HEAP_RESERVE : 0;
	if (size > HEAP_MAX)
		size = HEAP_MAX;
	size &= ~(HEAP_ALIGN - 1);

	for (; size >= HEAP_MIN; size = (size / 2) & ~(HEAP_ALIGN - 1))
	{
		intptr_t phys = 0;
		void *base = 0;
		if (sceKernelAllocateMainDirectMemory(size, HEAP_ALIGN, MEMORY_TYPE_WB, &phys))
			continue;
		if (sceKernelMapDirectMemory(&base, size, PROT_CPU_RW, 0, phys, HEAP_ALIGN))
			continue;
		s_heap = sceLibcMspaceCreate("mame heap", base, size, 0);
		if (s_heap)
		{
			s_heap_begin = (uintptr_t)base;
			s_heap_end = (uintptr_t)base + size;
			return;
		}
	}
}

static int heap_ready(void)
{
	if (__builtin_expect(s_heap_state == 2, 1))
		return 1;
	if (s_heap_state == 3)
		return 0;

	/* the first allocation happens before any thread exists */
	if (__sync_bool_compare_and_swap(&s_heap_state, 0, 1))
	{
		heap_create();
		s_heap_state = s_heap ? 2 : 3;
	}
	while (s_heap_state == 1)
		;
	return s_heap_state == 2;
}

static int heap_owns(void const *ptr)
{
	return ((uintptr_t)ptr >= s_heap_begin) && ((uintptr_t)ptr < s_heap_end);
}

void *__wrap_malloc(size_t size)
{
	return heap_ready() ? sceLibcMspaceMalloc(s_heap, size) : __real_malloc(size);
}

void __wrap_free(void *ptr)
{
	if (!ptr)
		return;
	if (heap_owns(ptr))
		sceLibcMspaceFree(s_heap, ptr);
	else
		__real_free(ptr);
}

void *__wrap_calloc(size_t count, size_t size)
{
	return heap_ready() ? sceLibcMspaceCalloc(s_heap, count, size) : __real_calloc(count, size);
}

void *__wrap_realloc(void *ptr, size_t size)
{
	if (!ptr)
		return __wrap_malloc(size);
	if (heap_owns(ptr))
		return sceLibcMspaceRealloc(s_heap, ptr, size);
	if (!heap_ready())
		return __real_realloc(ptr, size);

	/* move a libc block into the heap */
	void *const moved = sceLibcMspaceMalloc(s_heap, size);
	if (moved)
	{
		size_t const old_size = __real_malloc_usable_size(ptr);
		memcpy(moved, ptr, old_size < size ? old_size : size);
		__real_free(ptr);
	}
	return moved;
}

void *__wrap_memalign(size_t alignment, size_t size)
{
	return heap_ready() ? sceLibcMspaceMemalign(s_heap, alignment, size) : 0;
}

void *__wrap_aligned_alloc(size_t alignment, size_t size)
{
	return __wrap_memalign(alignment, size);
}

int __wrap_posix_memalign(void **ptr, size_t alignment, size_t size)
{
	/* not sceLibcMspacePosixMemalign: a title may not be given it */
	void *const memory = heap_ready() ? sceLibcMspaceMemalign(s_heap, alignment, size) : 0;
	if (!memory)
		return ENOMEM;
	*ptr = memory;
	return 0;
}

size_t __wrap_malloc_usable_size(void *ptr)
{
	if (!ptr)
		return 0;
	return heap_owns(ptr) ? sceLibcMspaceMallocUsableSize(ptr) : __real_malloc_usable_size(ptr);
}


/*--------------------------------------------------------------------------
 *  directories
 *
 *  libc's opendir/readdir, and the POSIX getdents/open behind them, are
 *  null imports in a title, and MAME finds its available systems by listing
 *  the ROM paths (Lua's lfs and libc++'s std::filesystem list directories
 *  too).  These use the sceKernel calls PS5_Vulkan's libc.prx imports;
 *  make_title.sh binds libc's names to them with --defsym, so nothing is
 *  exported.
 *------------------------------------------------------------------------*/

#include <dirent.h>
#include <fcntl.h>

int sceKernelOpen(char const *path, int flags, unsigned short mode);
int sceKernelClose(int fd);
int sceKernelGetdents(int fd, char *buffer, int size);
long sceKernelLseek(int fd, long offset, int whence);
void *__wrap_malloc(size_t size);

#define TITLE_DIR_BUFFER 0x10000

struct title_dir
{
	int fd;
	int length;
	int offset;
	char buffer[TITLE_DIR_BUFFER];
};

DIR *title_fdopendir(int fd)
{
	struct title_dir *const dir = (struct title_dir *)__wrap_malloc(sizeof(*dir));
	if (!dir)
	{
		errno = ENOMEM;
		return 0;
	}
	dir->fd = fd;
	dir->length = 0;
	dir->offset = 0;
	return (DIR *)dir;
}

DIR *title_opendir(char const *path)
{
	int const fd = sceKernelOpen(path, O_RDONLY | O_DIRECTORY, 0);
	if (fd < 0)
	{
		errno = ENOENT;
		return 0;
	}
	DIR *const dir = title_fdopendir(fd);
	if (!dir)
		sceKernelClose(fd);
	return dir;
}

struct dirent *title_readdir(DIR *handle)
{
	struct title_dir *const dir = (struct title_dir *)handle;
	for (;;)
	{
		if (dir->offset >= dir->length)
		{
			dir->offset = 0;
			dir->length = sceKernelGetdents(dir->fd, dir->buffer, TITLE_DIR_BUFFER);
			if (dir->length <= 0)
				return 0;
		}

		struct dirent *const entry = (struct dirent *)(dir->buffer + dir->offset);
		if (!entry->d_reclen)
		{
			dir->length = 0;
			continue;
		}
		dir->offset += entry->d_reclen;
		if (entry->d_fileno)
			return entry;
	}
}

int title_closedir(DIR *handle)
{
	struct title_dir *const dir = (struct title_dir *)handle;
	int const result = sceKernelClose(dir->fd);
	__wrap_free(dir);
	return result ? -1 : 0;
}

void title_rewinddir(DIR *handle)
{
	struct title_dir *const dir = (struct title_dir *)handle;
	sceKernelLseek(dir->fd, 0, 0 /* SEEK_SET */);
	dir->length = 0;
	dir->offset = 0;
}

int title_dirfd(DIR *handle)
{
	return ((struct title_dir *)handle)->fd;
}


/*--------------------------------------------------------------------------
 *  zstd trace hooks
 *
 *  zstd references these weakly; a weak import no system module exports is
 *  refused by the title converter, so they are defined here with tracing
 *  off (a zero context disables it).
 *------------------------------------------------------------------------*/

unsigned long long ZSTD_trace_compress_begin(void const *cctx) { (void)cctx; return 0; }
void ZSTD_trace_compress_end(unsigned long long ctx, void const *trace) { (void)ctx; (void)trace; }
unsigned long long ZSTD_trace_decompress_begin(void const *dctx) { (void)dctx; return 0; }
void ZSTD_trace_decompress_end(unsigned long long ctx, void const *trace) { (void)ctx; (void)trace; }


/*--------------------------------------------------------------------------
 *  entry point
 *------------------------------------------------------------------------*/

static void run_forward(initializer_t *first, initializer_t *last)
{
	if (!first || !last)
		return;
	while (first != last)
		(*first++)();
}

static void run_reverse(initializer_t *first, initializer_t *last)
{
	if (!first || !last)
		return;
	while (last != first)
		(*--last)();
}

static void run_finalizers(void)
{
	run_reverse(__fini_array_start, __fini_array_end);
}

static void set_ieee_fp(void)
{
	/* clear flush-to-zero (bit 15) and denormals-are-zero (bit 6) */
	unsigned int mxcsr;
	__asm__ volatile("stmxcsr %0" : "=m"(mxcsr));
	mxcsr &= ~((1U << 15) | (1U << 6));
	__asm__ volatile("ldmxcsr %0" : : "m"(mxcsr));
}

__attribute__((noreturn, visibility("default")))
void _start(void *process_parameters, void (*loader_teardown)(void))
{
	int const argc = *(int const *)process_parameters;
	char **const argv = (char **)((uint8_t *)process_parameters + sizeof(uint64_t));

	set_ieee_fp();
	_init_env(process_parameters);
	if (loader_teardown)
		atexit(loader_teardown);
	atexit(run_finalizers);

	run_forward(__preinit_array_start, __preinit_array_end);
	run_forward(__init_array_start, __init_array_end);

	exit(main(argc, argv, 0));
}
