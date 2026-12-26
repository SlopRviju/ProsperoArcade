// license:BSD-3-Clause
//============================================================
//
//  ps5catalog.h - which hardware a game runs on, in words
//
//  MAME knows a game's hardware only as the source file that
//  emulates it; this turns "capcom/cps2.cpp" into "Capcom
//  CPS-2".  Hardware without a name of its own is put
//  together by maker.  Depends on neither MAME nor the console.
//
//============================================================
#ifndef MAME_OSD_PS5_PS5CATALOG_H
#define MAME_OSD_PS5_PS5CATALOG_H

#pragma once

#include "ps5ui.h"

#include <string>
#include <string_view>


// [source] is a driver's source file, with or without what comes before
// "src/mame/"; [home] says it was declared as a console or computer
front_kind catalog_kind(std::string_view source, bool home);
std::string catalog_system(std::string_view source, bool italian);

#endif // MAME_OSD_PS5_PS5CATALOG_H
