// license:BSD-3-Clause
//============================================================
//
//  ps5pause.h - the menu of a game that is paused: go on, take
//  another game, change the picture, leave
//
//  Depends on neither MAME nor the console.
//
//============================================================
#ifndef MAME_OSD_PS5_PS5PAUSE_H
#define MAME_OSD_PS5_PS5PAUSE_H

#pragma once

#include "ps5raster.h"
#include "ps5ui.h"

#include <cstdint>
#include <string>
#include <vector>


class ps5_pause_menu
{
public:
	enum class action { NONE, RESUME, CHANGE_GAME, LEAVE };

	// what LEAVE leads to; without it, there is no such line
	enum class exit { NONE, PROSPEROFRONT, CONSOLE };

	void open(bool italian, std::string const &title, exit way_out, std::vector<front_setting> settings);
	void close() { m_open = false; }
	bool is_open() const { return m_open; }

	// [held] is a mask of front_ui's keys, [now] a clock in milliseconds
	action update(unsigned held, std::uint64_t now);
	std::vector<front_setting> const &settings() const { return m_settings; }

	// the menu, on the left of a frame of this size; painted only when it changed
	ps5_overlay const &draw(int width, int height);

private:
	struct words;

	int rows() const { return 2 + int(m_settings.size()) + ((m_exit != exit::NONE) ? 1 : 0); }
	front_setting *setting(int row);    // null when the row is something to do
	void paint();

	bool m_open = false;
	words const *m_words = nullptr;
	std::string m_title;
	exit m_exit = exit::NONE;
	std::vector<front_setting> m_settings;
	int m_row = 0;
	unsigned m_held = 0;
	std::uint64_t m_repeat_at = 0;
	bool m_changed = true;
	ps5_overlay m_picture;
};

#endif // MAME_OSD_PS5_PS5PAUSE_H
