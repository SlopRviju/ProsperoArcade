// license:BSD-3-Clause
//============================================================
//
//  ps5front.cpp - the frontend shown before and between games
//
//  Lists MAME's systems, tells which have their ROMs there by
//  the name of their archive or folder, and runs the screen
//  (ps5ui.cpp) with the pads and the display.  MAME is not
//  running then: main() starts it for the chosen game and
//  comes back here when the game is left.
//
//============================================================

#include "ps5front.h"
#include "osdps5.h"
#include "ps5catalog.h"
#include "ps5pads.h"
#include "ps5sys.h"
#include "ps5video.h"

#include "emu.h"
#include "drivenum.h"
#include "osdfile.h"
#include "romload.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <set>
#include <string_view>
#include <unordered_map>
#include <utility>


namespace {

std::string lower_extension(std::string const &name, std::string::size_type dot)
{
	std::string extension = name.substr(dot + 1);
	for (char &ch : extension)
		ch = char(std::tolower(static_cast<unsigned char>(ch)));
	return extension;
}


// a game's folder may hold nothing but its hard disk, next to the archive
bool has_roms(std::string const &path)
{
	osd::directory::ptr const dir = osd::directory::open(path);
	for (osd::directory::entry const *entry = dir ? dir->read() : nullptr; entry; entry = dir->read())
	{
		std::string const name(entry->name);
		if ((entry->type == osd::directory::entry::entry_type::FILE) && (name[0] != '.') && (lower_extension(name, name.rfind('.')) != "chd"))
			return true;
	}
	return false;
}


// ROMs a system cannot do without; those nobody has dumped do not count
bool is_required(tiny_rom_entry const &rom)
{
	return ROMENTRY_ISFILE(rom) && !ROM_ISOPTIONAL(rom) && !std::strchr(rom.hashdata, '!');
}


bool needs_roms(game_driver const &driver)
{
	for (tiny_rom_entry const *rom = driver.rom; !ROMENTRY_ISEND(*rom); ++rom)
		if (is_required(*rom))
			return true;
	return false;
}


bool needs_disk(game_driver const &driver)
{
	for (tiny_rom_entry const *rom = driver.rom; !ROMENTRY_ISEND(*rom); ++rom)
		if (ROMENTRY_ISREGION(*rom) && ROMREGION_ISDISKDATA(*rom))
			return true;
	return false;
}


// a variant that only differs in its settings runs with the other's ROMs
bool same_roms(game_driver const &driver, game_driver const &parent)
{
	if (driver.rom == parent.rom)
		return true;
	for (tiny_rom_entry const *rom = driver.rom; !ROMENTRY_ISEND(*rom); ++rom)
	{
		if (!is_required(*rom))
			continue;
		bool found = false;
		for (tiny_rom_entry const *other = parent.rom; !found && !ROMENTRY_ISEND(*other); ++other)
			found = is_required(*other) && (rom->length == other->length) && !std::strcmp(rom->hashdata, other->hashdata);
		if (!found)
			return false;
	}
	return true;
}


// every system MAME can run, with what never changes about it; [indices] are
// their places in MAME's own list
std::vector<front_game> list_systems(std::vector<int> &indices, bool italian)
{
	std::vector<front_game> games;
	games.reserve(driver_list::total());
	std::unordered_map<std::string_view, std::string> systems;
	for (int index = 0; index < int(driver_list::total()); index++)
	{
		game_driver const &driver = driver_list::driver(index);
		if ((driver.flags & MACHINE_IS_BIOS_ROOT) || (driver.name[0] == '_'))
			continue;                   // not something to play
		front_game game;
		game.rom = driver.name;
		game.title = driver.type.fullname();
		game.maker = driver.manufacturer;
		game.year = driver.year;
		game.working = !(driver.type.emulation_flags() & device_t::flags::NOT_WORKING);
		game.saves = !(driver.type.emulation_flags() & device_t::flags::SAVE_UNSUPPORTED);
		game.vertical = driver.flags & ORIENTATION_SWAP_XY;
		game.clone = driver_list::non_bios_clone(index) >= 0;
		game.disk = needs_disk(driver);

		// consoles and computers are declared with what they are compatible
		// with, games are not
		std::string_view const source(driver.type.source());
		game.kind = catalog_kind(source, driver.compatible_with != nullptr);
		auto const [system, added] = systems.try_emplace(source);
		if (added)
			system->second = catalog_system(source, italian);
		game.system = system->second;

		games.push_back(std::move(game));
		indices.push_back(index);
	}
	return games;
}


// says which games have their ROMs in [folders], as MAME's own list does: by
// name, without looking inside the archives
void find_roms(std::vector<std::string> const &folders, std::vector<front_game> &games, std::vector<int> const &indices)
{
	std::set<std::string> names;
	for (std::string const &folder : folders)
	{
		osd::directory::ptr const dir = osd::directory::open(folder);
		for (osd::directory::entry const *entry = dir ? dir->read() : nullptr; entry; entry = dir->read())
		{
			std::string const name(entry->name);
			if (name.empty() || (name[0] == '.'))
				continue;
			if (entry->type == osd::directory::entry::entry_type::DIR)
			{
				if ((driver_list::find(name.c_str()) >= 0) && has_roms(folder + "/" + name))
					names.insert(name);
				continue;
			}
			std::string::size_type const dot = name.rfind('.');
			if (dot == std::string::npos)
				continue;
			std::string const extension = lower_extension(name, dot);
			if ((extension == "zip") || (extension == "7z"))
				names.insert(name.substr(0, dot));
		}
	}

	std::vector<bool> present(driver_list::total(), false);
	for (std::string const &name : names)
	{
		int const index = driver_list::find(name.c_str());
		if (index >= 0)                 // else a device's ROMs, or not MAME's name
			present[index] = true;
	}

	unsigned found = 0;
	for (std::size_t i = 0; i < games.size(); i++)
	{
		game_driver const &driver = driver_list::driver(indices[i]);
		int const parent = driver_list::non_bios_clone(indices[i]);
		if (present[indices[i]])
			games[i].roms = front_roms::PRESENT;
		else if (!needs_roms(driver))
			games[i].roms = front_roms::NOT_NEEDED;
		else if ((parent >= 0) && present[parent] && same_roms(driver, driver_list::driver(parent)))
			games[i].roms = front_roms::PRESENT;
		else
			games[i].roms = front_roms::MISSING;
		found += games[i].roms == front_roms::PRESENT;
	}
	ps5_log("ProsperoArcade: frontend: %u systems, %u with ROMs, out of %u archives and folders\n", unsigned(games.size()), found, unsigned(names.size()));
}


std::string read_text(std::string const &path)
{
	std::string text;
	if (std::FILE *const file = std::fopen(path.c_str(), "rb"))
	{
		char buffer[4096];
		text.assign(buffer, std::fread(buffer, 1, sizeof(buffer), file));
		std::fclose(file);
	}
	return text;
}


void write_text(std::string const &path, std::string const &text)
{
	std::FILE *const file = std::fopen(path.c_str(), "wb");
	bool good = file && (std::fwrite(text.data(), 1, text.size(), file) == text.size());
	if (file && std::fclose(file))
		good = false;
	if (!good)
		ps5_log("ProsperoArcade: frontend: cannot write %s\n", path.c_str());
}


// the folders as they are worth reading: one line for all the USB drives, and
// the title's own without its place in the sandbox
std::vector<std::string> name_folders(std::vector<std::string> const &folders)
{
	std::vector<std::string> names;
	std::string first_usb;
	for (std::string const &folder : folders)
	{
		if (!folder.compare(0, 8, "/mnt/usb") && !first_usb.empty())
		{
			names.back() = first_usb + " ... " + folder;
			continue;
		}
		bool const usb = !folder.compare(0, 8, "/mnt/usb");
		first_usb = usb ? folder : std::string();
		std::string::size_type const own = folder.find("/app0/");
		names.push_back((own == std::string::npos) ? folder : ("PPSA99289" + folder.substr(own + 5)));
	}
	return names;
}

} // anonymous namespace


ps5_frontend::ps5_frontend(std::string const &home, bool italian, bool download)
	: m_italian(italian)
	, m_folder(home + "/frontend")
	, m_artwork(home, italian, download)
	, m_ui(m_artwork, italian)
{
	m_ui.set_filters(read_text(m_folder + "/filters.txt"));
	m_saved_filters = m_ui.filters();
}


// kept on disk, because the console may close the title at any moment
void ps5_frontend::save_filters()
{
	std::string filters = m_ui.filters();
	if (filters == m_saved_filters)
		return;
	sceKernelMkdir(m_folder.c_str(), 0777);
	write_text(m_folder + "/filters.txt", filters);
	m_saved_filters = std::move(filters);
}


void ps5_frontend::report_failure(std::string const &rom, std::string const &errors)
{
	m_ui.show_message(rom + (m_italian ? " non si avvia" : " does not start"), errors);
}


// the panel with the video settings; 4K cannot start on a display opened at 1080p
void ps5_frontend::show_settings(ps5_video_settings const &video, bool uhd_display)
{
	std::vector<front_setting> panel = video.panel(m_italian);
	if (!uhd_display)
	{
		ps5_video_words const &words = ps5_video_words::pick(m_italian);
		panel[0].notes[1] = ps5_uhd_refused() ? words.refused : words.next_start;
	}
	m_ui.set_settings(std::move(panel));
}


front_ui::action ps5_frontend::run(std::vector<std::string> const &folders, ps5_video_settings video, std::string &rom)
{
	ps5_display *const display = ps5_open_display(video.uhd);
	if (!display)
		return front_ui::action::EXIT;  // MAME could not show anything either

	if (m_systems.empty())
		m_systems = list_systems(m_indices, m_italian);
	find_roms(folders, m_systems, m_indices);
	m_ui.set_games(m_systems, name_folders(folders));
	m_ui.set_pool(&ps5_drawing_threads());
	show_settings(video, display->height() > 1080);
	m_ui.resume();

	front_pads const input;
	ps5_video_settings saved = video;
	std::vector<std::uint32_t> frame;
	for (;;)
	{
		auto const start = std::chrono::steady_clock::now();
		front_ui::action const action = m_ui.update(
				input.held(),
				std::uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(start.time_since_epoch()).count()));
		video = ps5_video_settings::from_panel(m_ui.settings());

		bool const half = !video.uhd && (display->height() > 1080);
		unsigned const width = display->width() / (half ? 2 : 1), height = display->height() / (half ? 2 : 1);
		frame.resize(std::size_t(width) * height);
		m_ui.draw(frame.data(), int(width), int(height), action == front_ui::action::LAUNCH);
		ps5_show_frame(*display, half, [&frame, width] (unsigned top, unsigned bottom, std::uint32_t *rows, unsigned)
				{
					std::copy(frame.data() + std::size_t(top) * width, frame.data() + std::size_t(bottom) * width, rows);
				});
		if (m_ui.browsing())
		{
			save_filters();
			if (!(video == saved))
			{
				ps5_save_video_settings(video);
				saved = video;
			}
		}

		if (action != front_ui::action::NONE)
		{
			if (action == front_ui::action::LAUNCH)
				rom = m_ui.selected()->rom;
			return action;
		}

		// presenting waits for the display; if it ever does not, don't spin
		if (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(4))
			sceKernelUsleep(8000);
	}
}
