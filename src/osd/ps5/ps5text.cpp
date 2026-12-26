// license:BSD-3-Clause
//============================================================
//
//  ps5text.cpp - text entry through an on-screen keyboard
//
//  MAME's menus take typed characters (the system list's search,
//  file names, cheat search...), and the console has no keyboard
//  by default.  Pressing L2 + R2 while a MAME menu is open shows
//  a keyboard drawn over the menu; each key is typed into the
//  menu right away, as a real keyboard would.
//
//  It is drawn by MAME itself: the system keyboard library is
//  refused to a process declaring an older SDK than the firmware
//  (0x80020063), and one title cannot match every firmware.
//
//  While the keyboard is open the pad module hides the first
//  player's pad from MAME (see ps5_keyboard_active()).
//
//============================================================

#include "ps5text.h"
#include "osdps5.h"
#include "ps5sys.h"

#include "emu.h"
#include "emuopts.h"
#include "render.h"
#include "rendfont.h"
#include "ui/uimain.h"

#include <cctype>
#include <cstring>
#include <string>
#include <vector>


namespace {

bool s_menu_active = false;
bool s_keyboard_active = false;

constexpr unsigned COLUMNS = 10;

enum class key_action { CHARACTER, SHIFT, SPACE, BACKSPACE, DONE };

struct key
{
	std::string lower_label;
	std::string upper_label;
	char32_t lower;
	char32_t upper;
	key_action action;
	unsigned column;
	unsigned span;
};

std::vector<std::vector<key>> build_layout()
{
	static char const *const rows[] = { "1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm.,'" };

	std::vector<std::vector<key>> layout;
	for (char const *row : rows)
	{
		auto &keys = layout.emplace_back();
		for (unsigned column = 0; row[column]; column++)
		{
			char const lower = row[column];
			char const upper = char(std::toupper(static_cast<unsigned char>(lower)));
			keys.push_back(key{ std::string(1, lower), std::string(1, upper), char32_t(lower), char32_t(upper), key_action::CHARACTER, column, 1 });
		}
	}
	// labels of the action keys come from struct text
	layout.push_back({
			key{ "", "", 0, 0, key_action::SHIFT, 0, 2 },
			key{ "", "", 0, 0, key_action::SPACE, 2, 4 },
			key{ "", "", 0, 0, key_action::BACKSPACE, 6, 2 },
			key{ "", "", 0, 0, key_action::DONE, 8, 2 } });
	return layout;
}

// Italian when MAME runs in Italian, English otherwise
struct text
{
	char const *help;
	char const *shift;
	char const *space;
	char const *backspace;
	char const *done;
};

text const s_english = {
		"Cross: type   Square: delete   Triangle: space   R1: shift   Circle: close",
		"Shift", "Space", "Del", "Done" };

text const s_italian = {
		"Croce: scrivi   Quadrato: cancella   Triangolo: spazio   R1: maiuscole   Cerchio: chiudi",
		"Maiusc", "Spazio", "Canc", "Fine" };

std::vector<std::vector<key>> const s_layout = build_layout();

enum : unsigned { DIR_UP = 1, DIR_DOWN = 2, DIR_LEFT = 4, DIR_RIGHT = 8 };

constexpr std::uint32_t COMBO = SCE_PAD_BUTTON_L2 | SCE_PAD_BUTTON_R2;
constexpr auto REPEAT_DELAY = std::chrono::milliseconds(400);
constexpr auto REPEAT_RATE = std::chrono::milliseconds(80);

constexpr u32 ALPHA = PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA);


void draw_text(render_container &container, render_font &font, float aspect, float x, float y, float height, std::string_view text, rgb_t color)
{
	for (char const ch : text)
	{
		container.add_char(x, y, height, aspect, color, font, u16(static_cast<unsigned char>(ch)));
		x += font.char_width(height, aspect, static_cast<unsigned char>(ch));
	}
}

void draw_centered(render_container &container, render_font &font, float aspect, float x0, float x1, float y, float height, std::string_view text, rgb_t color)
{
	float width = font.string_width(height, aspect, text);
	float const room = (x1 - x0) * 0.92f;
	if (width > room)
	{
		height *= room / width;
		width = room;
	}
	draw_text(container, font, aspect, x0 + ((x1 - x0) - width) / 2, y, height, text, color);
}

} // anonymous namespace


bool ps5_menu_active()
{
	return s_menu_active;
}


bool ps5_keyboard_active()
{
	return s_keyboard_active;
}


ps5_text_input::ps5_text_input() = default;
ps5_text_input::~ps5_text_input() = default;


void ps5_text_input::exit()
{
	m_open = m_swallow = false;
	s_keyboard_active = false;
	m_font.reset();
}


void ps5_text_input::open(running_machine &machine)
{
	if (!m_font)
		m_font = machine.render().font_alloc();
	m_italian = !std::strcmp(machine.options().language(), "Italian");
	m_open = true;
	m_shift = false;
	m_row = 1;
	m_key = 0;
	m_prev_dirs = 0;
}


void ps5_text_input::close()
{
	m_open = false;
	m_swallow = true;
}


void ps5_text_input::move(int rows, int keys)
{
	if (keys)
	{
		int const count = int(s_layout[m_row].size());
		m_key = unsigned((int(m_key) + keys + count) % count);
	}
	if (rows)
	{
		// keep the horizontal position: the key under the middle of this one
		key const &current = s_layout[m_row][m_key];
		unsigned const column = current.column + (current.span - 1) / 2;
		int const count = int(s_layout.size());
		m_row = unsigned((int(m_row) + rows + count) % count);
		m_key = 0;
		for (unsigned i = 0; s_layout[m_row].size() > i; i++)
		{
			key const &candidate = s_layout[m_row][i];
			if ((column >= candidate.column) && (column < candidate.column + candidate.span))
				m_key = i;
		}
	}
}


void ps5_text_input::press_key(render_target &target)
{
	key const &k = s_layout[m_row][m_key];
	switch (k.action)
	{
	case key_action::CHARACTER:
		target.push_char_event(m_shift ? k.upper : k.lower);
		break;
	case key_action::SHIFT:
		m_shift = !m_shift;
		break;
	case key_action::SPACE:
		target.push_char_event(' ');
		break;
	case key_action::BACKSPACE:
		target.push_char_event(8);
		break;
	case key_action::DONE:
		close();
		break;
	}
}


void ps5_text_input::draw(running_machine &machine, render_target &target)
{
	render_container *const container = target.ui_container();
	if (!container || !m_font)
		return;
	float const aspect = machine.render().ui_aspect(target);

	text const &labels = m_italian ? s_italian : s_english;

	float const x0 = 0.08f, x1 = 0.92f, y0 = 0.50f, y1 = 0.96f;
	container->add_rect(x0, y0, x1, y1, rgb_t(0xe8, 0x0c, 0x10, 0x20), ALPHA);

	draw_centered(*container, *m_font, aspect, x0, x1, y0 + 0.012f, 0.032f, labels.help, rgb_t(0xff, 0xa0, 0xb8, 0xd8));

	float const grid_x0 = x0 + 0.015f, grid_x1 = x1 - 0.015f;
	float const grid_y0 = y0 + 0.06f, grid_y1 = y1 - 0.015f;
	float const cell_w = (grid_x1 - grid_x0) / COLUMNS;
	float const cell_h = (grid_y1 - grid_y0) / s_layout.size();
	float const gap = 0.004f;

	for (unsigned row = 0; s_layout.size() > row; row++)
	{
		for (unsigned i = 0; s_layout[row].size() > i; i++)
		{
			key const &k = s_layout[row][i];
			bool const selected = (row == m_row) && (i == m_key);
			bool const lit = selected || ((k.action == key_action::SHIFT) && m_shift);
			float const kx0 = grid_x0 + k.column * cell_w + gap;
			float const kx1 = grid_x0 + (k.column + k.span) * cell_w - gap;
			float const ky0 = grid_y0 + row * cell_h + gap;
			float const ky1 = grid_y0 + (row + 1) * cell_h - gap;
			container->add_rect(kx0, ky0, kx1, ky1,
					selected ? rgb_t(0xff, 0x3c, 0x8c, 0xe0) : lit ? rgb_t(0xff, 0x2c, 0x50, 0x80) : rgb_t(0xff, 0x26, 0x2e, 0x48),
					ALPHA);
			std::string_view label = m_shift ? k.upper_label : k.lower_label;
			switch (k.action)
			{
			case key_action::CHARACTER: break;
			case key_action::SHIFT:     label = labels.shift; break;
			case key_action::SPACE:     label = labels.space; break;
			case key_action::BACKSPACE: label = labels.backspace; break;
			case key_action::DONE:      label = labels.done; break;
			}
			float const text_h = cell_h * 0.55f;
			draw_centered(*container, *m_font, aspect, kx0, kx1, ky0 + (ky1 - ky0 - text_h) / 2, text_h,
					label, rgb_t(0xff, 0xf0, 0xf4, 0xff));
		}
	}
}


void ps5_text_input::update(running_machine &machine, render_target *target)
{
	s_menu_active = machine.ui().is_menu_active();

	std::uint32_t buttons = 0;
	unsigned dirs = 0;
	int const pad = ps5_primary_pad_handle();
	if (pad >= 0)
	{
		ScePadData data;
		std::memset(&data, 0, sizeof(data));
		if (!scePadReadState(pad, &data) && data.connected)
		{
			buttons = data.buttons;
			if ((buttons & SCE_PAD_BUTTON_UP) || (data.left_y < 64)) dirs |= DIR_UP;
			if ((buttons & SCE_PAD_BUTTON_DOWN) || (data.left_y > 192)) dirs |= DIR_DOWN;
			if ((buttons & SCE_PAD_BUTTON_LEFT) || (data.left_x < 64)) dirs |= DIR_LEFT;
			if ((buttons & SCE_PAD_BUTTON_RIGHT) || (data.left_x > 192)) dirs |= DIR_RIGHT;
		}
	}

	// after closing, the button that closed it must not reach the menu too
	if (m_swallow && !buttons && !dirs)
		m_swallow = false;

	bool const combo = (buttons & COMBO) == COMBO;
	bool const combo_pressed = combo && !m_combo_was_down;
	m_combo_was_down = combo;
	std::uint32_t const pressed = buttons & ~m_prev_buttons;
	m_prev_buttons = buttons;

	if (!m_open)
	{
		if (combo_pressed && s_menu_active && target)
			open(machine);
	}
	else if (!s_menu_active || !target)
	{
		close();
	}
	else
	{
		if (combo_pressed || (pressed & (SCE_PAD_BUTTON_CIRCLE | SCE_PAD_BUTTON_OPTIONS)))
		{
			close();
		}
		else
		{
			// a direction moves once, then repeats while held
			auto const now = std::chrono::steady_clock::now();
			unsigned step = 0;
			if (dirs & ~m_prev_dirs)
			{
				step = dirs & ~m_prev_dirs;
				m_repeat_at = now + REPEAT_DELAY;
			}
			else if (dirs && (now >= m_repeat_at))
			{
				step = dirs;
				m_repeat_at = now + REPEAT_RATE;
			}
			m_prev_dirs = dirs;

			if (step & DIR_UP) move(-1, 0);
			if (step & DIR_DOWN) move(1, 0);
			if (step & DIR_LEFT) move(0, -1);
			if (step & DIR_RIGHT) move(0, 1);

			if (pressed & SCE_PAD_BUTTON_CROSS) press_key(*target);
			if (pressed & SCE_PAD_BUTTON_SQUARE) target->push_char_event(8);
			if (pressed & SCE_PAD_BUTTON_TRIANGLE) target->push_char_event(' ');
			if (pressed & SCE_PAD_BUTTON_R1) m_shift = !m_shift;
		}
		if (m_open)
			draw(machine, *target);
	}

	s_keyboard_active = m_open || m_swallow;
}
