// license:BSD-3-Clause
//============================================================
//
//  ps5front.h - the frontend shown before and between games
//
//============================================================
#ifndef MAME_OSD_PS5_PS5FRONT_H
#define MAME_OSD_PS5_PS5FRONT_H

#pragma once

#include "ps5art.h"
#include "ps5ui.h"
#include "ps5video.h"

#include <string>
#include <vector>


// kept for the life of the process, so that coming back from a game finds the
// list as it was left
class ps5_frontend
{
public:
	ps5_frontend(std::string const &home, bool italian, bool download);

	// lists the games found in [folders] and lets one be picked; its ROM name
	// is left in [rom] when the answer is LAUNCH.  The video settings can be
	// changed there, and are saved
	front_ui::action run(std::vector<std::string> const &folders, ps5_video_settings video, std::string &rom);

	// says why a game did not start, the next time the list is shown
	void report_failure(std::string const &rom, std::string const &errors);

private:
	void save_filters();
	void show_settings(ps5_video_settings const &video, bool uhd_display);

	bool const m_italian;
	std::string const m_folder;         // the frontend's own files
	ps5_artwork m_artwork;
	front_ui m_ui;
	std::vector<front_game> m_systems;  // all of them, listed once
	std::vector<int> m_indices;         // their places in MAME's list
	std::string m_saved_filters;
};

#endif // MAME_OSD_PS5_PS5FRONT_H
