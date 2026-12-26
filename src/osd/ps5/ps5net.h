// license:BSD-3-Clause
//============================================================
//
//  ps5net.h - what the frontends ask of the network
//
//============================================================
#ifndef MAME_OSD_PS5_PS5NET_H
#define MAME_OSD_PS5_PS5NET_H

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>


// fetches an https:// address (ps5net.cpp).  Returns false when no answer
// came back, with the reason in [error]; [stop] gives up early.
bool ps5_https_get(
		std::string const &url,
		std::size_t limit,
		std::atomic<bool> const &stop,
		int &status,
		std::string &data,
		std::string &error);

// sends [data] to a program on this console and, when [answer] is given, waits
// for all it has to say.  False when nobody listens on [port].
bool ps5_local_request(std::uint16_t port, std::string const &data, std::string *answer, std::string &error);

#endif // MAME_OSD_PS5_PS5NET_H
