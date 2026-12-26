// license:BSD-3-Clause
//============================================================
//
//  ps5display.h - the PS5's VideoOut port
//
//============================================================
#ifndef MAME_OSD_PS5_PS5DISPLAY_H
#define MAME_OSD_PS5_PS5DISPLAY_H

#pragma once

#include "ps5sys.h"

#include <cstddef>
#include <cstdint>
#include <memory>


//============================================================
//  ps5_display - the VideoOut port and its scan-out buffers
//
//  Opened on first use and kept for the life of the process,
//  since MAME starts a new running_machine every time it goes
//  back to the system selection menu.
//============================================================

class ps5_display
{
public:
	~ps5_display();

	// open the display at the requested size, or at 1920x1080 if it cannot be
	// had; once open it stays as it is, and is returned again
	static ps5_display *open(unsigned width, unsigned height);
	static void close();

	unsigned width() const { return m_width; }
	unsigned height() const { return m_height; }

	// swizzle a linear width x height frame into the back buffer and flip it
	void present(std::uint32_t const *frame);

	// the same in pieces: put() may be called from several threads at once,
	// between begin() and flip(), until every row is there; [top] and [rows]
	// are multiples of 4
	void begin();
	void put(unsigned top, unsigned rows, std::uint32_t const *pixels) const;
	void flip();

private:
	static constexpr unsigned BUFFER_COUNT = 2;

	// 64 KiB tiles of 512x128 pixels (32-bit), as laid out for display
	static constexpr unsigned TILE_WIDTH = 512;
	static constexpr unsigned TILE_HEIGHT = 128;
	static constexpr unsigned TILE_PIXELS = TILE_WIDTH * TILE_HEIGHT;

	ps5_display(unsigned width, unsigned height);

	bool init();
	void shutdown();

	static std::uint32_t tile_offset(unsigned x, unsigned y);
	static std::size_t tiled_buffer_pixels(unsigned width, unsigned height);

	void build_tile_tables();
	void wait_flip();

	static std::unique_ptr<ps5_display> s_instance;

	unsigned const m_width;
	unsigned const m_height;

	int m_handle;
	SceKernelEqueue m_flip_queue;
	std::intptr_t m_phys_addr;
	std::size_t m_phys_size;
	SceVideoOutBuffers m_buffers[BUFFER_COUNT];
	unsigned m_back_buffer;
	std::int64_t m_frame_id;
	bool m_flip_pending;

	std::unique_ptr<std::uint32_t[]> m_column_offset; // tiled offset of each 4-pixel column group
	std::uint32_t m_row_offset[TILE_HEIGHT];          // tiled offset of each row inside a tile band
};

#endif // MAME_OSD_PS5_PS5DISPLAY_H
