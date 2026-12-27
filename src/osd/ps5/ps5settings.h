// license:BSD-3-Clause
//============================================================
//
//  ps5settings.h - the video settings: their names, their words
//  and their place in mame.ini
//
//  Depends on neither MAME nor the console: the standalone
//  frontend shows and changes the same ones
//
//============================================================
#ifndef MAME_OSD_PS5_PS5SETTINGS_H
#define MAME_OSD_PS5_PS5SETTINGS_H

#pragma once

#include <string>
#include <string_view>
#include <vector>

struct front_setting;


#define PS5OPTION_RESOLUTION    "ps5_resolution"
#define PS5OPTION_FILTER        "ps5_filter"
#define PS5OPTION_TUBE          "ps5_tube"
#define PS5OPTION_BEZEL         "ps5_bezel"

// the home folder, with mame.ini in it, is the first of these that exists
inline constexpr char const *PS5_HOMES[] =
{
	"/mnt/usb0/mame",
	"/mnt/usb1/mame",
	"/mnt/usb2/mame",
	"/mnt/usb3/mame",
	"/mnt/ext0/mame",
	"/mnt/ext1/mame",
	"/data/mame"
};


// how the game's picture is made bigger
enum class ps5_filter
{
	SHARP,      // square pixels, all of the same size
	SMOOTH,     // bicubic
	ROUNDED,    // Scale2x on the edges, then bicubic
	COUNT
};

// the arcade monitor the picture is shown on
enum class ps5_tube
{
	OFF,        // none: the picture as it is
	FLAT,       // scan lines, phosphors and round corners
	CURVED,     // on bent glass too, darker towards the corners
	COUNT
};

struct ps5_video_settings
{
	bool uhd = true;                    // 3840x2160, or 1920x1080
	ps5_filter filter = ps5_filter::SHARP;
	ps5_tube tube = ps5_tube::OFF;
	bool bezel = false;                 // something of the game around its picture

	bool operator==(ps5_video_settings const &) const = default;

	// as mame.ini has them; what makes no sense is the default
	static ps5_video_settings parse(std::string_view resolution, std::string_view filter, std::string_view tube, std::string_view bezel);
	char const *resolution_name() const;
	char const *filter_name() const;
	char const *tube_name() const;
	char const *bezel_name() const { return bezel ? "1" : "0"; }

	// from the text of mame.ini, and that text with these in it
	static ps5_video_settings from_ini(std::string_view text);
	std::string change_ini(std::string_view text) const;

	// as a panel of the game list, and back
	std::vector<front_setting> panel(bool italian) const;
	static ps5_video_settings from_panel(std::vector<front_setting> const &panel);
};

// the names of the choices and what they do, for the menus
struct ps5_video_words
{
	char const *resolution, *filter;
	char const *resolutions[2], *resolution_notes[2];
	char const *next_start, *refused;
	char const *filters[unsigned(ps5_filter::COUNT)], *filter_notes[unsigned(ps5_filter::COUNT)];
	char const *too_slow;
	char const *tube, *bezel;
	char const *tubes[unsigned(ps5_tube::COUNT)], *tube_notes[unsigned(ps5_tube::COUNT)];
	char const *bezels[2], *bezel_notes[2];

	static ps5_video_words const &pick(bool italian);
};

#endif // MAME_OSD_PS5_PS5SETTINGS_H
