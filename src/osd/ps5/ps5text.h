// license:BSD-3-Clause
//============================================================
//
//  ps5text.h - text entry through an on-screen keyboard
//
//============================================================
#ifndef MAME_OSD_PS5_PS5TEXT_H
#define MAME_OSD_PS5_PS5TEXT_H

#pragma once

#include <chrono>
#include <cstdint>
#include <memory>


class render_font;
class render_target;
class running_machine;


class ps5_text_input
{
public:
	ps5_text_input();
	~ps5_text_input();

	// called every frame before it is drawn: opens the keyboard when L2 + R2
	// are pressed over a MAME menu, draws it and types its keys into the menu
	void update(running_machine &machine, render_target *target);

	// releases what belongs to the running machine
	void exit();

private:
	void open(running_machine &machine);
	void close();
	void move(int rows, int keys);
	void press_key(render_target &target);
	void draw(running_machine &machine, render_target &target);

	bool m_open = false;
	bool m_shift = false;
	bool m_italian = false;
	bool m_swallow = false;         // the pad stays hidden from MAME until released
	bool m_combo_was_down = false;
	unsigned m_row = 1;
	unsigned m_key = 0;
	std::uint32_t m_prev_buttons = 0;
	unsigned m_prev_dirs = 0;
	std::chrono::steady_clock::time_point m_repeat_at;
	std::unique_ptr<render_font> m_font;
};

#endif // MAME_OSD_PS5_PS5TEXT_H
