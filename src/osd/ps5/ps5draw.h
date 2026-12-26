// license:BSD-3-Clause
//============================================================
//
//  ps5draw.h - type, shapes and a frame to put them on
//
//  Shared by the frontend inside ProsperoArcade and the standalone
//  one (frontend/).  Depends on neither MAME nor the console.
//
//============================================================
#ifndef MAME_OSD_PS5_PS5DRAW_H
#define MAME_OSD_PS5_PS5DRAW_H

#pragma once

#include "ps5ui.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>


namespace front_draw {

constexpr std::uint32_t rgb(unsigned hex)
{
	return 0xff000000U | ((hex & 0xff) << 16) | (hex & 0xff00) | ((hex >> 16) & 0xff);
}

//============================================================
//  skin - the colours and shapes of everything
//============================================================

struct look
{
	std::uint32_t text  = rgb(0xffffff);
	std::uint32_t soft  = rgb(0xb9bdd0);    // less important text
	std::uint32_t ink   = rgb(0x0b0c14);    // text on the accent colour
	std::uint32_t panel = rgb(0x12131e);
	std::uint32_t shade = rgb(0x000000);    // what pictures behind text are dimmed with
	std::uint32_t star  = rgb(0xffd21f);    // favourites, and what blinks
	std::uint32_t alarm = rgb(0xff5a5f);
	std::uint32_t accent = 0;               // one for everything, instead of each game's own
	// a colour for each row of dots
	std::uint32_t logo[7] = { rgb(0xfff6a0), rgb(0xffec4a), rgb(0xffd21f), rgb(0xffb01c), rgb(0xff8a1f), rgb(0xff6230), rgb(0xf0403e) };
	// cross, circle, square, triangle
	std::uint32_t buttons[4] = { rgb(0x8fb6ff), rgb(0xff7b7b), rgb(0xffa8e0), rgb(0x6fe7a0) };
	std::shared_ptr<front_image const> button_pictures[4];
	std::shared_ptr<front_image const> logo_picture;    // in place of the first screen's name
	float corners = 1;                      // how round they are
	bool scan_lines = true;
};

// what everything is drawn with; changed between a frame and the next
inline look skin;

// TrueType files in place of the built-in letters, or nothing; false when
// one is not a font, and then nothing changes
bool set_fonts(std::string regular, std::string bold);


std::string upper(std::string_view text);

// 43051 as 43.051, or 43,051
std::string with_dots(unsigned number, char const *dot);

inline std::uint32_t mix(std::uint32_t under, std::uint32_t over, unsigned alpha)
{
	// alpha is 0-256; two channels at a time
	std::uint32_t const rb = (((under & 0xff00ff) * (256 - alpha) + (over & 0xff00ff) * alpha) >> 8) & 0xff00ff;
	std::uint32_t const g = (((under & 0x00ff00) * (256 - alpha) + (over & 0x00ff00) * alpha) >> 8) & 0x00ff00;
	return 0xff000000U | rb | g;
}

std::uint32_t from_hue(float hue, float saturation, float value);


//============================================================
//  type
//============================================================

enum class face { REGULAR, BOLD };

// sizes and widths are in pixels here
float text_width(face which, int size, std::string_view text);

// what fits in [width], with an ellipsis when something is cut
std::string fit(face which, int size, std::string_view text, int width);
std::vector<std::string> wrap(face which, int size, std::string_view text, int width, unsigned max_lines);

// how many dots wide a text in blocky letters is
int pixel_width(std::string_view text);


//============================================================
//  canvas - a frame, addressed in 1/1080ths of its height
//============================================================

class canvas
{
public:
	canvas(std::uint32_t *pixels, int width, int height)
		: m_pixels(pixels), m_width(width), m_height(height), m_scale(height / 1080.0f)
		, m_first(0), m_last(height), m_top(0), m_bottom(height)
	{
	}

	int px(float value) const { return int(std::lround(value * m_scale)); }
	int width() const { return m_width; }
	int height() const { return m_height; }
	std::uint32_t *row(int y) { return m_pixels + std::size_t(y) * m_width; }

	// only these rows, whatever the clipping: for threads that share a frame
	void band(int top, int bottom) { m_first = top; m_last = bottom; unclip(); }

	void clip(int top, int bottom) { clip_pixels(px(top), px(bottom)); }
	void clip_pixels(int top, int bottom) { m_top = std::max(top, m_first); m_bottom = std::min(bottom, m_last); }
	void unclip() { m_top = m_first; m_bottom = m_last; }
	bool in_sight(int top, int bottom) const { return (top < m_bottom) && (bottom > m_top); }

	void blend(int x, int y, std::uint32_t color, unsigned alpha)
	{
		if ((x >= 0) && (x < m_width) && (y >= m_top) && (y < m_bottom))
		{
			std::uint32_t &pixel = row(y)[x];
			pixel = (alpha >= 256) ? color : mix(pixel, color, alpha);
		}
	}

	// a filled rectangle with round corners; [alpha] is 0-256
	void panel(float x, float y, float w, float h, float radius, std::uint32_t color, unsigned alpha)
	{
		int const x0 = px(x), y0 = px(y), x1 = px(x + w), y1 = px(y + h);
		float const r = std::min({ radius * skin.corners * m_scale, (x1 - x0) / 2.0f, (y1 - y0) / 2.0f });
		int const corner = int(std::ceil(r));
		for (int py = std::max(y0, m_top); py < std::min(y1, m_bottom); py++)
		{
			int left = x0, right = x1;
			if ((py < y0 + corner) || (py >= y1 - corner))
			{
				left = std::min(x0 + corner, x1);
				right = std::max(x1 - corner, left);
				for (int pix = x0; pix < x1; pix = (pix == left - 1) ? std::max(right, left) : (pix + 1))
				{
					float const cover = 0.5f - distance(pix, py, x0, y0, x1, y1, r);
					if (cover > 0)
						blend(pix, py, color, (cover >= 1) ? alpha : unsigned(alpha * cover));
				}
			}
			run(left, right, py, color, alpha);
		}
	}

	// light around a rectangle, or just its outline when [spread] is thin
	void glow(float x, float y, float w, float h, float radius, float spread, std::uint32_t color, unsigned alpha)
	{
		int const x0 = px(x), y0 = px(y), x1 = px(x + w), y1 = px(y + h);
		int const reach = px(spread);
		float const r = radius * skin.corners * m_scale;
		for (int py = std::max(y0 - reach, m_top); py < std::min(y1 + reach, m_bottom); py++)
			for (int pix = std::max(x0 - reach, 0); pix < std::min(x1 + reach, m_width); pix++)
			{
				if ((py >= y0 + r) && (py < y1 - r) && (pix >= x0) && (pix < x1))
				{
					pix = x1 - 1;       // nothing to do inside
					continue;
				}
				float const d = distance(pix, py, x0, y0, x1, y1, r);
				if ((d > -1.0f) && (d < reach))
				{
					float const fade = 1.0f - std::max(d, 0.0f) / reach;
					blend(pix, py, color, unsigned(alpha * fade * fade * std::min(d + 1.0f, 1.0f)));
				}
			}
	}

	void outline(float x, float y, float w, float h, float radius, float thickness, std::uint32_t color, unsigned alpha)
	{
		int const x0 = px(x), y0 = px(y), x1 = px(x + w), y1 = px(y + h);
		float const r = radius * skin.corners * m_scale, line = std::max(thickness * m_scale, 1.0f), side = std::max(r, line + 1);
		for (int py = std::max(y0, m_top); py < std::min(y1, m_bottom); py++)
			for (int pix = std::max(x0, 0); pix < std::min(x1, m_width); pix++)
			{
				if ((py >= y0 + side) && (py < y1 - side) && (pix == int(x0 + line + 1)))
					pix = std::max(pix, int(x1 - line - 1));
				float const d = distance(pix, py, x0, y0, x1, y1, r);
				float const cover = std::min(0.5f - d, d + line + 0.5f);
				if (cover > 0)
					blend(pix, py, color, unsigned(alpha * std::min(cover, 1.0f)));
			}
	}

	// [y] is the middle of the line; returns where the text ends
	float text(face which, int size, float x, float y, std::string_view text, std::uint32_t color, unsigned alpha = 256, float left = -1, float right = 1e9f);
	int text_width(face which, int size, std::string_view text) const { return int(std::ceil(front_draw::text_width(which, px(size), text) / m_scale)); }
	std::string fit(face which, int size, std::string_view text, int width) const { return front_draw::fit(which, px(size), text, px(width)); }
	std::vector<std::string> wrap(face which, int size, std::string_view text, int width, unsigned lines) const { return front_draw::wrap(which, px(size), text, px(width), lines); }

	void centered(face which, int size, float x, float y, std::string_view words, std::uint32_t color, unsigned alpha = 256)
	{
		text(which, size, x - text_width(which, size, words) / 2.0f, y, words, color, alpha);
	}

	// blocky letters, [cell] is the size of a dot; [y] is the middle of the capitals
	void dots(float x, float y, int cell, std::string_view text, std::uint32_t color, unsigned alpha = 256);
	int dots_width(int cell, std::string_view text) const;
	std::string fit_dots(int cell, std::string_view text, int width) const;

	void square(int x, int y, int size, std::uint32_t color, unsigned alpha = 256)
	{
		for (int row = 0; row < size; row++)
			for (int column = 0; column < size; column++)
				blend(x + column, y + row, color, alpha);
	}

	// a picture already prepared by make_tube, with round corners
	void screen(front_image const &image, int x0, int y0, float radius)
	{
		float const r = radius * skin.corners * m_scale;
		int const corner = std::min(int(std::ceil(r)), image.width / 2);
		for (int y = 0; y < image.height; y++)
		{
			if ((y0 + y < m_top) || (y0 + y >= m_bottom))
				continue;
			std::uint32_t const *const from = &image.pixels[std::size_t(y) * image.width];
			int left = 0, right = image.width;
			if ((y < corner) || (y >= image.height - corner))
			{
				left = corner;
				right = image.width - corner;
				for (int x = 0; x < image.width; x = (x == left - 1) ? right : (x + 1))
				{
					float const cover = std::clamp(0.5f - distance(x, y, 0, 0, image.width, image.height, r), 0.0f, 1.0f);
					if (cover > 0)
						blend(x0 + x, y0 + y, from[x], unsigned(cover * 256));
				}
			}
			int const first = std::max(left, -x0), last = std::min(right, m_width - x0);
			if (first < last)
				std::copy(from + first, from + last, row(y0 + y) + x0 + first);
		}
	}

	// a picture with see-through parts, in pixels
	void picture(front_image const &image, int x0, int y0, unsigned alpha = 256)
	{
		for (int y = std::max(m_top - y0, 0); y < std::min(m_bottom - y0, image.height); y++)
			for (int x = 0; x < image.width; x++)
			{
				std::uint32_t const pixel = image.pixels[std::size_t(y) * image.width + x];
				unsigned const cover = pixel >> 24;
				if (cover)
					blend(x0 + x, y0 + y, pixel | 0xff000000U, (cover + (cover >> 7)) * alpha >> 8);
			}
	}

private:
	void run(int left, int right, int y, std::uint32_t color, unsigned alpha)
	{
		left = std::max(left, 0);
		right = std::min(right, m_width);
		std::uint32_t *const pixels = row(y);
		if (alpha >= 256)
			for (int x = left; x < right; x++)
				pixels[x] = color;
		else
			for (int x = left; x < right; x++)
				pixels[x] = mix(pixels[x], color, alpha);
	}

	// how far outside a round rectangle the middle of a pixel is
	static float distance(int x, int y, int x0, int y0, int x1, int y1, float radius)
	{
		float const dx = std::max(x0 + radius - (x + 0.5f), (x + 0.5f) - (x1 - radius));
		float const dy = std::max(y0 + radius - (y + 0.5f), (y + 0.5f) - (y1 - radius));
		float const outside = ((dx > 0) && (dy > 0)) ? std::sqrt(dx * dx + dy * dy) : std::max(dx, dy);
		return outside - radius;
	}

	std::uint32_t *const m_pixels;
	int const m_width;
	int const m_height;
	float const m_scale;
	int m_first, m_last;                // the band
	int m_top, m_bottom;                // the part of it that is not clipped
};


//============================================================
//  the pad's buttons
//============================================================

// a face button, as pixel art on a dark disc; returns where it ends
float draw_button(canvas &out, float x, float y, front_ui::key which);

// the directional pad with left, right or both lit
float draw_arrows(canvas &out, float x, float y, bool left, bool right);

float draw_key_name(canvas &out, float x, float y, std::string_view name);

// a favourite's star, [y] is its middle
void draw_star(canvas &out, float x, float y, std::uint32_t color, unsigned alpha);

// a name in the logo's letters and colours; a long one gets smaller letters
void draw_logo(canvas &out, float x, float y, std::string const &name, int width);

// a message in the middle of the screen; [shout] writes its title in the logo's letters
void draw_box(canvas &out, std::string const &title, std::string const &text, std::string const &hint, bool shout, std::uint32_t accent);

} // namespace front_draw

#endif // MAME_OSD_PS5_PS5DRAW_H
