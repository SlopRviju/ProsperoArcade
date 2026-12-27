// license:BSD-3-Clause
//============================================================
//
//  ps5pause.cpp - the menu of a game that is paused
//
//============================================================

#include "ps5pause.h"
#include "ps5draw.h"

#include <algorithm>
#include <utility>

using namespace front_draw;


struct ps5_pause_menu::words
{
	char const *pause, *go_on, *change, *picture, *leave[2];
	char const *go_on_note, *change_note, *leave_notes[2];
	char const *choose, *back;
};


namespace {

constexpr float PANEL_W = 640, MARGIN = 28, SHADOW = 26;
constexpr float ROW_H = 60;
constexpr std::uint32_t ACCENT = rgb(0xffb01c);

// the arrows beside a value that can be changed
void draw_arrow(canvas &out, float x, float middle, int direction)
{
	int const dot = std::max(out.px(3), 1);
	for (int column = 0; column < 4; column++)
		for (int at = -column; at <= column; at++)
			out.square(out.px(x) - direction * column * dot, out.px(middle) + at * dot - dot / 2, dot, skin.ink);
}

} // anonymous namespace


void ps5_pause_menu::open(bool italian, std::string const &title, exit way_out, std::vector<front_setting> settings)
{
	static constexpr words ENGLISH = {
			"PAUSE", "Continue", "Change game", "PICTURE", { "Back to ProsperoFront", "Quit ProsperoArcade" },
			"Goes on from here.",
			"Leaves this game and opens ProsperoArcade's list. What was not saved is lost.",
			{ "Leaves this game and ProsperoArcade.", "Leaves this game and closes the app." },
			"Choose", "Continue" };
	static constexpr words ITALIAN = {
			"PAUSA", "Continua", "Cambia gioco", "VIDEO", { "Torna a ProsperoFront", "Esci da ProsperoArcade" },
			"Riprende da qui.",
			"Chiude questo gioco e apre la lista di ProsperoArcade. La partita in corso si perde.",
			{ "Chiude questo gioco e ProsperoArcade.", "Chiude questo gioco e l'app." },
			"Scegli", "Continua" };

	m_words = italian ? &ITALIAN : &ENGLISH;
	m_title = title;
	m_exit = way_out;
	m_settings = std::move(settings);
	m_row = 0;
	m_held = ~0U;                       // what opened it must be released first
	m_changed = true;
	m_open = true;
}


front_setting *ps5_pause_menu::setting(int row)
{
	return ((row >= 2) && (row < 2 + int(m_settings.size()))) ? &m_settings[std::size_t(row - 2)] : nullptr;
}


ps5_pause_menu::action ps5_pause_menu::update(unsigned held, std::uint64_t now)
{
	if (!m_open)
		return action::NONE;

	constexpr unsigned MOVES = front_ui::UP | front_ui::DOWN;
	unsigned pressed = held & ~m_held;
	if (pressed & MOVES)
		m_repeat_at = now + 400;
	else if ((held & m_held & MOVES) && (m_held != ~0U) && (now >= m_repeat_at))
	{
		pressed |= held & MOVES;
		m_repeat_at = now + 110;
	}
	// until all of it is released once, nothing counts
	m_held = ((m_held == ~0U) && held) ? ~0U : held;

	if (pressed & front_ui::CIRCLE)
		return action::RESUME;
	if (pressed & MOVES)
	{
		m_row = (m_row + ((pressed & front_ui::UP) ? (rows() - 1) : 1)) % rows();
		m_changed = true;
	}
	if (front_setting *const what = setting(m_row))
	{
		unsigned const count = unsigned(what->values.size());
		unsigned const before = what->value;
		if (pressed & front_ui::LEFT)
			what->value = (what->value + count - 1) % count;
		else if (pressed & (front_ui::RIGHT | front_ui::CROSS))
			what->value = (what->value + 1) % count;
		m_changed = m_changed || (what->value != before);
	}
	else if (pressed & front_ui::CROSS)
		return (m_row == 0) ? action::RESUME : (m_row == 1) ? action::CHANGE_GAME : action::LEAVE;
	return action::NONE;
}


ps5_overlay const &ps5_pause_menu::draw(int width, int height)
{
	if (m_changed || (m_picture.width != width) || (m_picture.height != height))
	{
		m_picture.width = width;
		m_picture.height = height;
		m_picture.pixels.assign(std::size_t(width) * height, 0);
		paint();
		m_picture.find_runs();
		m_changed = false;
	}
	return m_picture;
}


void ps5_pause_menu::paint()
{
	canvas out(m_picture.pixels.data(), m_picture.width, m_picture.height);

	// not see-through: what is under it does not matter to the letters
	out.panel(0, 0, PANEL_W, 1080, 0, skin.panel, 256);
	out.panel(PANEL_W - 3, 0, 3, 1080, 0, ACCENT, 256);
	int const edge = out.px(PANEL_W), reach = out.px(SHADOW);
	for (int y = 0; y < out.height(); y++)
		for (int x = 0; x < reach; x++)
		{
			float const fade = 1 - (x + 0.5f) / reach;
			out.row(y)[edge + x] = std::uint32_t(150 * fade * fade) << 24;
		}

	out.dots(MARGIN + 12, 84, 6, m_words->pause, ACCENT);
	float y = 150;
	for (std::string const &line : out.wrap(face::BOLD, 32, m_title, int(PANEL_W - 2 * MARGIN - 24), 2))
	{
		out.text(face::BOLD, 32, MARGIN + 12, y, line, skin.text);
		y += 40;
	}

	char const *note = "";
	auto const row =
			[this, &out] (int index, float top, char const *name, front_setting const *what)
			{
				bool const lit = index == m_row;
				float const middle = top + ROW_H / 2, right = PANEL_W - MARGIN;
				if (lit)
					out.panel(MARGIN, top + 2, right - MARGIN, ROW_H - 4, 16, ACCENT, 256);
				out.text(lit ? face::BOLD : face::REGULAR, 30, MARGIN + 18, middle, name, lit ? skin.ink : skin.text);
				if (!what)
					return;
				std::string const &value = what->values[what->value];
				float const start = right - 42 - out.text_width(face::BOLD, 30, value);
				out.text(face::BOLD, 30, start, middle, value, lit ? skin.ink : ACCENT);
				if (lit)
				{
					draw_arrow(out, start - 26, middle, -1);
					draw_arrow(out, right - 16, middle, 1);
				}
			};
	float top = 250;
	row(0, top, m_words->go_on, nullptr);
	row(1, top += ROW_H + 6, m_words->change, nullptr);
	top += ROW_H + 50;
	out.dots(MARGIN + 18, top, 3, m_words->picture, skin.soft);
	top += 26;
	for (std::size_t i = 0; i < m_settings.size(); i++, top += ROW_H + 6)
		row(2 + int(i), top, m_settings[i].name.c_str(), &m_settings[i]);
	int const last = 2 + int(m_settings.size());
	if (m_exit != exit::NONE)
		row(last, top + 26, m_words->leave[m_exit == exit::CONSOLE], nullptr);

	if (front_setting const *const what = setting(m_row))
		note = what->notes[what->value].c_str();
	else
		note = (m_row == 0) ? m_words->go_on_note : (m_row == 1) ? m_words->change_note : m_words->leave_notes[m_exit == exit::CONSOLE];
	y = 864;
	out.panel(MARGIN + 18, y - 34, PANEL_W - 2 * MARGIN - 36, 2, 0, skin.text, 40);
	for (std::string const &line : out.wrap(face::REGULAR, 25, note, int(PANEL_W - 2 * MARGIN - 36), 5))
	{
		out.text(face::REGULAR, 25, MARGIN + 18, y, line, skin.soft);
		y += 34;
	}

	float x = draw_button(out, MARGIN + 18, 1030, front_ui::CROSS);
	x = out.text(face::REGULAR, 25, x, 1030, m_words->choose, skin.text) + 30;
	x = draw_button(out, x, 1030, front_ui::CIRCLE);
	out.text(face::REGULAR, 25, x, 1030, m_words->back, skin.text);
}
