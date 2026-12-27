// license:BSD-3-Clause
//============================================================
//
//  ps5art.h - pictures and descriptions for the frontend
//
//============================================================
#ifndef MAME_OSD_PS5_PS5ART_H
#define MAME_OSD_PS5_PS5ART_H

#pragma once

#include "ps5net.h"
#include "ps5ui.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <list>
#include <map>
#include <mutex>
#include <string>
#include <thread>


// a PNG file as it is, see-through parts included; null when it is not one
std::shared_ptr<front_image const> ps5_read_picture(std::string const &path);


class ps5_artwork : public front_cards
{
public:
	// [home] is MAME's; [download] allows asking ArcadeDB for what is missing
	ps5_artwork(std::string const &home, bool italian, bool download);
	virtual ~ps5_artwork();

	virtual front_card get(front_game const &game, front_shot shot, int max_width, int max_height) override;

private:
	using clock = std::chrono::steady_clock;

	struct request
	{
		std::string rom;
		bool vertical = false;
		front_shot shot = front_shot::INGAME;
		int max_width = 0;
		int max_height = 0;
		bool operator==(request const &that) const
		{
			return (rom == that.rom) && (shot == that.shot) && (max_width == that.max_width) && (max_height == that.max_height);
		}
	};

	struct picture
	{
		request what;
		front_card::picture state = front_card::picture::LOADING;
		std::shared_ptr<front_image const> image;
		clock::time_point retry_at = clock::time_point::max();
	};

	struct description
	{
		bool known = false;             // ArcadeDB answered, even if with nothing
		std::string genre;
		std::string players;
		std::string pictures[unsigned(front_shot::COUNT)];
	};

	void run();
	void work(request const &what);
	bool settled(request const &what);
	bool download(std::string const &url, std::size_t limit, std::string const &path, std::string &data);
	bool describe(std::string const &rom, bool from_network, description &result);
	void publish(request const &what, front_card::picture state, std::shared_ptr<front_image const> image);
	std::shared_ptr<front_image const> find_picture(request const &what, bool &known_missing) const;
	std::string cache_path(std::string const &rom, char const *name) const;

	std::string const m_home;
	std::string const m_cache;
	bool const m_italian;
	bool const m_download;

	std::mutex m_lock;                  // guards everything below but the thread
	std::condition_variable m_wake;
	std::list<picture> m_pictures;      // most recently used first
	std::map<std::string, description> m_descriptions;
	request m_wanted;
	bool m_pending = false;
	clock::time_point m_offline_until;

	std::atomic<bool> m_stop{ false };
	std::thread m_thread;
};

#endif // MAME_OSD_PS5_PS5ART_H
