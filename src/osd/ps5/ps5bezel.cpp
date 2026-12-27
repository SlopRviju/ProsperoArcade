// license:BSD-3-Clause
//============================================================
//
//  ps5bezel.cpp - what is around the game's picture
//
//  A picture of the user's own with a see-through window, if
//  there is one for the game; or one made here: a monitor's
//  frame, with what the game list knows of the game (its flyer,
//  its cabinet) beside it.
//
//============================================================

#include "ps5bezel.h"
#include "ps5art.h"
#include "ps5draw.h"
#include "ps5log.h"
#include "ps5tube.h"

#include <algorithm>
#include <chrono>
#include <cmath>


namespace {

constexpr float SMALLER = 0.90f;        // the picture, with a frame around it
constexpr float FRAME = 44;             // in 1/1080ths of the height
constexpr float LIP = 9;                // the part of it that slopes to the glass

struct colors { float r = 0, g = 0, b = 0; };

colors light(std::uint32_t pixel)
{
	return { float(pixel & 0xff), float((pixel >> 8) & 0xff), float((pixel >> 16) & 0xff) };
}

colors blend(colors const &a, colors const &b, float amount)
{
	return { a.r + (b.r - a.r) * amount, a.g + (b.g - a.g) * amount, a.b + (b.b - a.b) * amount };
}

// [noise] hides the steps of slow gradients
std::uint32_t pack(colors const &color, float noise = 0)
{
	auto const channel = [noise] (float value) { return std::uint32_t(std::clamp(value + 0.5f + noise, 0.0f, 255.0f)); };
	return 0xff000000U | (channel(color.b) << 16) | (channel(color.g) << 8) | channel(color.r);
}

float dither(int x, int y)
{
	std::uint32_t n = std::uint32_t(x) * 374761393U + std::uint32_t(y) * 668265263U;
	n = (n ^ (n >> 13)) * 1274126177U;
	return float((n ^ (n >> 16)) & 0xffff) / 65536.0f - 0.5f;
}


// a picture too out of focus to tell what it is, only its colours
class blurred
{
public:
	static constexpr int W = 48, H = 27;

	explicit blurred(front_image const &from)
	{
		// the middle of it, as wide as the frame
		float const scale = std::min(float(from.width) / W, float(from.height) / H);
		float const left = (from.width - W * scale) / 2, top = (from.height - H * scale) / 2;
		for (int y = 0; y < H; y++)
			for (int x = 0; x < W; x++)
			{
				colors sum;
				int count = 0;
				for (int v = int(top + y * scale); v < std::max(int(top + (y + 1) * scale), int(top + y * scale) + 1); v++)
					for (int u = int(left + x * scale); u < std::max(int(left + (x + 1) * scale), int(left + x * scale) + 1); u++, count++)
					{
						colors const one = light(from.pixels[std::size_t(std::clamp(v, 0, from.height - 1)) * from.width + std::clamp(u, 0, from.width - 1)]);
						sum = { sum.r + one.r, sum.g + one.g, sum.b + one.b };
					}
				m_cells[y][x] = { sum.r / count, sum.g / count, sum.b / count };
			}
		for (int pass = 0; pass < 3; pass++)
		{
			colors next[H][W];
			for (int y = 0; y < H; y++)
				for (int x = 0; x < W; x++)
				{
					colors sum;
					for (int v = -2; v <= 2; v++)
						for (int u = -2; u <= 2; u++)
						{
							colors const &one = m_cells[std::clamp(y + v, 0, H - 1)][std::clamp(x + u, 0, W - 1)];
							sum = { sum.r + one.r, sum.g + one.g, sum.b + one.b };
						}
					next[y][x] = { sum.r / 25, sum.g / 25, sum.b / 25 };
				}
			std::copy(&next[0][0], &next[0][0] + W * H, &m_cells[0][0]);
		}
	}

	// [x] and [y] are 0 to 1
	colors at(float x, float y) const
	{
		float const u = std::clamp(x * W - 0.5f, 0.0f, W - 1.001f), v = std::clamp(y * H - 0.5f, 0.0f, H - 1.001f);
		int const i = int(u), j = int(v);
		auto const ease = [] (float t) { return t * t * (3 - 2 * t); };
		float const s = ease(u - i), t = ease(v - j);
		return blend(blend(m_cells[j][i], m_cells[j][i + 1], s), blend(m_cells[j + 1][i], m_cells[j + 1][i + 1], s), t);
	}

private:
	colors m_cells[H][W];
};


ps5_box around(std::vector<ps5_box> const &boxes)
{
	ps5_box all = boxes.front();
	for (ps5_box const &box : boxes)
		all = { std::min(all.x0, box.x0), std::min(all.y0, box.y0), std::max(all.x1, box.x1), std::max(all.y1, box.y1) };
	return all;
}

ps5_box moved(ps5_box const &what, ps5_box const &from, ps5_box const &to)
{
	float const across = to.width() / from.width(), down = to.height() / from.height();
	return { to.x0 + (what.x0 - from.x0) * across, to.y0 + (what.y0 - from.y0) * down, to.x0 + (what.x1 - from.x0) * across, to.y0 + (what.y1 - from.y0) * down };
}

} // anonymous namespace


//============================================================
//  compose - one made here
//============================================================

std::shared_ptr<ps5_bezel::made const> ps5_bezel::compose(game const &about, pieces const &from, std::vector<ps5_box> const &screens, int width, int height, ps5_tube tube)
{
	using namespace front_draw;
	auto const result = std::make_shared<made>();
	ps5_overlay &out = result->picture;
	out.width = width;
	out.height = height;
	out.pixels.resize(std::size_t(width) * height);
	float const unit = height / 1080.0f;

	// the monitors, a little smaller around the middle of the frame
	result->from = around(screens);
	{
		float const x = (result->from.x0 + result->from.x1) / 2, y = (result->from.y0 + result->from.y1) / 2;
		float const w = std::round(result->from.width() * SMALLER), h = std::round(result->from.height() * SMALLER);
		result->to.x0 = std::round(x - w / 2);
		result->to.y0 = std::round(y - h / 2);
		result->to.x1 = result->to.x0 + w;
		result->to.y1 = result->to.y0 + h;
	}
	std::vector<ps5_box> places;
	for (ps5_box const &screen : screens)
		places.push_back(moved(screen, result->from, result->to));

	// behind everything, the game's colours out of focus; without a picture,
	// a colour that is always the same for the same game
	unsigned hash = 2166136261U;
	for (char const ch : about.parent.empty() ? about.rom : about.parent)
		hash = (hash ^ static_cast<unsigned char>(ch)) * 16777619U;
	std::uint32_t const own_color = from_hue(float(hash % 360) / 360.0f, 0.62f, 0.62f);
	std::unique_ptr<blurred> const scene(from.scene ? new blurred(*from.scene) : nullptr);
	for (int y = 0; y < height; y++)
		for (int x = 0; x < width; x++)
		{
			float const u = (x + 0.5f) / width, v = (y + 0.5f) / height;
			float const far = std::fabs(u * 2 - 1), dim = (0.30f + 0.18f * (1 - v)) * (1 - 0.35f * far * far);
			colors const color = blend({ 7, 8, 12 }, scene ? scene->at(u, v) : light(own_color), dim);
			out.pixels[std::size_t(y) * width + x] = pack(color, dither(x, y));
		}

	// what there is of the game, at the sides
	canvas page(out.pixels.data(), width, height);
	float const wide = width / unit, side = result->to.x0 / unit - FRAME;
	if (side >= 170)
	{
		float const margin = std::min(side * 0.09f, 36.0f), room = side - 2 * margin;
		auto const hang =
				[&] (front_image const &image, float middle_x, float middle_y)
				{
					float const w = image.width / unit, h = image.height / unit, x = middle_x - w / 2, y = middle_y - h / 2;
					page.glow(x, y + 6, w, h, 10, 26, 0xff000000U, 190);
					page.screen(image, page.px(x), page.px(y), 10);
					page.outline(x, y, w, h, 10, 2, 0xffffffffU, 46);
				};
		if (from.left)
			hang(*from.left, side / 2, 540);
		else
		{
			// its name, down the side
			std::vector<std::string> const words = page.wrap(face::BOLD, 40, about.title, int(room), 6);
			for (std::size_t i = 0; i < words.size(); i++)
				page.centered(face::BOLD, 40, side / 2, 540 + (float(i) - (words.size() - 1) / 2.0f) * 52, words[i], 0xffffffffU, 210);
		}

		// under it its name, if that is not on the other side already
		std::vector<std::string> const words = from.left ? page.wrap(face::BOLD, 28, about.title, int(room), 4) : std::vector<std::string>();
		std::string const who = about.maker.empty() ? about.year : (about.year.empty() ? about.maker : (about.year + "  " + about.maker));
		std::vector<std::string> const makers = page.wrap(face::REGULAR, 22, who, int(room), 2);
		float const text_h = words.size() * 36.0f + 10 + makers.size() * 30.0f, picture_h = from.right ? (from.right->height / unit + 34) : 0.0f;
		float const middle = wide - side / 2;
		float y = 540 - (picture_h + text_h) / 2;
		if (from.right)
			hang(*from.right, middle, y + (picture_h - 34) / 2);
		y += picture_h + 18;
		for (std::string const &line : words)
		{
			page.centered(face::BOLD, 28, middle + 1, y + 2, line, 0xff000000U, 180);
			page.centered(face::BOLD, 28, middle, y, line, 0xffffffffU, 235);
			y += 36;
		}
		y += 10;
		for (std::string const &line : makers)
		{
			page.centered(face::REGULAR, 22, middle, y, line, 0xffd8d8d8U, 200);
			y += 30;
		}
	}

	// the frame: dark plastic, lit from above, sloping down to the glass
	ps5_tube_shape const shape = ps5_tube_shape::of(tube);
	float const frame = FRAME * unit, lip = LIP * unit, shadow = 34 * unit, corner = 26 * unit, edge = 1.4f * unit;
	for (int y = 0; y < height; y++)
		for (int x = 0; x < width; x++)
		{
			// the glass, and the frame around it
			float to_glass = 1e6f, to_frame = 1e6f, slope = 0;
			for (ps5_box const &box : places)
			{
				float const px = x + 0.5f - (box.x0 + box.x1) / 2, py = y + 0.5f - (box.y0 + box.y1) / 2;
				float const d = shape.distance(px, py, box.width(), box.height());
				float const ox = std::fabs(px) - box.width() / 2 - frame + corner, oy = std::fabs(py) - box.height() / 2 - frame + corner;
				to_frame = std::min(to_frame, (((ox > 0) && (oy > 0)) ? std::sqrt(ox * ox + oy * oy) : std::max(ox, oy)) - corner);
				if (d < to_glass)
				{
					// which way the lip faces: 1 is up, which the bottom one does
					float const nx = std::fabs(px) / box.width(), ny = std::fabs(py) / box.height();
					to_glass = d;
					slope = (ny * box.height() - nx * box.width() > (box.height() - box.width()) / 2) ? ((py > 0) ? 1.0f : -1.0f) : 0.0f;
				}
			}
			std::uint32_t &pixel = out.pixels[std::size_t(y) * width + x];
			float const inside = std::clamp(0.5f - to_frame, 0.0f, 1.0f);
			if (inside <= 0)
			{
				if (to_frame < shadow)
				{
					float const fade = 1 - to_frame / shadow;
					pixel = pack(blend(light(pixel), colors{ }, 0.75f * fade * fade), dither(x, y));
				}
				continue;
			}

			float const v = float(y) / height, grain = dither(x + 7919, y);
			colors plastic = { 31 - 11 * v + grain * 2.5f, 32 - 11 * v + grain * 2.5f, 36 - 12 * v + grain * 2.5f };
			if (to_frame > -2 * edge)
				plastic = blend(plastic, { 120, 122, 130 }, 0.42f * (1 - v) * std::clamp(1 + to_frame / (2 * edge), 0.0f, 1.0f));
			if (to_glass < lip)
			{
				float const deep = std::clamp(1 - to_glass / lip, 0.0f, 1.0f), lit = 13 + 9 * slope;
				plastic = blend({ lit + 6, lit + 6, lit + 8 }, { 3, 3, 4 }, deep);
			}
			else if (to_glass < lip + 1.6f * edge)
				plastic = blend(plastic, { 88, 90, 98 }, 0.35f + 0.25f * slope);
			colors const color = blend(light(pixel), plastic, inside);

			// the glass is a hole; its edge hides that of the picture
			float const cover = std::clamp(to_glass + 1.5f + 0.5f, 0.0f, 1.0f);
			unsigned const alpha = unsigned(std::lround(cover * 255));
			std::uint32_t const solid = pack(color, (cover >= 1) ? dither(x, y) : 0);
			auto const part = [cover] (std::uint32_t value) { return std::uint32_t(value * cover); };
			pixel = (alpha == 255) ? solid : ((alpha << 24) | (part((solid >> 16) & 0xff) << 16) | (part((solid >> 8) & 0xff) << 8) | part(solid & 0xff));
		}
	out.find_runs();
	return result;
}


//============================================================
//  fit - the user's own
//============================================================

std::shared_ptr<ps5_bezel::made const> ps5_bezel::fit(front_image const &own, std::vector<ps5_box> const &screens, int width, int height)
{
	if ((own.width < 64) || (own.height < 64))
		return nullptr;
	auto const clear = [&own] (int x, int y) { return (own.pixels[std::size_t(y) * own.width + x] >> 24) < 128; };

	// the window is around the middle; its sides may bend, so they are where
	// the middle lines meet them
	int const middle_x = own.width / 2, middle_y = own.height / 2;
	if (!clear(middle_x, middle_y))
		return nullptr;
	int left = middle_x, right = middle_x, top = middle_y, bottom = middle_y;
	while ((left > 0) && clear(left - 1, middle_y))
		left--;
	while ((right < own.width - 1) && clear(right + 1, middle_y))
		right++;
	while ((top > 0) && clear(middle_x, top - 1))
		top--;
	while ((bottom < own.height - 1) && clear(middle_x, bottom + 1))
		bottom++;

	auto const result = std::make_shared<made>();
	ps5_overlay &out = result->picture;
	out.width = width;
	out.height = height;
	out.pixels.resize(std::size_t(width) * height);
	float const across = float(own.width) / width, down = float(own.height) / height;
	ps5_box const window{ left / across, top / down, (right + 1) / across, (bottom + 1) / down };
	if ((window.width() < 160) || (window.height() < 120))
		return nullptr;

	// all of the window when it has nearly the game's proportions, else what
	// fits in it
	result->from = around(screens);
	float const wanted = result->from.width() / result->from.height(), have = window.width() / window.height();
	result->to = window;
	if (std::fabs(wanted / have - 1) > 0.10f)
	{
		float const w = std::min(window.width(), window.height() * wanted), h = w / wanted;
		result->to.x0 = (window.x0 + window.x1 - w) / 2;
		result->to.y0 = (window.y0 + window.y1 - h) / 2;
		result->to.x1 = result->to.x0 + w;
		result->to.y1 = result->to.y0 + h;
	}
	result->to = { std::round(result->to.x0), std::round(result->to.y0), std::round(result->to.x1), std::round(result->to.y1) };

	// see-through pixels have a colour too, that must not show
	for (int y = 0; y < height; y++)
		for (int x = 0; x < width; x++)
		{
			float const u = std::clamp((x + 0.5f) * across - 0.5f, 0.0f, own.width - 1.0f), v = std::clamp((y + 0.5f) * down - 0.5f, 0.0f, own.height - 1.0f);
			int const i = int(u), j = int(v);
			float sum[4] = { };
			for (int k = 0; k < 4; k++)
			{
				float const share = ((k & 1) ? (u - i) : (1 - u + i)) * ((k & 2) ? (v - j) : (1 - v + j));
				std::uint32_t const pixel = own.pixels[std::size_t(std::min(j + (k >> 1), own.height - 1)) * own.width + std::min(i + (k & 1), own.width - 1)];
				float const alpha = share * float(pixel >> 24);
				colors const color = light(pixel);
				sum[0] += alpha * color.r / 255;
				sum[1] += alpha * color.g / 255;
				sum[2] += alpha * color.b / 255;
				sum[3] += alpha;
			}
			std::uint32_t const alpha = std::uint32_t(sum[3] + 0.5f);
			auto const channel = [alpha] (float value) { return std::min(std::uint32_t(value + 0.5f), alpha); };
			out.pixels[std::size_t(y) * width + x] = (alpha << 24) | (channel(sum[2]) << 16) | (channel(sum[1]) << 8) | channel(sum[0]);
		}
	out.find_runs();
	return result;
}


//============================================================
//  the working thread
//============================================================

ps5_bezel::ps5_bezel(std::string const &home, bool italian, bool download, game const &about)
	: m_home(home)
	, m_italian(italian)
	, m_download(download)
	, m_game(about)
{
}


ps5_bezel::~ps5_bezel()
{
	m_stop = true;
	if (m_thread.joinable())
		m_thread.join();
}


std::shared_ptr<ps5_bezel::made const> ps5_bezel::get(std::vector<ps5_box> const &screens, int width, int height, ps5_tube tube)
{
	request what{ screens, width, height, tube };
	if (!(what == m_request))
	{
		// this waits for the one before, which gives up soon
		m_stop = true;
		if (m_thread.joinable())
			m_thread.join();
		m_stop = false;
		if ((what.screens != m_request.screens) || (what.width != m_request.width) || (what.height != m_request.height))
			publish(nullptr);           // else the one there is will do meanwhile
		m_request = std::move(what);
		try
		{
			m_thread = std::thread([this] () { work(m_request); });
		}
		catch (std::exception const &)
		{
			ps5_log("PS5 bezel: no thread to make it on\n");
		}
	}
	std::lock_guard<std::mutex> const guard(m_lock);
	return m_made;
}


void ps5_bezel::publish(std::shared_ptr<made const> result)
{
	std::lock_guard<std::mutex> const guard(m_lock);
	m_made = std::move(result);
}


std::shared_ptr<front_image const> ps5_bezel::own() const
{
	for (std::string const &rom : { m_game.rom, m_game.parent })
		if (!rom.empty())
			if (auto image = ps5_read_picture(m_home + "/bezels/" + rom + ".png"))
				return image;
	return nullptr;
}


ps5_bezel::pieces ps5_bezel::find_pieces(request const &what, bool download)
{
	// one at a time, from whoever knows where they are
	ps5_artwork source(m_home, m_italian, download);
	float const unit = what.height / 1080.0f;
	ps5_box const screens = around(what.screens);
	float const side = (what.width - screens.width() * SMALLER) / 2 / unit - FRAME, room = std::max(side - 2 * std::min(side * 0.09f, 36.0f), 160.0f);
	auto const find =
			[&] (std::initializer_list<front_shot> shots, float most_high) -> std::shared_ptr<front_image const>
			{
				for (std::string const &rom : { m_game.rom, m_game.parent })
					for (front_shot const shot : shots)
					{
						if (rom.empty())
							continue;
						front_game wanted;
						wanted.rom = rom;
						wanted.vertical = m_game.vertical;
						for (;;)
						{
							front_card const card = source.get(wanted, shot, int(room * unit), int(most_high * unit));
							if (m_stop)
								return nullptr;
							if (card.state == front_card::picture::READY)
								return card.image;
							if (card.state != front_card::picture::LOADING)
								break;
							std::this_thread::sleep_for(std::chrono::milliseconds(10));
						}
					}
				return nullptr;
			};

	pieces result;
	result.left = find({ front_shot::FLYER, front_shot::TITLE, front_shot::INGAME }, 860);
	result.right = find({ front_shot::CABINET, front_shot::MARQUEE }, 640);
	result.scene = result.left ? result.left : result.right;
	return result;
}


void ps5_bezel::work(request const &what)
{
	try
	{
		if (auto const image = own())
		{
			if (auto const result = fit(*image, what.screens, what.width, what.height))
			{
				ps5_log("PS5 bezel: %s, from the bezels folder\n", m_game.rom.c_str());
				publish(result);
				return;
			}
			ps5_log("PS5 bezel: %s: the picture in the bezels folder has no see-through window\n", m_game.rom.c_str());
		}

		// with what is there already, and again if there is better to be had
		auto const same = [] (auto const &a, auto const &b) { return a && b && (a->width == b->width) && (a->height == b->height) && (a->pixels == b->pixels); };
		pieces found = find_pieces(what, false);
		if (m_stop)
			return;
		publish(compose(m_game, found, what.screens, what.width, what.height, what.tube));
		if (m_download)
		{
			pieces const more = find_pieces(what, true);
			if (!m_stop && ((more.left && !same(more.left, found.left)) || (more.right && !same(more.right, found.right))))
			{
				found = more;
				publish(compose(m_game, found, what.screens, what.width, what.height, what.tube));
			}
		}
		ps5_box const place = around(what.screens);
		ps5_log("PS5 bezel: %s, %u screen(s) at %.0f,%.0f, %.0f x %.0f, with%s%s%s\n", m_game.rom.c_str(), unsigned(what.screens.size()), place.x0, place.y0, place.width(), place.height(), found.left ? " flyer or screen" : "", found.right ? " cabinet or marquee" : "", (found.left || found.right) ? "" : " its name only");
	}
	catch (std::exception const &ex)
	{
		ps5_log("PS5 bezel: %s\n", ex.what());
	}
}
