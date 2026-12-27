// license:BSD-3-Clause
//============================================================
//
//  ps5draw.cpp - type, shapes and a frame to put them on
//
//============================================================

#include "ps5draw.h"
#include "ps5font.h"            // both written by tools/make_font.py
#include "ps5ttf.h"

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#endif
#include "bgfx/3rdparty/stb/stb_truetype.h"
#ifdef __clang__
#pragma clang diagnostic pop
#endif

#include <cctype>
#include <iterator>
#include <map>
#include <memory>
#include <array>
#include <atomic>
#include <deque>
#include <mutex>
#include <utility>


namespace front_draw {

namespace {

char32_t next_char(std::string_view &text)
{
	unsigned char const first = text[0];
	unsigned const length = (first < 0x80) ? 1 : (first < 0xe0) ? 2 : (first < 0xf0) ? 3 : 4;
	char32_t ch = (length == 1) ? first : (first & (0x7f >> length));
	for (unsigned i = 1; i < length; i++)
		ch = (ch << 6) | ((i < text.size()) ? (text[i] & 0x3f) : 0);
	text.remove_prefix(std::min<std::size_t>(length, text.size()));
	return ch;
}

class type_face
{
public:
	struct glyph
	{
		int x = 0, y = 0, width = 0, height = 0;
		float advance = 0;
		std::vector<unsigned char> cover;
	};

	// [other] has the letters this one lacks
	explicit type_face(unsigned char const *data, type_face *other = nullptr)
		: m_other(other)
	{
		m_good = stbtt_InitFont(&m_info, data, std::max(stbtt_GetFontOffsetForIndex(data, 0), 0)) != 0;
	}

	bool good() const { return m_good; }

	float ascent(int size) const
	{
		int up, down, gap;
		stbtt_GetFontVMetrics(&m_info, &up, &down, &gap);
		return up * stbtt_ScaleForPixelHeight(&m_info, float(size));
	}

	// asked for every letter of every frame by all the threads that draw it:
	// one that was seen before is found without a lock
	glyph const &get(char32_t ch, int size)
	{
		std::uint64_t const key = (std::uint64_t(size) << 32) | ch;
		std::size_t const place = std::size_t((key * 0x9e3779b97f4a7c15U) >> 53);
		for (std::size_t i = 0; i < NEAR; i++)
		{
			known const *const one = m_known[(place + i) % m_known.size()].load(std::memory_order_acquire);
			if (!one)
				break;
			if (one->key == key)
				return *one->is;
		}

		bool const lacking = m_other && !stbtt_FindGlyphIndex(&m_info, int(ch));
		glyph const *const other = lacking ? &m_other->get(ch, size) : nullptr;
		std::lock_guard<std::mutex> const lock(m_mutex); // what is in the lists stays where it is
		glyph const &result = other ? *other : make(ch, size, key);
		for (std::size_t i = 0; i < NEAR; i++)
		{
			std::atomic<known const *> &free = m_known[(place + i) % m_known.size()];
			known const *const one = free.load(std::memory_order_relaxed);
			if (one && (one->key == key))
				break;
			if (!one)
			{
				free.store(&m_list.emplace_back(known{ key, &result }), std::memory_order_release);
				break;
			}
		}
		return result;
	}

private:
	static constexpr std::size_t NEAR = 16;
	struct known { std::uint64_t key; glyph const *is; };

	glyph const &make(char32_t ch, int size, std::uint64_t key)
	{
		auto const [found, added] = m_glyphs.try_emplace(key);
		glyph &g = found->second;
		if (added)
		{
			float const scale = stbtt_ScaleForPixelHeight(&m_info, float(size));
			int index = stbtt_FindGlyphIndex(&m_info, int(ch));
			if (!index)
				index = stbtt_FindGlyphIndex(&m_info, '?');
			int advance, bearing, x1, y1;
			stbtt_GetGlyphHMetrics(&m_info, index, &advance, &bearing);
			g.advance = advance * scale;
			stbtt_GetGlyphBitmapBox(&m_info, index, scale, scale, &g.x, &g.y, &x1, &y1);
			g.width = std::max(x1 - g.x, 0);
			g.height = std::max(y1 - g.y, 0);
			g.cover.resize(std::size_t(g.width) * g.height);
			if (!g.cover.empty())
				stbtt_MakeGlyphBitmap(&m_info, g.cover.data(), g.width, g.height, g.width, scale, scale, index);
		}
		return g;
	}

	stbtt_fontinfo m_info;
	type_face *const m_other;
	bool m_good = false;
	std::mutex m_mutex;
	std::map<std::uint64_t, glyph> m_glyphs;
	std::deque<known> m_list;
	std::array<std::atomic<known const *>, 2048> m_known{ };
};

type_face &built_in(face which)
{
	static type_face regular(FONT_ROBOTO_REGULAR), bold(FONT_ROBOTO_BOLD);
	return (which == face::BOLD) ? bold : regular;
}

// the ones of a theme, by face: the file, and what is made of it
std::string g_font_files[2];
std::unique_ptr<type_face> g_fonts[2];

type_face &typeface(face which)
{
	type_face *const own = g_fonts[int(which)].get();
	return own ? *own : built_in(which);
}

unsigned big_endian(std::string const &data, std::size_t at, unsigned count)
{
	unsigned value = 0;
	for (unsigned i = 0; i < count; i++)
		value = (value << 8) | static_cast<unsigned char>(data[at + i]);
	return value;
}

// the reader trusts what it is given: at least every table must be whole, and
// the ones it cannot do without must be there
bool is_font(std::string const &data)
{
	if (data.size() < 12)
		return false;
	unsigned const kind = big_endian(data, 0, 4), tables = big_endian(data, 4, 2);
	if (((kind != 0x00010000) && (kind != 0x74727565) && (kind != 0x4f54544f)) || !tables || (data.size() < 12 + std::size_t(tables) * 16))
		return false;
	unsigned found = 0;
	for (unsigned i = 0; i < tables; i++)
	{
		std::size_t const entry = 12 + std::size_t(i) * 16;
		std::uint64_t const start = big_endian(data, entry + 8, 4), length = big_endian(data, entry + 12, 4);
		if (start + length > data.size())
			return false;
		std::string_view const name = std::string_view(data).substr(entry, 4);
		unsigned const least = (name == "head") ? 54 : (name == "hhea") ? 36 : (name == "maxp") ? 6 : (name == "cmap") ? 4 : (name == "hmtx") ? 4 : 0;
		if (least)
		{
			if (length < least)
				return false;
			found++;
		}
	}
	return found == 5;
}

font_glyph const &pixel_glyph(char32_t ch)
{
	if ((ch < FONT_FIRST) || (ch > FONT_LAST) || !FONT_GLYPHS[ch - FONT_FIRST].advance)
		ch = '?';
	return FONT_GLYPHS[ch - FONT_FIRST];
}

} // anonymous namespace


bool set_fonts(std::string regular, std::string bold)
{
	std::string files[2] = { std::move(regular), std::move(bold) };
	for (std::string const &file : files)
		if (!file.empty() && !is_font(file))
			return false;
	for (int i = 0; i < 2; i++)
	{
		g_fonts[i].reset();
		// one file does for both
		g_font_files[i] = !files[i].empty() ? files[i] : files[1 - i];
	}
	for (int i = 0; i < 2; i++)
		if (!g_font_files[i].empty())
			g_fonts[i] = std::make_unique<type_face>(reinterpret_cast<unsigned char const *>(g_font_files[i].data()), &built_in(face(i)));
	bool const good = (!g_fonts[0] || g_fonts[0]->good()) && (!g_fonts[1] || g_fonts[1]->good());
	if (!good)
		for (int i = 0; i < 2; i++)
			g_fonts[i].reset();
	return good;
}


std::string upper(std::string_view text)
{
	std::string result(text);
	for (char &ch : result)
		if (static_cast<unsigned char>(ch) < 0x80)
			ch = char(std::toupper(static_cast<unsigned char>(ch)));
	return result;
}

std::string with_dots(unsigned number, char const *dot)
{
	std::string text = std::to_string(number);
	for (int at = int(text.size()) - 3; at > 0; at -= 3)
		text.insert(std::size_t(at), dot);
	return text;
}

std::uint32_t from_hue(float hue, float saturation, float value)
{
	auto const channel =
			[=] (float offset)
			{
				float const k = std::fmod(offset + hue * 6.0f, 6.0f);
				return std::uint32_t(255.0f * (value - value * saturation * std::clamp(std::min(k, 4.0f - k), 0.0f, 1.0f)));
			};
	return 0xff000000U | (channel(1.0f) << 16) | (channel(3.0f) << 8) | channel(5.0f);
}


float text_width(face which, int size, std::string_view text)
{
	float width = 0;
	while (!text.empty())
		width += typeface(which).get(next_char(text), size).advance;
	return width;
}

std::string fit(face which, int size, std::string_view text, int width)
{
	if (text_width(which, size, text) <= width)
		return std::string(text);
	std::string result;
	float used = text_width(which, size, "...");
	for (std::string_view rest = text; !rest.empty(); )
	{
		std::string_view const before = rest;
		used += typeface(which).get(next_char(rest), size).advance;
		if (used > width)
			break;
		result.append(before.substr(0, before.size() - rest.size()));
	}
	while (!result.empty() && (result.back() == ' '))
		result.pop_back();
	return result + "...";
}

std::vector<std::string> wrap(face which, int size, std::string_view text, int width, unsigned max_lines)
{
	std::vector<std::string> lines;
	while (!text.empty())
	{
		std::size_t const newline = text.find('\n');
		std::string_view paragraph = text.substr(0, newline);
		text = (newline == std::string_view::npos) ? std::string_view() : text.substr(newline + 1);

		std::string line;
		do
		{
			std::size_t const space = paragraph.find(' ');
			std::string const word(paragraph.substr(0, space));
			paragraph = (space == std::string_view::npos) ? std::string_view() : paragraph.substr(space + 1);
			std::string const longer = line.empty() ? word : (line + ' ' + word);
			if (!line.empty() && (text_width(which, size, longer) > width))
			{
				lines.push_back(line);
				line = word;
			}
			else
				line = longer;
		}
		while (!paragraph.empty());
		lines.push_back(line);
	}
	if (lines.size() > max_lines)
	{
		std::string rest;
		for (std::size_t i = max_lines - 1; i < lines.size(); i++)
			rest.append(rest.empty() ? "" : " ").append(lines[i]);
		lines.resize(max_lines);
		lines.back() = rest;
	}
	for (std::string &line : lines)
		line = fit(which, size, line, width);
	return lines;
}

int pixel_width(std::string_view text)
{
	int width = 0;
	while (!text.empty())
		width += pixel_glyph(next_char(text)).advance;
	return width;
}


float canvas::text(face which, int size, float x, float y, std::string_view text, std::uint32_t color, unsigned alpha, float left, float right)
{
	int const pixels = px(size);
	float pen = x * m_scale;
	int const base = int(std::lround(y * m_scale + typeface(which).ascent(pixels) * 0.38f));
	int const x_min = px(std::max(left, 0.0f)), x_max = (right > 1e6f) ? m_width : px(right);
	while (!text.empty())
	{
		type_face::glyph const &g = typeface(which).get(next_char(text), pixels);
		int const gx = int(std::lround(pen)) + g.x, gy = base + g.y;
		for (int row = std::max(m_top - gy, 0); row < std::min(m_bottom - gy, g.height); row++)
			for (int column = 0; column < g.width; column++)
			{
				unsigned const cover = g.cover[std::size_t(row) * g.width + column];
				if (cover && (gx + column >= x_min) && (gx + column < x_max))
					blend(gx + column, gy + row, color, (cover + (cover >> 7)) * alpha >> 8);
			}
		pen += g.advance;
	}
	return pen / m_scale;
}

void canvas::dots(float x, float y, int cell, std::string_view text, std::uint32_t color, unsigned alpha)
{
	int const size = std::max(px(cell), 1);
	int pen = px(x);
	int const top = px(y) - (FONT_ASCENT * 2 - 7) * size / 2;
	if (!in_sight(top, top + FONT_HEIGHT * size))
		return;
	while (!text.empty())
	{
		font_glyph const &g = pixel_glyph(next_char(text));
		for (int row = 0; row < FONT_HEIGHT; row++)
			for (int column = 0; column < 8; column++)
				if (g.rows[row] & (0x80 >> column))
					square(pen + column * size, top + row * size, size, color, alpha);
		pen += g.advance * size;
	}
}

std::string canvas::fit_dots(int cell, std::string_view text, int width) const
{
	std::string result;
	while (!text.empty())
	{
		std::string_view const before = text;
		next_char(text);
		std::string const longer = result + std::string(before.substr(0, before.size() - text.size()));
		if (dots_width(cell, longer) > width)
			break;
		result = longer;
	}
	while (!result.empty() && (result.back() == ' '))
		result.pop_back();
	return result;
}

int canvas::dots_width(int cell, std::string_view text) const
{
	return int(std::ceil(pixel_width(text) * std::max(px(cell), 1) / m_scale));
}


float draw_button(canvas &out, float x, float y, front_ui::key which)
{
	static constexpr std::uint8_t CROSS[] = { 0x82, 0x44, 0x28, 0x10, 0x28, 0x44, 0x82 };
	static constexpr std::uint8_t CIRCLE[] = { 0x38, 0x44, 0x82, 0x82, 0x82, 0x44, 0x38 };
	static constexpr std::uint8_t SQUARE[] = { 0xfe, 0x82, 0x82, 0x82, 0x82, 0x82, 0xfe };
	static constexpr std::uint8_t TRIANGLE[] = { 0x10, 0x10, 0x28, 0x28, 0x44, 0x44, 0xfe };
	static constexpr std::uint8_t const *SHAPES[] = { CROSS, CIRCLE, SQUARE, TRIANGLE };
	int const index = (which == front_ui::CIRCLE) ? 1 : (which == front_ui::SQUARE) ? 2 : (which == front_ui::TRIANGLE) ? 3 : 0;
	std::uint8_t const *const rows = SHAPES[index];
	std::uint32_t const color = skin.buttons[index];
	if (front_image const *const own = skin.button_pictures[index].get())
	{
		out.picture(*own, out.px(x + 21) - own->width / 2, out.px(y) - own->height / 2);
		return x + 52;
	}
	out.panel(x, y - 21, 42, 42, 21, skin.shade, 140);
	int const dot = std::max(out.px(3), 1);
	int const left = out.px(x + 21) - dot * 7 / 2, top = out.px(y) - dot * 7 / 2;
	for (int row = 0; row < 7; row++)
		for (int column = 0; column < 7; column++)
			if (rows[row] & (0x80 >> column))
				out.square(left + column * dot, top + row * dot, dot, color);
	return x + 52;
}

float draw_arrows(canvas &out, float x, float y, bool left_lit, bool right_lit)
{
	static constexpr std::uint8_t PAD[] = { 0x38, 0x28, 0xee, 0x82, 0xee, 0x28, 0x38 };
	out.panel(x, y - 21, 42, 42, 21, skin.shade, 140);
	int const dot = std::max(out.px(3), 1);
	int const left = out.px(x + 21) - dot * 7 / 2, top = out.px(y) - dot * 7 / 2;
	for (int row = 0; row < 7; row++)
		for (int column = 0; column < 7; column++)
		{
			bool const lit = (row >= 2) && (row <= 4) && ((left_lit && (column < 3)) || (right_lit && (column > 3)));
			if (lit || (PAD[row] & (0x80 >> column)))
				out.square(left + column * dot, top + row * dot, dot, lit ? skin.star : skin.soft, lit ? 256 : 130);
		}
	return x + 52;
}

float draw_key_name(canvas &out, float x, float y, std::string_view name)
{
	float const width = out.dots_width(2, name) + 24;
	out.panel(x, y - 21, width, 42, 21, skin.shade, 140);
	out.dots(x + 13, y, 2, name, skin.text, 220);
	return x + width + 10;
}

void draw_star(canvas &out, float x, float y, std::uint32_t color, unsigned alpha)
{
	static constexpr std::uint8_t STAR[] = { 0x10, 0x10, 0xfe, 0x7c, 0x38, 0x6c, 0x44 };
	int const dot = std::max(out.px(3), 1);
	int const left = out.px(x), top = out.px(y) - dot * 7 / 2;
	for (int row = 0; row < 7; row++)
		for (int column = 0; column < 7; column++)
			if (STAR[row] & (0x80 >> column))
				out.square(left + column * dot, top + row * dot, dot, color, alpha);
}

void draw_logo(canvas &out, float x, float y, std::string const &name, int width)
{
	int cell = 6;
	while ((cell > 3) && (out.dots_width(cell, name) > width))
		cell--;
	int const size = std::max(out.px(cell), 1);
	out.dots(x + cell / 2.0f, y + cell / 2.0f, cell, name, skin.shade, 150);
	for (int band = 0; band < int(std::size(skin.logo)); band++)
	{
		// the capitals are seven dots high: a colour for each row
		int const top = out.px(y) - (FONT_ASCENT * 2 - 7) * size / 2 + (FONT_ASCENT - 7 + band) * size;
		out.clip_pixels(top, top + size);
		out.dots(x, y, cell, name, skin.logo[band]);
	}
	out.unclip();
}

void draw_box(canvas &out, std::string const &title, std::string const &text, std::string const &hint, bool shout, std::uint32_t accent)
{
	int const w = 1080;
	std::vector<std::string> const lines = out.wrap(face::REGULAR, 32, text, w - 120, 11);
	int const h = 236 + int(lines.size()) * 44;
	int const x = (int(out.width() * 1080.0f / out.height()) - w) / 2, y = (1080 - h) / 2;
	out.panel(0, 0, out.width() * 1080.0f / out.height() + 1, 1081, 0, skin.shade, 150);
	out.glow(x, y, w, h, 34, 60, 0xff000000U, 200);
	out.panel(x, y, w, h, 34, skin.panel, 256);
	out.outline(x, y, w, h, 34, 2, skin.text, 40);
	float const middle = x + w / 2.0f;
	if (shout)
		out.dots(middle - out.dots_width(6, title) / 2.0f, y + 72, 6, title, skin.star);
	else
		out.centered(face::BOLD, 46, middle, y + 72, out.fit(face::BOLD, 46, title, w - 120), skin.text);
	for (std::size_t i = 0; i < lines.size(); i++)
		out.centered(face::REGULAR, 32, middle, y + 146 + i * 44.0f, lines[i], skin.soft);
	out.centered(face::REGULAR, 28, middle, y + h - 50, hint, accent);
}

} // namespace front_draw
