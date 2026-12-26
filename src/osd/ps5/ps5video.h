// license:BSD-3-Clause
//============================================================
//
//  ps5video.h - PS5 VideoOut presentation
//
//============================================================
#ifndef MAME_OSD_PS5_PS5VIDEO_H
#define MAME_OSD_PS5_PS5VIDEO_H

#pragma once

#include "ps5display.h"

#include <cstddef>
#include <cstdint>
#include <memory>


class render_target;
class running_machine;


//============================================================
//  ps5_video - per-machine render target and software render
//============================================================

class ps5_video
{
public:
	ps5_video(running_machine &machine);
	~ps5_video();

	bool init(unsigned width, unsigned height);

	// draw the UI target and present it
	void update(bool skip_redraw);

	render_target *target() const { return m_target; }

private:
	running_machine &m_machine;
	ps5_display *m_display;
	render_target *m_target;
	std::unique_ptr<std::uint32_t[]> m_frame;  // linear frame drawn by the software renderer
};

#endif // MAME_OSD_PS5_PS5VIDEO_H
