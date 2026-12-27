// license:BSD-3-Clause
//============================================================
//
//  ps5tube.h - the shape of an arcade monitor's glass
//
//  The picture and the bezel around it must agree on where the
//  glass ends.
//
//============================================================
#ifndef MAME_OSD_PS5_PS5TUBE_H
#define MAME_OSD_PS5_PS5TUBE_H

#pragma once

#include "ps5settings.h"

#include <algorithm>
#include <cmath>


struct ps5_tube_shape
{
	float bend_x = 0, bend_y = 0;       // how much further the picture's edges are at the corners
	float radius = 0;                   // of the corners, in parts of the shorter side
	float shade = 0;                    // light lost at the corners

	// near what MAME's own monitors (HLSL) have when nothing is changed
	static ps5_tube_shape of(ps5_tube tube)
	{
		switch (tube)
		{
		case ps5_tube::FLAT:   return { 0, 0, 0.035f, 0.06f };
		case ps5_tube::CURVED: return { 0.036f, 0.050f, 0.055f, 0.14f };
		default:               return { };
		}
	}

	// how far outside the glass a point is, in pixels; [x] and [y] are from the
	// middle of a picture that is [w] by [h]
	float distance(float x, float y, float w, float h) const
	{
		float const half_w = w / 2, half_h = h / 2, nx = x / half_w, ny = y / half_h;
		float const r = radius * std::min(w, h);
		float const dx = std::fabs(x * (1 + bend_x * ny * ny)) - half_w + r, dy = std::fabs(y * (1 + bend_y * nx * nx)) - half_h + r;
		return (((dx > 0) && (dy > 0)) ? std::sqrt(dx * dx + dy * dy) : std::max(dx, dy)) - r;
	}
};

#endif // MAME_OSD_PS5_PS5TUBE_H
