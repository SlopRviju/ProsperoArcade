// license:BSD-3-Clause
//============================================================
//
//  ps5bezel.h - what is around the game's picture
//
//============================================================
#ifndef MAME_OSD_PS5_PS5BEZEL_H
#define MAME_OSD_PS5_PS5BEZEL_H

#pragma once

#include "ps5raster.h"
#include "ps5settings.h"
#include "ps5ui.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>


class ps5_bezel
{
public:
	struct game
	{
		std::string rom, parent;        // the pictures of the parent do for a clone
		std::string title, maker, year;
		bool vertical = false;
	};

	// where to look: the user's own in [home]/bezels, the game's pictures where
	// the game list has them; with [download] those that are missing are asked for
	ps5_bezel(std::string const &home, bool italian, bool download, game const &about);
	~ps5_bezel();

	// a bezel for monitors that would be at [screens] on a frame of this size;
	// it is made on a thread, and until then there is none
	struct made
	{
		ps5_overlay picture;
		ps5_box from, to;               // where the monitors were, and are to go
	};
	std::shared_ptr<made const> get(std::vector<ps5_box> const &screens, int width, int height, ps5_tube tube);

	// what one is made of
	struct pieces
	{
		std::shared_ptr<front_image const> left, right, scene;
	};
	static std::shared_ptr<made const> compose(game const &about, pieces const &from, std::vector<ps5_box> const &screens, int width, int height, ps5_tube tube);

	// from a picture with a see-through window, 0xAABBGGRR; null without one
	static std::shared_ptr<made const> fit(front_image const &own, std::vector<ps5_box> const &screens, int width, int height);

private:
	struct request
	{
		std::vector<ps5_box> screens;
		int width = 0, height = 0;
		ps5_tube tube = ps5_tube::OFF;
		bool operator==(request const &) const = default;
	};

	void work(request const &what);
	std::shared_ptr<front_image const> own() const;
	pieces find_pieces(request const &what, bool download);
	void publish(std::shared_ptr<made const> result);

	std::string const m_home;
	bool const m_italian;
	bool const m_download;
	game const m_game;

	request m_request;
	std::mutex m_lock;
	std::shared_ptr<made const> m_made;
	std::atomic<bool> m_stop{ false };
	std::thread m_thread;
};

#endif // MAME_OSD_PS5_PS5BEZEL_H
