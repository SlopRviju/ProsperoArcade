// license:BSD-3-Clause
//
// Checks ps5raster.cpp on a PC: against MAME's own software renderer, band by
// band against the whole frame, and for speed.  Writes what the scalers make of
// a small picture as .ppm files.
//
//     M=~/ps5/mame; clang++ -std=c++20 -O2 -march=znver2 -fno-access-control -DPTR64=1 -DLSB_FIRST -DNDEBUG -I src/osd/ps5
//         -I $M/src/emu -I $M/src/osd -I $M/src/lib/util -I $M/src/lib -I $M/3rdparty
//         -I <where make_font.py wrote> tools/preview/raster.cpp src/osd/ps5/{ps5raster,ps5bezel,ps5pause,ps5draw,ps5ui,ps5settings,ps5catalog}.cpp $M/src/lib/util/strformat.cpp -lpthread -o raster
//     ./raster <output folder> [<picture.ppm> [upright [<title> <maker> <year>]]]
//
// (-fno-access-control: MAME's list has no public way to be filled)

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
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

#include "ps5art.h"
#include "ps5bezel.h"
#include "ps5pause.h"
#include "ps5raster.h"

// the parts of render.cpp a list needs, without the rest of MAME
render_primitive_list::render_primitive_list() { }
render_primitive_list::~render_primitive_list() { }
void render_primitive::reset() { *this = render_primitive(); }
emu_fatalerror::emu_fatalerror(util::format_argument_pack<char> const &args) : m_code(0) { }

// pictures come from files here, not from the console or the network
ps5_artwork::ps5_artwork(std::string const &home, bool italian, bool download) : m_home(home), m_cache(home), m_italian(italian), m_download(download) { }
ps5_artwork::~ps5_artwork() { }
front_card ps5_artwork::get(front_game const &game, front_shot shot, int max_width, int max_height)
{
	front_card card;
	card.image = ps5_read_picture(m_home + "/" + game.rom + ((shot == front_shot::FLYER) ? "_flyer" : (shot == front_shot::CABINET) ? "_cabinet" : "_other") + ".rgba");
	card.state = card.image ? front_card::picture::READY : front_card::picture::MISSING;
	return card;
}
std::shared_ptr<front_image const> ps5_read_picture(std::string const &path)
{
	std::ifstream file(path, std::ios::binary);
	std::int32_t size[2];
	if (!file.read(reinterpret_cast<char *>(size), sizeof(size)))
		return nullptr;
	auto image = std::make_shared<front_image>();
	image->width = size[0];
	image->height = size[1];
	image->pixels.resize(std::size_t(size[0]) * size[1]);
	file.read(reinterpret_cast<char *>(image->pixels.data()), std::streamsize(image->pixels.size() * 4));
	return image;
}
void ps5_log(char const *format, ...) { va_list args; va_start(args, format); std::vprintf(format, args); va_end(args); }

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

void draw_bands(ps5_raster &raster, ps5_pool &pool, scene &from, frame &out, int width, int height, int band, ps5_filter filter = ps5_filter::SHARP,
		ps5_tube tube = ps5_tube::OFF, ps5_overlay const *bezel = nullptr, render_container const *menus = nullptr, ps5_overlay const *top = nullptr)
{
	raster.begin(from.list, width, height, filter, tube, bezel, menus, top);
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

	// on an arcade monitor
	for (ps5_tube const tube : { ps5_tube::FLAT, ps5_tube::CURVED })
		for (int turn = 0; turn < 8; turn++)
		{
			scene test;
			render_primitive &prim = test.textured(random, TEXFORMAT_PALETTE16, BLENDMODE_NONE, 120, 90, 90, 21, 551, 341);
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
			// four fields of one colour each: they must be where MAME has them
			for (int y = 0; y < 90; y++)
				for (int x = 0; x < 120; x++)
					reinterpret_cast<u16 *>(prim.texture.base)[y * prim.texture.rowpixels + x] = u16((x >= 60) + 2 * (y >= 45));
			for (int i = 0; i < 4; i++)
				test.palette[i] = rgb_t(u8((i == 0 || i == 3) ? 200 : 0), u8((i == 1 || i == 3) ? 200 : 0), u8((i == 2) ? 200 : 0));
			frame mine(W * H), whole(W * H);
			ps5_filter const filter = ps5_filter(turn % 3);
			draw_bands(raster, pool, test, mine, W, H, 32, filter, tube);
			draw_bands(raster, pool, test, whole, W, H, H, filter, tube);
			frame const theirs = draw_reference(test, W, H);
			bool same = mine == whole, right = true, round = true;
			for (int y = 21; y < 341; y++)
				for (int x = 90; x < 551; x++)
				{
					u32 const a = theirs[y * W + x], b = mine[y * W + x];
					bool const middle = (std::abs(x - 320) < 8) || (std::abs(y - 181) < 8) || (x < 130) || (x > 510) || (y < 50) || (y > 310);
					for (int shift = 0; (shift < 24) && !middle; shift += 8)
						right = right && ((((a >> shift) & 255) > 100) == (((b >> shift) & 255) > 20));
				}
			for (int const y : { 21, 340 })
				for (int const x : { 90, 550 })
					round = round && !(mine[y * W + x] & 0xffffff);
			check(same && right && round, "monitor " + std::to_string(int(tube)) + ", turned " + std::to_string(turn) + ": no seams, the right way up, round corners");
		}
	{
		// MAME uses its primitives again, and those that are not from a container
		// keep that of the last time: here the black beside the picture
		scene test;
		int places[3] = { };
		auto const container = [&places] (int i) { return reinterpret_cast<render_container *>(&places[i]); };
		render_primitive &left = test.add(render_primitive::QUAD, 0, 0, 80, H), &right = test.add(render_primitive::QUAD, 560, 0, W, H);
		left.flags = right.flags = PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA);
		left.container = container(0);
		right.container = container(2);
		render_primitive &game = test.textured(random, TEXFORMAT_RGB32, BLENDMODE_NONE, 64, 48, 80, 0, 560, H);
		game.flags |= PRIMFLAG_SCREENTEX(1) | PRIMFLAG_TYPE_QUAD;
		game.container = container(0);
		render_primitive &sight = test.add(render_primitive::QUAD, 100, 100, 110, 110);
		sight.flags |= PRIMFLAG_TYPE_QUAD;
		sight.container = container(0);
		std::vector<ps5_box> screens;
		check(ps5_raster::find_screens(test.list, container(2), screens) && (screens == std::vector<ps5_box>{ { 80, 0, 560, float(H) } }) && !left.container && !right.container && (game.container == container(0)),
				"the black beside the picture is no monitor");
		render_primitive &second = test.textured(random, TEXFORMAT_RGB32, BLENDMODE_NONE, 64, 48, 0, 0, 320, 240);
		second.flags |= PRIMFLAG_SCREENTEX(1) | PRIMFLAG_TYPE_QUAD;
		second.container = container(1);
		check(ps5_raster::find_screens(test.list, container(2), screens) && (screens.size() == 2), "two monitors are two");
		render_primitive &art = test.textured(random, TEXFORMAT_ARGB32, BLENDMODE_ALPHA, 64, 48, 0, 0, W, H);
		art.flags &= ~PRIMFLAG_TYPE_MASK;
		art.container = container(0);
		check(!ps5_raster::find_screens(test.list, container(2), screens), "MAME's own artwork is left alone");
	}
	{
		// the bezel is over the game and under the menus
		scene test;
		int game_place = 0, menu_place = 0;
		auto *const game = reinterpret_cast<render_container *>(&game_place), *const menus = reinterpret_cast<render_container *>(&menu_place);
		render_primitive &prim = test.textured(random, TEXFORMAT_RGB32, BLENDMODE_NONE, 64, 48, 0, 0, W, H);
		prim.flags |= PRIMFLAG_SCREENTEX(1);
		prim.container = game;
		render_primitive &sight = test.add(render_primitive::QUAD, 60, 40, 70, 50);
		sight.container = game;
		render_primitive &menu = test.add(render_primitive::QUAD, 10, 10, 20, 20);
		menu.container = menus;
		ps5_overlay bezel;
		bezel.width = W;
		bezel.height = H;
		bezel.pixels.assign(W * H, 0);
		for (int y = 0; y < H; y++)
			for (int x = 0; x < W; x++)
				if ((x < 40) || (x >= W - 40))
					bezel.pixels[y * W + x] = 0xff102030U;
				else if (x < 80)
					bezel.pixels[y * W + x] = 0x80000000U;
		bezel.find_runs();
		frame mine(W * H), without(W * H);
		draw_bands(raster, pool, test, without, W, H, 32);
		draw_bands(raster, pool, test, mine, W, H, 32, ps5_filter::SHARP, ps5_tube::OFF, &bezel, menus);
		check(((mine[15 * W + 15] & 0xffffff) == 0xffffff) && (mine[100 * W + 5] == 0xff102030U) && (mine[100 * W + 300] == without[100 * W + 300])
				&& (std::abs(int(mine[45 * W + 65] & 255) - 127) < 3), "a bezel goes over the game and under the menus");
		sight.bounds = { 60, 40, 70, 50 };
		draw_bands(raster, pool, test, mine, W, H, 32, ps5_filter::SHARP, ps5_tube::CURVED);
		check((sight.bounds.x0 > 61) && (sight.bounds.y0 > 41) && (sight.bounds.x0 < 72), "a crosshair follows the glass");
	}

	{
		// the menu of a paused game
		ps5_pause_menu menu;
		using act = ps5_pause_menu::action;
		std::uint64_t now = 1000;
		auto const press = [&menu, &now] (unsigned key) { act const result = menu.update(key, now += 20); menu.update(0, now += 20); return result; };
		check((menu.update(front_ui::CROSS, now) == act::NONE) && !menu.is_open(), "a closed menu does nothing");
		menu.open(true, "Killer Instinct (v1.5d)", ps5_pause_menu::exit::PROSPEROFRONT, ps5_video_settings().panel(true));
		check((menu.update(front_ui::OPTIONS | front_ui::CROSS, now += 20) == act::NONE) && (menu.update(front_ui::CROSS, now += 20) == act::NONE), "what opened it must be released first");
		menu.update(0, now += 20);
		check(press(front_ui::CROSS) == act::RESUME, "it starts from going on");
		check(press(front_ui::CIRCLE) == act::RESUME, "circle goes on");
		press(front_ui::DOWN);
		check(press(front_ui::CROSS) == act::CHANGE_GAME, "then another game");
		press(front_ui::DOWN);
		check((press(front_ui::LEFT) == act::NONE) && !ps5_video_settings::from_panel(menu.settings()).uhd, "the picture's settings change");
		press(front_ui::DOWN);
		press(front_ui::DOWN);
		press(front_ui::RIGHT);
		press(front_ui::RIGHT);
		press(front_ui::DOWN);
		press(front_ui::CROSS);
		ps5_video_settings const chosen = ps5_video_settings::from_panel(menu.settings());
		check((chosen.tube == ps5_tube::CURVED) && chosen.bezel && (chosen.filter == ps5_filter::SHARP), "each its own");
		press(front_ui::UP);
		for (int const size : { 1080, 2160 })
		{
			ps5_overlay const &panel = menu.draw(size * 16 / 9, size);
			frame seen(panel.pixels.begin(), panel.pixels.end());
			save(seen, panel.width, panel.height, out + "/pause_" + std::to_string(size) + ".ppm");
			bool solid = true, clear = true;
			for (int y = 0; y < size; y++)
			{
				solid = solid && ((panel.pixels[std::size_t(y) * panel.width + size / 3] >> 24) == 255);
				clear = clear && !(panel.pixels[std::size_t(y) * panel.width + size] >> 24);
			}
			check(solid && clear, "it is on the left alone, at " + std::to_string(size));
		}
		press(front_ui::DOWN);
		press(front_ui::DOWN);
		check(press(front_ui::CROSS) == act::LEAVE, "last, the way out");
		press(front_ui::DOWN);
		check(press(front_ui::CROSS) == act::RESUME, "after the last comes the first");
		menu.open(false, "Game", ps5_pause_menu::exit::NONE, ps5_video_settings().panel(false));
		menu.update(0, now += 20);
		press(front_ui::UP);
		check((press(front_ui::CROSS) == act::NONE) && ps5_video_settings::from_panel(menu.settings()).bezel, "without a way out the settings are last");
	}
	{
		// a bezel of the user's own: where its window is, and what cannot be one
		front_image own;
		own.width = 192;
		own.height = 108;
		own.pixels.assign(192 * 108, 0xff0000ffU);
		std::vector<ps5_box> const whole{ { 240, 0, 1680, 1080 } };
		check(!ps5_bezel::fit(own, whole, 1920, 1080), "a bezel without a window is refused");
		for (int y = 10; y < 98; y++)
			for (int x = 40; x < 152; x++)
				own.pixels[y * 192 + x] = 0x00ffffffU;
		auto const made = ps5_bezel::fit(own, whole, 1920, 1080);
		check(made && (made->to == ps5_box{ 400, 100, 1520, 980 }) && (made->picture.pixels[540 * 1920 + 960] == 0) && (made->picture.pixels[5] == 0xff0000ffU), "the game goes in the bezel's window");
		auto const upright = ps5_bezel::fit(own, { { 555, 0, 1365, 1080 } }, 1920, 1080);
		check(upright && (upright->to == ps5_box{ 630, 100, 1290, 980 }), "and keeps its proportions in one of another shape");

		// made here: whole around the game, nothing over it
		for (int const size : { 1080, 2160 })
			for (std::vector<ps5_box> const &screens : { std::vector<ps5_box>{ { size / 4.5f, 0, size * 1.555f, float(size) } }, { { size * 0.514f, 0, size * 1.264f, float(size) } },
					{ { 0, size / 6.0f, size * 0.888f, size * 0.833f }, { size * 0.89f, size / 6.0f, size * 1.777f, size * 0.833f } } })
			{
				auto const one = ps5_bezel::compose({ "test", "", "A game with quite a long name", "Somebody", "1990", false }, { }, screens, size * 16 / 9, size, ps5_tube::CURVED);
				bool solid = true, open = true;
				float const across = one->to.width() / one->from.width();
				for (int x = 0; x < one->picture.width; x++)
					solid = solid && ((one->picture.pixels[x] >> 24) == 255);
				for (ps5_box const &screen : screens)
				{
					int const x = int(one->to.x0 + ((screen.x0 + screen.x1) / 2 - one->from.x0) * across), y = int((one->to.y0 + one->to.y1) / 2);
					open = open && !(one->picture.pixels[std::size_t(y) * one->picture.width + x] >> 24);
				}
				check(solid && open, "a bezel for " + std::to_string(screens.size()) + " at " + std::to_string(size));
			}

		// on its thread, and thrown away half way
		ps5_bezel source(out, true, true, { "none", "", "None", "", "", false });
		std::shared_ptr<ps5_bezel::made const> got;
		for (int i = 0; i < 20; i++)
			source.get({ { 240.0f + i, 0, 1680, 1080 } }, 1920, 1080, ps5_tube::FLAT);
		for (int i = 0; (i < 1000) && !got; i++, std::this_thread::sleep_for(std::chrono::milliseconds(5)))
			got = source.get({ { 240, 0, 1680, 1080 } }, 1920, 1080, ps5_tube::FLAT);
		check(got && (got->from.x0 == 240), "a bezel is made on its thread");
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

		// [3] turns the monitor on its side
		bool const upright = (argc > 3) && (std::string(argv[3]) == "upright");
		for (int const size : { 1080, 2160 })
			for (int i = 1; i < 3; i++)
			{
				int const wide = size * 16 / 9;
				float const across = upright ? (size * 3.0f / 4) : (size * 4.0f / 3);
				prim.bounds = { (wide - across) / 2, 0, (wide + across) / 2, float(size) };
				if (upright)
					prim.texcoords = { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 1 } };
				frame mine(std::size_t(wide) * size);
				draw_bands(raster, pool, test, mine, wide, size, 32, ps5_filter::SMOOTH, ps5_tube(i));
				save(mine, wide, size, out + "/tube" + std::to_string(i) + "_" + std::to_string(size) + ".ppm");

				// with a bezel: <game>_flyer.rgba and <game>_cabinet.rgba, if they are there
				std::string const path = argv[2], game = path.substr(path.find_last_of('/') + 1, path.find_last_of('.') - path.find_last_of('/') - 1);
				ps5_bezel::pieces parts{ ps5_read_picture(out + "/" + game + "_flyer.rgba"), ps5_read_picture(out + "/" + game + "_cabinet.rgba"), nullptr };
				parts.scene = parts.left ? parts.left : parts.right;
				auto const start = std::chrono::steady_clock::now();
				auto const made = ps5_bezel::compose({ game, "", argc > 4 ? argv[4] : game.c_str(), argc > 5 ? argv[5] : "", argc > 6 ? argv[6] : "", upright }, parts, { { prim.bounds.x0, prim.bounds.y0, prim.bounds.x1, prim.bounds.y1 } }, wide, size, ps5_tube(i));
				std::printf("%5.0f ms to make a bezel at %d\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(), size);
				prim.bounds = { made->to.x0, made->to.y0, made->to.x1, made->to.y1 };
				draw_bands(raster, pool, test, mine, wide, size, 32, ps5_filter::SMOOTH, ps5_tube(i), &made->picture);
				save(mine, wide, size, out + "/bezel" + std::to_string(i) + "_" + std::to_string(size) + ".ppm");

				ps5_pause_menu menu;
				menu.open(true, argc > 4 ? argv[4] : game, ps5_pause_menu::exit::PROSPEROFRONT, ps5_video_settings{ size > 1080, ps5_filter::SMOOTH, ps5_tube(i), true }.panel(true));
				menu.update(0, 1);
				menu.update(front_ui::DOWN, 2);
				draw_bands(raster, pool, test, mine, wide, size, 32, ps5_filter::SMOOTH, ps5_tube(i), &made->picture, nullptr, &menu.draw(wide, size));
				save(mine, wide, size, out + "/menu" + std::to_string(i) + "_" + std::to_string(size) + ".ppm");
			}
		for (auto const &[width, height] : { std::pair(320, 240), std::pair(640, 480) })
			for (int const size : { 1080, 2160 })
			{
				int const wide = size * 16 / 9;
				scene test;
				screen(test, TEXFORMAT_PALETTE16, width, height, wide, size);
				std::vector<std::vector<u32> > bands(pool.workers(), std::vector<u32>(wide * 32));
				auto const start = std::chrono::steady_clock::now();
				for (int i = 0; i < 60; i++)
				{
					raster.begin(test.list, wide, size, ps5_filter::SMOOTH, ps5_tube::CURVED);
					pool.run((size + 31) / 32, [&] (unsigned item, unsigned worker) { raster.draw(item * 32, std::min(item * 32 + 32, unsigned(size)), bands[worker].data(), worker); });
				}
				std::printf("%5.2f ms  %dx%d to %dx%d on a curved monitor\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 60, width, height, wide, size);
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
