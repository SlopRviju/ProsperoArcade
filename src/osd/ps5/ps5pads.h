// license:BSD-3-Clause
//============================================================
//
//  ps5pads.h - the pads, as a frontend's screen wants them
//
//============================================================
#ifndef MAME_OSD_PS5_PS5PADS_H
#define MAME_OSD_PS5_PS5PADS_H

#pragma once

#include "ps5log.h"
#include "ps5sys.h"
#include "ps5ui.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <utility>
#include <vector>


// initialises the user and pad libraries, the first time it is called
void ps5_prepare_pads();


// what is held, the left stick included, as front_ui's keys
inline unsigned front_keys(ScePadData const &data)
{
	static constexpr std::pair<std::uint32_t, unsigned> KEYS[] = {
			{ SCE_PAD_BUTTON_UP, front_ui::UP },
			{ SCE_PAD_BUTTON_DOWN, front_ui::DOWN },
			{ SCE_PAD_BUTTON_LEFT, front_ui::LEFT },
			{ SCE_PAD_BUTTON_RIGHT, front_ui::RIGHT },
			{ SCE_PAD_BUTTON_CROSS, front_ui::CROSS },
			{ SCE_PAD_BUTTON_CIRCLE, front_ui::CIRCLE },
			{ SCE_PAD_BUTTON_SQUARE, front_ui::SQUARE },
			{ SCE_PAD_BUTTON_TRIANGLE, front_ui::TRIANGLE },
			{ SCE_PAD_BUTTON_L1, front_ui::L1 },
			{ SCE_PAD_BUTTON_R1, front_ui::R1 },
			{ SCE_PAD_BUTTON_L2, front_ui::L2 },
			{ SCE_PAD_BUTTON_R2, front_ui::R2 },
			{ SCE_PAD_BUTTON_OPTIONS, front_ui::OPTIONS } };

	unsigned result = 0;
	for (auto const &[button, key] : KEYS)
		if (data.buttons & button)
			result |= key;
	if (data.left_y < 64) result |= front_ui::UP;
	if (data.left_y > 192) result |= front_ui::DOWN;
	if (data.left_x < 64) result |= front_ui::LEFT;
	if (data.left_x > 192) result |= front_ui::RIGHT;
	return result;
}


// every signed-in user's pad; MAME opens them itself, so these are closed
// before a game starts
class front_pads
{
public:
	front_pads()
	{
		ps5_prepare_pads();
		int users[SCE_USER_SERVICE_MAX_LOGIN_USERS];
		std::fill(std::begin(users), std::end(users), SCE_USER_SERVICE_USER_ID_INVALID);
		if (sceUserServiceGetLoginUserIdList(users))
			return;
		for (int const user : users)
		{
			if (user == SCE_USER_SERVICE_USER_ID_INVALID)
				continue;
			int const handle = scePadOpen(user, SCE_PAD_PORT_TYPE_STANDARD, 0, nullptr);
			if (handle >= 0)
				m_handles.push_back(handle);
			else
				ps5_log("PS5 input: scePadOpen failed (0x%08x)\n", unsigned(handle));
		}
	}

	~front_pads()
	{
		for (int const handle : m_handles)
			scePadClose(handle);
	}

	unsigned held() const
	{
		unsigned result = 0;
		for (int const handle : m_handles)
		{
			ScePadData data;
			std::memset(&data, 0, sizeof(data));
			if (scePadReadState(handle, &data) || !data.connected)
				continue;
			result |= front_keys(data);
		}
		return result;
	}

private:
	std::vector<int> m_handles;
};

#endif // MAME_OSD_PS5_PS5PADS_H
