// license:BSD-3-Clause
//
// Checks ps5raster.cpp on a PC: against MAME's own software renderer, band by
// band against the whole frame, and for speed.  Writes what the scalers make of
// a small picture as .ppm files.
//
//     M=~/ps5/mame; clang++ -std=c++20 -O2 -march=znver2 -fno-access-control -DPTR64=1 -DLSB_FIRST -DNDEBUG -I src/osd/ps5
//         -I $M/src/emu -I $M/src/osd -I $M/src/lib/util -I $M/src/lib -I $M/3rdparty
//         tools/preview/raster.cpp src/osd/ps5/ps5raster.cpp $M/src/lib/util/strformat.cpp -lpthread -o raster
//     ./raster <output folder> [<picture.ppm>]
//
// (-fno-access-control: MAME's list has no public way to be filled)

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iostream>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "emu.h"
#include "render.h"
#include "rendersw.hxx"

#include "ps5raster.h"

// the parts of render.cpp a list needs, without the rest of MAME
render_primitive_list::render_primitive_list() { }
render_primitive_list::~render_primitive_list() { }
void render_primitive::reset() { *this = render_primitive(); }
emu_fatalerror::emu_fatalerror(util::format_argument_pack<char> const &args) : m_code(0) { }

namespace {

using reference = software_renderer<u32, 0,0,0, 0,8,16>;
using frame = std::vector<u32>;

int s_failures = 0;
void check(bool ok, std::string const &what)
{
	std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
	s_failures += !ok;
}

struct scene
{
	render_primitive_list list;
	std::list<std::vector<u32> > textures;
	std::vector<rgb_t> palette;

	render_primitive &add(render_primitive::primitive_type type, float x0, float y0, float x1, float y1)
	{
		render_primitive &prim = *new render_primitive;
		prim.type = type;
		prim.bounds = { x0, y0, x1, y1 };
		prim.color = { 1, 1, 1, 1 };
		prim.texture = { };
		prim.texcoords = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 } };
		list.m_primlist.append(prim);
		return prim;
	}

	render_primitive &textured(std::mt19937 &random, int format, int blend, int width, int height, float x0, float y0, float x1, float y1)
	{
		render_primitive &prim = add(render_primitive::QUAD, x0, y0, x1, y1);
		prim.flags = PRIMFLAG_TEXFORMAT(format) | PRIMFLAG_BLENDMODE(blend);
		std::vector<u32> &data = textures.emplace_back(std::size_t(width + 3) * height);
		for (u32 &value : data)
			value = (format == TEXFORMAT_PALETTE16) ? (random() & 0x00ff00ffU) : random();
		if (palette.empty())
			for (int i = 0; i < 256; i++)
				palette.push_back(rgb_t(u8(random()), u8(random()), u8(random())));
		prim.texture.base = data.data();
		prim.texture.rowpixels = width + 3;
		prim.texture.width = width;
		prim.texture.height = height;
		if (format == TEXFORMAT_PALETTE16)
			prim.texture.palette = palette.data();
		return prim;
	}
};

frame draw_reference(scene &from, int width, int height)
{
	frame result(std::size_t(width) * height);
	reference::draw_primitives(from.list, result.data(), width, height, width);
	return result;
}

void draw_bands(ps5_raster &raster, ps5_pool &pool, scene &from, frame &out, int width, int height, int band, ps5_filter filter = ps5_filter::SHARP)
{
	raster.begin(from.list, width, height, filter);
	pool.run((height + band - 1) / band, [&] (unsigned item, unsigned worker)
			{
				int const top = int(item) * band;
				raster.draw(top, std::min(top + band, height), &out[std::size_t(top) * width], worker);
			});
}

// the biggest difference in any channel, and how many pixels differ by more than 2
std::pair<int, int> compare(frame const &a, frame const &b)
{
	int most = 0, many = 0;
	for (std::size_t i = 0; i < a.size(); i++)
	{
		int here = 0;
		for (int shift = 0; shift < 24; shift += 8)
			here = std::max(here, std::abs(int((a[i] >> shift) & 0xff) - int((b[i] >> shift) & 0xff)));
		most = std::max(most, here);
		many += here > 2;
	}
	return { most, many };
}

void save(frame const &from, int width, int height, std::string const &path)
{
	std::ofstream file(path, std::ios::binary);
	file << "P6\n" << width << " " << height << "\n255\n";
	for (u32 const pixel : from)
	{
		char const rgb[] = { char(pixel), char(pixel >> 8), char(pixel >> 16) };
		file.write(rgb, 3);
	}
}

} // anonymous namespace


int main(int argc, char *argv[])
{
	std::string const out = argc > 1 ? argv[1] : ".";
	ps5_pool pool(6);
	ps5_raster raster(pool);
	std::mt19937 random(1);

	{
		std::vector<std::atomic<int> > done(5000);
		for (int i = 0; i < 50; i++)
			pool.run(100, [&] (unsigned item, unsigned) { done[i * 100 + item]++; });
		check(std::all_of(done.begin(), done.end(), [] (auto const &count) { return count == 1; }), "the pool does everything once");
	}

	struct { char const *name; int format, blend; } const KINDS[] = {
			{ "palette", TEXFORMAT_PALETTE16, BLENDMODE_NONE }, { "palette, alpha", TEXFORMAT_PALETTE16, BLENDMODE_ALPHA },
			{ "palette, multiplied", TEXFORMAT_PALETTE16, BLENDMODE_RGB_MULTIPLY }, { "palette, added", TEXFORMAT_PALETTE16, BLENDMODE_ADD },
			{ "video", TEXFORMAT_YUY16, BLENDMODE_NONE },
			{ "rgb", TEXFORMAT_RGB32, BLENDMODE_ALPHA }, { "rgb, multiplied", TEXFORMAT_RGB32, BLENDMODE_RGB_MULTIPLY }, { "rgb, added", TEXFORMAT_RGB32, BLENDMODE_ADD },
			{ "argb, plain", TEXFORMAT_ARGB32, BLENDMODE_NONE }, { "argb, alpha", TEXFORMAT_ARGB32, BLENDMODE_ALPHA },
			{ "argb, multiplied", TEXFORMAT_ARGB32, BLENDMODE_RGB_MULTIPLY }, { "argb, added", TEXFORMAT_ARGB32, BLENDMODE_ADD } };
	constexpr int W = 640, H = 360;
	for (auto const &kind : KINDS)
	{
		int most = 0, many = 0;
		for (int round = 0; round < 24; round++)
		{
			scene test;
			test.textured(random, TEXFORMAT_RGB32, BLENDMODE_NONE, 64, 48, 0, 0, W, H);
			render_primitive &prim = test.textured(random, kind.format, kind.blend, 40, 30, 21.3f, 17.6f, 603.2f, 311.4f);
			if (round & 1)
				prim.color = { 0.75f, 0.5f, 0.9f, 1 };
			if (round & 2)
				prim.color.a = 0.6f;
			if (round & 4)              // on its side
				prim.texcoords = { { 0, 1 }, { 0, 0 }, { 1, 1 }, { 1, 0 } };
			if (round & 8)              // the other way round, and only a part
				prim.texcoords = { { 0.9f, 0.1f }, { 0.2f, 0.1f }, { 0.9f, 0.8f }, { 0.2f, 0.8f } };
			if ((round & 16) && (kind.format == TEXFORMAT_ARGB32))
			{
				prim.flags |= PRIMFLAG_TEXWRAP(1);
				prim.texcoords = { { 0.2f, 0.5f }, { 3.3f, 0.5f }, { 0.2f, 4 }, { 3.3f, 4 } }; // MAME gets negative ones wrong
			}
			frame mine(W * H);
			draw_bands(raster, pool, test, mine, W, H, 32);
			auto const [a, b] = compare(draw_reference(test, W, H), mine);
			most = std::max(most, a);
			many += b;
		}
		check(!many, std::string("as MAME draws it: ") + kind.name + " (up to " + std::to_string(most) + " levels away)");
	}
	{
		scene test;
		auto const at = [&random] (int size) { return float(int(random() % 10000)) / 10000 * (size + 40) - 20; };
		for (int i = 0; i < 400; i++)
		{
			render_primitive &prim = test.add((i % 4) ? render_primitive::LINE : render_primitive::QUAD, at(W), at(H), at(W), at(H));
			prim.color = { 0.3f, 0.6f, 0.4f, 0.4f };
			prim.width = 0.5f + (i % 5);
			prim.flags = PRIMFLAG_BLENDMODE((i % 8) ? BLENDMODE_ALPHA : BLENDMODE_NONE) | ((i % 3) ? PRIMFLAG_ANTIALIAS(1) : 0);
			if (prim.type == render_primitive::QUAD)
			{
				prim.bounds.x1 = prim.bounds.x0 + 30;
				prim.bounds.y1 = prim.bounds.y0 + 50;
			}
		}
		frame mine(W * H), whole(W * H);
		draw_bands(raster, pool, test, mine, W, H, 8);
		draw_bands(raster, pool, test, whole, W, H, H);
		check(mine == whole, "lines and boxes are the same in bands");
		auto const [most, many] = compare(draw_reference(test, W, H), mine);
		check(many < W * H / 200, "and as MAME draws them, but for " + std::to_string(many) + " pixels (up to " + std::to_string(most) + " levels)");
	}

	// the game's picture
	auto const screen =
			[&random] (scene &test, int format, int width, int height, int wide, int high) -> render_primitive &
			{
				float const across = high * 4.0f / 3;
				render_primitive &prim = test.textured(random, format, BLENDMODE_NONE, width, height, (wide - across) / 2, 0, (wide + across) / 2, high);
				prim.flags |= PRIMFLAG_SCREENTEX(1);
				return prim;
			};
	{
		scene test;
		screen(test, TEXFORMAT_RGB32, 320, 240, 3840, 2160);
		frame mine(3840 * 2160), whole(3840 * 2160);
		draw_bands(raster, pool, test, mine, 3840, 2160, 32);
		check(compare(draw_reference(test, 3840, 2160), mine).second == 0, "sharp is MAME's picture when every pixel gets nine");
		for (ps5_filter const filter : { ps5_filter::SMOOTH, ps5_filter::ROUNDED })
		{
			draw_bands(raster, pool, test, mine, 3840, 2160, 32, filter);
			draw_bands(raster, pool, test, whole, 3840, 2160, 2160, filter);
			check(mine == whole, "a scaled picture has no seams");
		}
		for (u32 &value : test.textures.front())
			value = 0xff80ff01;
		for (ps5_filter const filter : { ps5_filter::SHARP, ps5_filter::SMOOTH, ps5_filter::ROUNDED })
		{
			draw_bands(raster, pool, test, mine, 3840, 2160, 32, filter);
			bool flat = true;
			for (int y = 0; y < 2160; y++)
				for (int x = 480; x < 3360; x++)
					flat = flat && ((mine[std::size_t(y) * 3840 + x] & 0xffffff) == 0x01ff80);
			check(flat, "one colour stays that colour, up to the edges");
		}
	}
	{
		// each way a monitor can be turned: scaled must still look like not scaled
		for (int turn = 0; turn < 8; turn++)
		{
			scene test;
			render_primitive &prim = test.textured(random, TEXFORMAT_PALETTE16, BLENDMODE_NONE, 28, 36, 100, 20, 380, 340);
			prim.flags |= PRIMFLAG_SCREENTEX(1);
			render_texuv corners[2][2] = { { { 0, 0 }, { 1, 0 } }, { { 0, 1 }, { 1, 1 } } };
			for (auto &row : corners)
				for (render_texuv &corner : row)
				{
					if (turn & 1) corner.u = 1 - corner.u;
					if (turn & 2) corner.v = 1 - corner.v;
					if (turn & 4) std::swap(corner.u, corner.v);
				}
			prim.texcoords = { corners[0][0], corners[0][1], corners[1][0], corners[1][1] };
			frame mine(W * H);
			draw_bands(raster, pool, test, mine, W, H, 32);
			frame const theirs = draw_reference(test, W, H);
			auto const [most, many] = compare(theirs, mine);
			check(many < 280 * 320 / 4, "turned " + std::to_string(turn) + ": only the pixels' edges differ (" + std::to_string(many * 100 / (280 * 320)) + "%)");
		}
		scene test;                     // a big picture made smaller, and one that sticks out
		screen(test, TEXFORMAT_RGB32, 1280, 1024, 640, 360);
		render_primitive &prim = test.textured(random, TEXFORMAT_YUY16, BLENDMODE_NONE, 33, 21, -50, -40, 700, 500);
		prim.flags |= PRIMFLAG_SCREENTEX(1);
		frame mine(W * H);
		for (ps5_filter const filter : { ps5_filter::SHARP, ps5_filter::SMOOTH, ps5_filter::ROUNDED })
			draw_bands(raster, pool, test, mine, W, H, 32, filter);
		check(true, "smaller, odd and cut pictures survive");
	}

	if (argc > 2)
	{
		std::ifstream file(argv[2], std::ios::binary);
		std::string magic;
		int width = 0, height = 0, most = 0;
		file >> magic >> width >> height >> most;
		file.get();
		scene test;
		render_primitive &prim = screen(test, TEXFORMAT_RGB32, width, height, 3840, 2160);
		for (int y = 0; y < height; y++)
			for (int x = 0; x < width; x++)
			{
				unsigned char rgb[3];
				file.read(reinterpret_cast<char *>(rgb), 3);
				reinterpret_cast<u32 *>(prim.texture.base)[y * prim.texture.rowpixels + x] = 0xff000000U | (rgb[0] << 16) | (rgb[1] << 8) | rgb[2];
			}
		static char const *const NAMES[] = { "sharp", "smooth", "rounded" };
		for (int i = 0; i < 3; i++)
		{
			frame mine(3840 * 2160);
			draw_bands(raster, pool, test, mine, 3840, 2160, 32, ps5_filter(i));
			save(mine, 3840, 2160, out + "/" + NAMES[i] + ".ppm");
		}

		for (auto const &[width, height] : { std::pair(320, 240), std::pair(384, 224), std::pair(640, 480) })
			for (ps5_filter const filter : { ps5_filter::SHARP, ps5_filter::SMOOTH, ps5_filter::ROUNDED })
			{
				scene test;
				screen(test, TEXFORMAT_PALETTE16, width, height, 3840, 2160);
				std::vector<std::vector<u32> > bands(pool.workers(), std::vector<u32>(3840 * 32));
				auto const start = std::chrono::steady_clock::now();
				for (int i = 0; i < 60; i++)
				{
					raster.begin(test.list, 3840, 2160, filter);
					pool.run((2160 + 31) / 32, [&] (unsigned item, unsigned worker) { raster.draw(item * 32, std::min(item * 32 + 32, 2160U), bands[worker].data(), worker); });
				}
				std::printf("%5.2f ms  %dx%d to 3840x2160, filter %d\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 60, width, height, int(filter));
			}
	}
	std::printf("%d failed\n", s_failures);
	return s_failures != 0;
}
