// license:BSD-3-Clause
//============================================================
//
//  osdps5.h - PS5 OSD interface
//
//============================================================
#ifndef MAME_OSD_PS5_OSDPS5_H
#define MAME_OSD_PS5_OSDPS5_H

#pragma once

#include "ps5log.h"
#include "ps5video.h"

#include "modules/lib/osdobj_common.h"

#include <memory>
#include <string>
#include <vector>


//============================================================
//  Defines
//============================================================

#define PS5OPTION_FRONTEND      "ps5_frontend"
#define PS5OPTION_ARTWORK       "ps5_artwork"


//============================================================
//  TYPE DEFINITIONS
//============================================================

class ps5_text_input;

class ps5_options : public osd_options
{
public:
	ps5_options();

	ps5_video_settings video() const { return ps5_video_settings::parse(value(PS5OPTION_RESOLUTION), value(PS5OPTION_FILTER)); }
	bool italian() const;
	bool frontend() const { return bool_value(PS5OPTION_FRONTEND); }
	bool artwork() const { return bool_value(PS5OPTION_ARTWORK); }

private:
	static const options_entry s_option_entries[];
};


class ps5_osd_interface : public osd_common_t
{
public:
	ps5_osd_interface(ps5_options &options);
	virtual ~ps5_osd_interface();

	// general overridables
	virtual void init(running_machine &machine) override;
	virtual void update(bool skip_redraw) override;
	virtual void input_update(bool relative_reset) override;
	virtual void check_osd_inputs() override;

	// input overridables
	virtual void customize_input_type_list(std::vector<input_type_entry> &typelist) override;

	// osd_output interface
	virtual void output_callback(osd_output_channel channel, const util::format_argument_pack<char> &args) override;

	virtual bool video_init() override;
	virtual void video_exit() override;
	virtual std::vector<ui::menu_item> get_slider_list() override;

	virtual void process_events() override { }
	virtual bool has_focus() const override { return true; }

	virtual ps5_options &options() override { return m_options; }

private:
	virtual void osd_exit() override;
	void save_video_settings();

	ps5_options &m_options;
	std::unique_ptr<ps5_video> m_video;
	std::unique_ptr<ps5_text_input> m_text;
};


//============================================================
//  ps5main.cpp
//============================================================

// shows a system notification
void ps5_notify(const char *format, ...) __attribute__((format(printf, 1, 2)));

// MAME home directory selected at startup (roms, cfg, nvram...)
const std::string &ps5_home_directory();

// writes the video settings to mame.ini
void ps5_save_video_settings(ps5_video_settings const &settings);


//============================================================
//  ps5input.cpp
//============================================================

// initialises the user and pad libraries, the first time it is called
void ps5_prepare_pads();

// the first player's pad handle and user, or -1 when there is none
int ps5_primary_pad_handle();
int ps5_primary_user();


//============================================================
//  ps5text.cpp
//============================================================

// true while a MAME menu is open (updated every frame)
bool ps5_menu_active();

// true while the on-screen keyboard has the first player's pad
bool ps5_keyboard_active();


//============================================================
//  ps5lib.cpp
//============================================================

// true when generated code can be made executable (JIT for the DRC)
bool ps5_jit_probe(std::string &report);

#endif // MAME_OSD_PS5_OSDPS5_H
