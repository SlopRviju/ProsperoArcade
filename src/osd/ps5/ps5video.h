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
#include "ps5pool.h"
#include "ps5raster.h"
#include "ps5settings.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>


class render_target;
class running_machine;
struct slider_state;
namespace ui { class menu_item; }


//============================================================
//  frames
//============================================================

// the threads that draw, started the first time they are needed
ps5_pool &ps5_drawing_threads();

// the display, opened as the settings say the first time
ps5_display *ps5_open_display(bool uhd);

// 4K was asked for when the display was opened, in vain
bool ps5_uhd_refused();

// shows a frame of the display's size, or of half of it; [draw] fills rows
// [top] to [bottom] - 1, on several threads at once
void ps5_show_frame(ps5_display &display, bool half, std::function<void (unsigned top, unsigned bottom, std::uint32_t *rows, unsigned worker)> const &draw);


//============================================================
//  ps5_video - per-machine render target
//============================================================

class ps5_video
{
public:
	ps5_video(running_machine &machine, bool italian);
	~ps5_video();

	bool init(ps5_video_settings const &settings);

	// draw the UI target and present it
	void update(bool skip_redraw);

	render_target *target() const { return m_target; }

	// for MAME's slider menu, which changes the settings
	std::vector<ui::menu_item> sliders();
	ps5_video_settings const &settings() const { return m_settings; }

private:
	void measure(double milliseconds);

	running_machine &m_machine;
	ps5_video_words const &m_words;
	ps5_video_settings m_settings;
	ps5_display *m_display;
	render_target *m_target;
	ps5_raster m_raster;
	std::vector<std::unique_ptr<slider_state> > m_sliders;

	bool m_too_slow;                    // 4K was more than this game can afford
	unsigned m_frames;                  // since the time was last looked at
	double m_time;
	bool m_reported;
};

#endif // MAME_OSD_PS5_PS5VIDEO_H
