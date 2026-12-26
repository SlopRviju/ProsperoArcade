// license:BSD-3-Clause
//============================================================
//
//  ps5dir.cpp - directory enumeration for the PS5
//
//  Replaces posixdir.cpp.  libc's opendir/readdir, and even
//  the POSIX getdents, are null imports in a title, and MAME
//  builds its list of available systems by enumerating the ROM
//  paths, so directories are read with sceKernelOpen and
//  sceKernelGetdents, which payloads and titles may both use.
//
//============================================================

#include "osdcore.h"
#include "osdfile.h"
#include "util/strformat.h"

#include "ps5sys.h"

#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>


namespace osd {

namespace {

class ps5_directory : public osd::directory
{
public:
	ps5_directory() = default;

	virtual ~ps5_directory() override
	{
		if (m_fd >= 0)
			sceKernelClose(m_fd);
	}

	virtual const entry *read() override;

	bool open_impl(std::string const &dirname)
	{
		m_path = dirname;
		m_fd = sceKernelOpen(m_path.c_str(), O_RDONLY | O_DIRECTORY, 0);
		return m_fd >= 0;
	}

private:
	static constexpr int BUFFER_SIZE = 0x10000;  // getdents wants a block-sized multiple

	bool fill();

	int m_fd = -1;
	std::string m_path;
	std::unique_ptr<char[]> m_buffer = std::make_unique<char[]>(BUFFER_SIZE);
	int m_length = 0;
	int m_offset = 0;
	entry m_entry;
	std::string m_name;
};


bool ps5_directory::fill()
{
	m_offset = 0;
	m_length = sceKernelGetdents(m_fd, m_buffer.get(), BUFFER_SIZE);
	return m_length > 0;
}


const osd::directory::entry *ps5_directory::read()
{
	for (;;)
	{
		if ((m_offset >= m_length) && !fill())
			return nullptr;

		auto const *const dent = reinterpret_cast<struct dirent const *>(m_buffer.get() + m_offset);
		if (!dent->d_reclen)
		{
			m_length = 0;
			continue;
		}
		m_offset += dent->d_reclen;
		if (!dent->d_fileno)
			continue;  // deleted entry

		m_name.assign(dent->d_name, dent->d_namlen);
		m_entry.name = m_name.c_str();

		struct stat st;
		bool const stat_err = sceKernelStat(util::string_format("%s/%s", m_path, m_name).c_str(), &st) != 0;

		switch (dent->d_type)
		{
		case DT_DIR:
			m_entry.type = entry::entry_type::DIR;
			break;
		case DT_REG:
			m_entry.type = entry::entry_type::FILE;
			break;
		case DT_UNKNOWN:
		case DT_LNK:
			if (stat_err)
				m_entry.type = entry::entry_type::OTHER;
			else if (S_ISDIR(st.st_mode))
				m_entry.type = entry::entry_type::DIR;
			else
				m_entry.type = entry::entry_type::FILE;
			break;
		default:
			m_entry.type = entry::entry_type::OTHER;
			break;
		}
		m_entry.size = stat_err ? 0 : std::uint64_t(st.st_size);
		m_entry.last_modified = std::chrono::system_clock::from_time_t(stat_err ? 0 : st.st_mtime);
		return &m_entry;
	}
}

} // anonymous namespace


//============================================================
//  osd::directory::open
//============================================================

directory::ptr directory::open(std::string const &dirname)
{
	std::unique_ptr<ps5_directory> dir;
	try { dir.reset(new ps5_directory); }
	catch (...) { return nullptr; }

	if (!dir->open_impl(dirname))
		return nullptr;

	return ptr(std::move(dir));
}

} // namespace osd


//============================================================
//  osd_subst_env - expand $VAR and ${VAR}
//============================================================

std::string osd_subst_env(std::string_view src)
{
	std::string result;
	std::size_t pos = 0;

	while (pos < src.length())
	{
		if (src[pos] != '$')
		{
			result.push_back(src[pos++]);
			continue;
		}

		std::size_t start = pos + 1;
		std::size_t end;
		std::size_t next;
		if ((start < src.length()) && (src[start] == '{'))
		{
			end = src.find('}', ++start);
			if (end == std::string_view::npos)
			{
				result.append(src.substr(pos));
				break;
			}
			next = end + 1;
		}
		else
		{
			end = start;
			while ((end < src.length()) && ((src[end] == '_') || std::isalnum(uint8_t(src[end]))))
				++end;
			next = end;
		}

		if (end == start)
		{
			result.push_back('$');
			pos = start;
			continue;
		}

		std::string const name(src.substr(start, end - start));
		if (char const *const value = std::getenv(name.c_str()))
			result.append(value);
		pos = next;
	}

	return result;
}
