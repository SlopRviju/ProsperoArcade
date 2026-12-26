// license:BSD-3-Clause
//============================================================
//
//  ps5raster.h - draws MAME's primitives, a band at a time
//
//  Several threads can each draw a band of the same frame.
//  The game's own picture goes through a scaler; everything
//  else is drawn as MAME's software renderer does.
//
//============================================================
#ifndef MAME_OSD_PS5_PS5RASTER_H
#define MAME_OSD_PS5_PS5RASTER_H

#pragma once

#include "ps5pool.h"
#include "ps5settings.h"

#include <cstddef>
#include <cstdint>
#include <vector>


class render_primitive;
class render_primitive_list;


class ps5_raster
{
public:
	explicit ps5_raster(ps5_pool &pool);

	// looks at what there is to draw, on a frame of this size; the list must
	// stay as it is until the last band is drawn
	void begin(render_primitive_list const &list, unsigned width, unsigned height, ps5_filter filter);

	// draws rows [top] to [bottom] - 1; pixels are 0xffBBGGRR.  [worker] is
	// the pool's: two threads never have the same one
	void draw(unsigned top, unsigned bottom, std::uint32_t *rows, unsigned worker);

private:
	// what one pixel of an axis is made of: four neighbours and their weights
	struct tap
	{
		int first;
		std::int16_t weight[4];         // 16384 altogether
	};

	// a game's screen, upright and in the display's format
	struct picture
	{
		int left, right, top, bottom;   // where it goes
		int width, height;
		std::vector<std::uint32_t> pixels;
		std::vector<tap> across, down;

		static constexpr int MARGIN = 4; // copies of the edge pixels, on both sides
		int stride() const { return width + 2 * MARGIN; }
		std::uint32_t *row(int y) { return &pixels[std::size_t(y) * stride() + MARGIN]; }
		std::uint32_t const *row(int y) const { return &pixels[std::size_t(y) * stride() + MARGIN]; }
		void resize(int w, int h);
		void fill_margins(int y);
	};

	struct item
	{
		render_primitive const *prim;
		int picture;                    // index into m_pictures, or -1
		int top, bottom;                // rows it may touch
	};

	// what a thread needs for itself
	struct scratch
	{
		std::vector<std::uint32_t> span;
		std::vector<std::uint32_t> rows;
	};

	bool prepare_picture(render_primitive const &prim, picture &out, ps5_filter filter);
	void double_picture(picture &from, picture &to);
	void draw_picture(picture const &from, int top, int bottom, std::uint32_t *rows, scratch &space) const;
	void draw_quad(render_primitive const &prim, int top, int bottom, std::uint32_t *rows, scratch &space) const;
	void draw_rect(render_primitive const &prim, int top, int bottom, std::uint32_t *rows) const;
	void draw_line(render_primitive const &prim, int top, int bottom, std::uint32_t *rows) const;

	static std::vector<tap> &make_taps(std::vector<tap> &taps, int count, double start, double step, bool smooth);

	ps5_pool &m_pool;
	int m_width;
	int m_height;
	std::vector<item> m_items;
	std::vector<picture> m_pictures;    // kept from frame to frame for their memory
	std::vector<scratch> m_scratch;     // one for each of the pool's threads
	picture m_spare;
};

#endif // MAME_OSD_PS5_PS5RASTER_H
