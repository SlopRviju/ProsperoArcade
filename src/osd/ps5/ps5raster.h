// license:BSD-3-Clause
//============================================================
//
//  ps5raster.h - draws MAME's primitives, a band at a time
//
//  Several threads can each draw a band of the same frame.
//  The game's own picture goes through a scaler, and can look
//  as on an arcade monitor with a bezel around it; everything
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
#include <memory>
#include <vector>


class render_container;
class render_primitive;
class render_primitive_list;


struct ps5_box
{
	float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
	float width() const { return x1 - x0; }
	float height() const { return y1 - y0; }
	bool operator==(ps5_box const &) const = default;
};


// a picture as big as the frame, over the game and under MAME's menus
struct ps5_overlay
{
	int width = 0, height = 0;
	std::vector<std::uint32_t> pixels;  // 0xAABBGGRR, the colours already multiplied by A

	struct run { int from, to; bool solid; };
	std::vector<run> runs;              // what there is to draw of every row...
	std::vector<unsigned> rows;         // ...which starts here in [runs]

	void find_runs();                   // when the pixels are there
};


class ps5_raster
{
public:
	explicit ps5_raster(ps5_pool &pool);

	// where the game's monitors are; false when MAME shows artwork around them,
	// or there is none to put a bezel around.  Do this first: it also takes away
	// the containers that MAME leaves on primitives it uses again
	static bool find_screens(render_primitive_list &list, render_container const *menus, std::vector<ps5_box> &screens);

	// looks at what there is to draw, on a frame of this size: [bezel] goes under
	// [menus], [top] over everything; the list must
	// stay as it is until the last band is drawn
	void begin(render_primitive_list const &list, unsigned width, unsigned height, ps5_filter filter,
			ps5_tube tube = ps5_tube::OFF, ps5_overlay const *bezel = nullptr, render_container const *menus = nullptr, ps5_overlay const *top = nullptr);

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

	// how much light each pixel of a monitor's glass lets through
	struct glass
	{
		int width = 0, height = 0;
		ps5_tube tube = ps5_tube::OFF;
		std::vector<std::uint8_t> light;
	};

	// a game's screen, upright and in the display's format
	struct picture
	{
		int left, right, top, bottom;   // where it goes
		int width, height;
		std::vector<std::uint32_t> pixels;
		std::vector<tap> across, down;

		// on an arcade monitor: every row at its final width, and where the
		// middle of the picture is in the source
		ps5_tube tube = ps5_tube::OFF;
		std::shared_ptr<glass const> front;
		render_container const *container = nullptr;
		bool turned = false;
		int wide_width = 0;
		std::vector<std::uint32_t> wide;
		float middle_u = 0, half_u = 0, middle_v = 0, half_v = 0;
		float doubled = 1;              // rows for each of the monitor's lines
		float gaps = 0;                 // how dark it is between two lines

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
		ps5_overlay const *overlay;     // or this, and no primitive
		int top, bottom;                // rows it may touch
	};

	// what a thread needs for itself
	struct scratch
	{
		std::vector<std::uint32_t> span;
		std::vector<std::uint32_t> rows;
	};

	bool prepare_picture(render_primitive const &prim, picture &out, ps5_filter filter, ps5_tube tube);
	std::shared_ptr<glass const> make_glass(int width, int height, ps5_tube tube) const;
	void prepare_phosphors(bool turned);
	bool on_the_glass(render_primitive const &prim, float &x, float &y) const;
	void draw_tube(picture const &from, int top, int bottom, std::uint32_t *rows, scratch &space) const;
	void draw_overlay(ps5_overlay const &from, int top, int bottom, std::uint32_t *rows) const;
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
	std::vector<std::int16_t> m_phosphors[2];   // upright and turned, some rows of them
	int m_phosphors_width[2] = { 0, 0 };
	int m_phosphors_dot[2] = { 0, 0 };
};

#endif // MAME_OSD_PS5_PS5RASTER_H
