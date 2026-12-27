// license:BSD-3-Clause
//============================================================
//
//  ps5video.h - PS5 VideoOut presentation
//
//============================================================
#ifndef MAME_OSD_PS5_PS5VIDEO_H
#define MAME_OSD_PS5_PS5VIDEO_H

#pragma once

#include "ps5bezel.h"
#include "ps5display.h"
#include "ps5pool.h"
#include "ps5raster.h"
#include "ps5settings.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>


class ps5_pause_menu;
class render_primitive_list;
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

// the settings as a panel; 4K cannot start on a display opened at 1080p
std::vector<front_setting> ps5_video_panel(ps5_video_settings const &settings, bool italian, bool uhd_display);

// shows a frame of the display's size, or of half of it; [draw] fills rows
// [top] to [bottom] - 1, on several threads at once
void ps5_show_frame(ps5_display &display, bool half, std::function<void (unsigned top, unsigned bottom, std::uint32_t *rows, unsigned worker)> const &draw);


//============================================================
//  ps5_video - per-machine render target
//============================================================

class ps5_video
{
public:
	// [home] is MAME's, where bezels and pictures are; [download] as in ps5_bezel
	ps5_video(running_machine &machine, std::string const &home, bool italian, bool download);
	~ps5_video();

	bool init(ps5_video_settings const &settings);

	// draw the UI target and present it, with a menu over it if there is one
	void update(bool skip_redraw, ps5_pause_menu *menu = nullptr);

	render_target *target() const { return m_target; }

	// for MAME's slider menu, which changes the settings
	std::vector<ui::menu_item> sliders();
	ps5_video_settings const &settings() const { return m_settings; }
	void change_settings(ps5_video_settings const &settings);
	std::vector<front_setting> panel() const;

private:
	void measure(double milliseconds);
	std::shared_ptr<ps5_bezel::made const> make_room(render_primitive_list &list, unsigned width, unsigned height, ps5_tube tube);

	running_machine &m_machine;
	ps5_video_words const &m_words;
	ps5_video_settings m_settings;
	ps5_display *m_display;
	render_target *m_target;
	ps5_raster m_raster;
	std::unique_ptr<ps5_bezel> m_bezel;
	std::string const m_home;
	bool const m_italian, m_download;
	bool m_flat_panel;                  // the game has an LCD, not a monitor
	std::vector<std::unique_ptr<slider_state> > m_sliders;

	bool m_too_slow;                    // 4K was more than this game can afford
	unsigned m_frames;                  // since the time was last looked at
	double m_time;
	bool m_reported;
};

#endif // MAME_OSD_PS5_PS5VIDEO_H
