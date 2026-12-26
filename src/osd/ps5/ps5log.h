// license:BSD-3-Clause
//============================================================
//
//  ps5log.h - what the console-facing sources need from their
//  program: MAME (ps5main.cpp) or the standalone frontend
//
//============================================================
#ifndef MAME_OSD_PS5_PS5LOG_H
#define MAME_OSD_PS5_PS5LOG_H

#pragma once

// writes to the kernel log and the program's log file
void ps5_log(const char *format, ...) __attribute__((format(printf, 1, 2)));

// the address of [name] in any loaded system module, or nullptr (ps5symbol.cpp)
void *ps5_find_loaded_symbol(char const *name);

#endif // MAME_OSD_PS5_PS5LOG_H
