// license:BSD-3-Clause
//============================================================
//
//  ps5art.cpp - pictures and descriptions for the frontend
//
//  Looked for on disk first: MAME's own artwork folders in the
//  home directory (snap, titles, marquees, cabinets, flyers),
//  then where ProsperoFront keeps them, then
//  <home>/frontend/<rom>.  What is missing is asked to
//  ArcadeDB (adb.arcadeitalia.net) by ROM name and kept there,
//  so a game is downloaded once.  An empty file records that
//  ArcadeDB has nothing.
//
//  All of it happens on one thread, for the selected game only:
//  scrolling through the list must not flood the server.
//
//============================================================

#include "ps5art.h"
#include "osdps5.h"
#include "ps5sys.h"

#include "bitmap.h"
#include "ioprocs.h"
#include "png.h"

#include "rapidjson/include/rapidjson/document.h"

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>


namespace {

constexpr char const *SERVER = "https://adb.arcadeitalia.net/";
constexpr char const *FRONT_MEDIA = "/data/prosperofront/media/mame/";  // the standalone frontend's

constexpr std::size_t MAX_JSON = 2U << 20;
constexpr std::size_t MAX_PICTURE = 24U << 20;
constexpr std::uint64_t MAX_PIXELS = 40'000'000;
constexpr std::size_t KEEP_PICTURES = 24;

constexpr auto SETTLE_TIME = std::chrono::milliseconds(300);
constexpr auto OFFLINE_TIME = std::chrono::seconds(60);

struct shot_names
{
	char const *field;                  // in ArcadeDB's answer
	char const *file;                   // in the cache
	char const *folder;                 // MAME's artwork folder
	char const *front;                  // in ProsperoFront's
	bool screen;                        // a screenshot: goes in a monitor's proportions
};

constexpr shot_names SHOTS[unsigned(front_shot::COUNT)] = {
		{ "url_image_ingame",  "ingame.png",  "snap",     "snap",    true },
		{ "url_image_title",   "title.png",   "titles",   "title",   true },
		{ "url_image_marquee", "marquee.png", "marquees", "marquee", false },
		{ "url_image_cabinet", "cabinet.png", "cabinets", "cabinet", false },
		{ "url_image_flyer",   "flyer.png",   "flyers",   "flyer",   false },
		{ "url_image_box",     "box.png",     "boxes",    "box",     false } };  // never asked for


bool read_file(std::string const &path, std::string &data)
{
	std::FILE *const file = std::fopen(path.c_str(), "rb");
	if (!file)
		return false;
	data.clear();
	char buffer[16384];
	while (std::size_t const count = std::fread(buffer, 1, sizeof(buffer), file))
		data.append(buffer, count);
	bool const good = !std::ferror(file);
	std::fclose(file);
	return good;
}


// written aside and renamed, so that a file with the right name is whole
bool write_file(std::string const &path, std::string const &data)
{
	std::string const partial = path + ".part";
	std::FILE *const file = std::fopen(partial.c_str(), "wb");
	if (!file)
		return false;
	bool const good = std::fwrite(data.data(), 1, data.size(), file) == data.size();
	if (std::fclose(file) || !good)
	{
		sceKernelUnlink(partial.c_str());
		return false;
	}
	return !sceKernelRename(partial.c_str(), path.c_str());
}


// ArcadeDB sends its texts gzipped, asked or not
bool gunzip(std::string &data, std::size_t limit)
{
	if ((data.size() < 2) || std::memcmp(data.data(), "\x1f\x8b", 2))
		return true;
	z_stream stream;
	std::memset(&stream, 0, sizeof(stream));
	if (inflateInit2(&stream, 16 + MAX_WBITS) != Z_OK)
		return false;
	stream.next_in = reinterpret_cast<Bytef *>(data.data());
	stream.avail_in = uInt(data.size());
	std::string plain;
	int result = Z_OK;
	while ((result == Z_OK) && (plain.size() <= limit))
	{
		char buffer[16384];
		stream.next_out = reinterpret_cast<Bytef *>(buffer);
		stream.avail_out = sizeof(buffer);
		result = inflate(&stream, Z_NO_FLUSH);
		plain.append(buffer, sizeof(buffer) - stream.avail_out);
	}
	inflateEnd(&stream);
	if (result != Z_STREAM_END)
		return false;
	data = std::move(plain);
	return true;
}


// how much each source pixel counts in each destination pixel, along one side
struct span
{
	int first;
	std::vector<float> weights;
};

std::vector<span> make_spans(int source, int target)
{
	std::vector<span> spans(target);
	double const step = double(source) / target;
	for (int i = 0; i < target; i++)
	{
		double const begin = i * step, end = begin + step;
		int const first = int(begin);
		int const last = std::min(int(std::ceil(end)), source);
		spans[i].first = first;
		for (int s = first; s < last; s++)
			spans[i].weights.push_back(float((std::min(end, s + 1.0) - std::max(begin, double(s))) / step));
	}
	return spans;
}


// averages what each pixel covers: smooth when shrinking, crisp when enlarging
std::shared_ptr<front_image const> resize(bitmap_argb32 const &source, int width, int height)
{
	std::vector<span> const columns = make_spans(source.width(), width);
	std::vector<span> const rows = make_spans(source.height(), height);

	auto result = std::make_shared<front_image>();
	result->width = width;
	result->height = height;
	result->pixels.resize(std::size_t(width) * height);

	std::vector<float> total(std::size_t(width) * 3), line(std::size_t(width) * 3);
	int cached = -1;
	for (int y = 0; y < height; y++)
	{
		std::fill(total.begin(), total.end(), 0.0f);
		for (std::size_t r = 0; r < rows[y].weights.size(); r++)
		{
			int const source_y = rows[y].first + int(r);
			if (source_y != cached)
			{
				std::uint32_t const *const pixels = &source.pix(source_y);
				for (int x = 0; x < width; x++)
				{
					float red = 0, green = 0, blue = 0;
					for (std::size_t c = 0; c < columns[x].weights.size(); c++)
					{
						std::uint32_t const pixel = pixels[columns[x].first + int(c)];
						float const weight = columns[x].weights[c] * float(pixel >> 24) / 255.0f;
						red += weight * float((pixel >> 16) & 0xff);
						green += weight * float((pixel >> 8) & 0xff);
						blue += weight * float(pixel & 0xff);
					}
					line[x * 3] = red;
					line[x * 3 + 1] = green;
					line[x * 3 + 2] = blue;
				}
				cached = source_y;
			}
			for (std::size_t i = 0; i < total.size(); i++)
				total[i] += line[i] * rows[y].weights[r];
		}
		for (int x = 0; x < width; x++)
		{
			auto const level = [] (float value) { return std::uint32_t(std::clamp(value + 0.5f, 0.0f, 255.0f)); };
			result->pixels[std::size_t(y) * width + x] = 0xff000000U | (level(total[x * 3 + 2]) << 16) | (level(total[x * 3 + 1]) << 8) | level(total[x * 3]);
		}
	}
	return result;
}


bool read_png(std::string const &data, bitmap_argb32 &bitmap)
{
	// the size is at a fixed place, so a hostile one is refused before decoding
	auto const number =
			[&data] (std::size_t at)
			{
				std::uint64_t value = 0;
				for (int i = 0; i < 4; i++)
					value = (value << 8) | static_cast<unsigned char>(data[at + i]);
				return value;
			};
	if ((data.size() < 33) || std::memcmp(data.data(), "\x89PNG\r\n\x1a\n", 8))
		return false;
	std::uint64_t const pixels = number(16) * number(20);
	if (!pixels || (pixels > MAX_PIXELS) || (number(16) > 16384) || (number(20) > 16384))
		return false;

	util::random_read::ptr const stream = util::ram_read(data.data(), data.size());
	return stream && !util::png_read_bitmap(*stream, bitmap) && bitmap.valid();
}


std::shared_ptr<front_image const> decode(std::string const &data, bool screen, bool vertical, int max_width, int max_height)
{
	bitmap_argb32 bitmap;
	if (!read_png(data, bitmap))
		return nullptr;

	// arcade pixels are not square: a screenshot fills a 4:3 monitor, unless
	// it is so wide that there was more than one
	double ratio = double(bitmap.width()) / bitmap.height();
	if (screen && (ratio < 2.0))
		ratio = vertical ? (3.0 / 4.0) : (4.0 / 3.0);
	int width = max_width, height = int(std::lround(max_width / ratio));
	if (height > max_height)
	{
		height = max_height;
		width = int(std::lround(max_height * ratio));
	}
	return resize(bitmap, std::clamp(width, 1, max_width), std::clamp(height, 1, max_height));
}

} // anonymous namespace


std::shared_ptr<front_image const> ps5_read_picture(std::string const &path)
{
	std::string data;
	bitmap_argb32 bitmap;
	if (!read_file(path, data) || !read_png(data, bitmap))
		return nullptr;
	auto result = std::make_shared<front_image>();
	result->width = bitmap.width();
	result->height = bitmap.height();
	result->pixels.reserve(std::size_t(result->width) * result->height);
	for (int y = 0; y < result->height; y++)
		for (int x = 0; x < result->width; x++)
		{
			std::uint32_t const pixel = bitmap.pix(y, x);
			result->pixels.push_back((pixel & 0xff00ff00U) | ((pixel >> 16) & 0xff) | ((pixel & 0xff) << 16));
		}
	return result;
}


ps5_artwork::ps5_artwork(std::string const &home, bool italian, bool download)
	: m_home(home)
	, m_cache(home + "/frontend")
	, m_italian(italian)
	, m_download(download)
	, m_thread([this] () { run(); })
{
}


ps5_artwork::~ps5_artwork()
{
	{
		std::lock_guard<std::mutex> guard(m_lock);
		m_stop = true;
	}
	m_wake.notify_all();
	m_thread.join();
}


std::string ps5_artwork::cache_path(std::string const &rom, char const *name) const
{
	return m_cache + "/" + rom + "/" + name;
}


//============================================================
//  get - called by the screen every frame
//============================================================

front_card ps5_artwork::get(front_game const &game, front_shot shot, int max_width, int max_height)
{
	request const what{ game.rom, game.vertical, shot, max_width, max_height };
	front_card card;

	std::lock_guard<std::mutex> guard(m_lock);
	auto found = std::find_if(m_pictures.begin(), m_pictures.end(), [&what] (picture const &p) { return p.what == what; });
	bool const again = (found != m_pictures.end()) && (clock::now() >= found->retry_at);
	if (again)
		found->retry_at = clock::time_point::max();
	if (found == m_pictures.end())
	{
		m_pictures.push_front(picture{ what });
		if (m_pictures.size() > KEEP_PICTURES)
			m_pictures.pop_back();
		found = m_pictures.begin();
	}
	else
		m_pictures.splice(m_pictures.begin(), m_pictures, found);

	// ask when the selection changes, or when it is time to try again
	if (again || !(m_wanted == what))
	{
		m_wanted = what;
		m_pending = true;
		m_wake.notify_all();
	}

	card.state = found->state;
	card.image = found->image;
	auto const description = m_descriptions.find(game.rom);
	if (description != m_descriptions.end())
	{
		card.genre = description->second.genre;
		card.players = description->second.players;
	}
	return card;
}


//============================================================
//  the working thread
//============================================================

void ps5_artwork::run()
{
	std::unique_lock<std::mutex> guard(m_lock);
	while (!m_stop)
	{
		if (!m_pending)
		{
			m_wake.wait(guard);
			continue;
		}
		m_pending = false;
		request const what = m_wanted;
		guard.unlock();
		work(what);
		guard.lock();
	}
}


void ps5_artwork::publish(request const &what, front_card::picture state, std::shared_ptr<front_image const> image)
{
	std::lock_guard<std::mutex> guard(m_lock);
	for (picture &p : m_pictures)
	{
		if (p.what == what)
		{
			p.state = state;
			p.image = std::move(image);
			p.retry_at = (state == front_card::picture::OFFLINE) ? (clock::now() + OFFLINE_TIME) : clock::time_point::max();
			break;
		}
	}
}


// waits until the selection has stayed on [what] for a moment
bool ps5_artwork::settled(request const &what)
{
	std::unique_lock<std::mutex> guard(m_lock);
	clock::time_point const until = clock::now() + SETTLE_TIME;
	while (!m_stop && (m_wanted == what))
		if (m_wake.wait_until(guard, until) == std::cv_status::timeout)
			return !m_stop && (m_wanted == what);
	return false;
}


std::shared_ptr<front_image const> ps5_artwork::find_picture(request const &what, bool &known_missing) const
{
	shot_names const &names = SHOTS[unsigned(what.shot)];
	std::string const paths[] = {
			m_home + "/" + names.folder + "/" + what.rom + ".png",
			m_home + "/" + names.folder + "/" + what.rom + "/0000.png",
			std::string(FRONT_MEDIA) + names.front + "/" + what.rom + ".png",
			cache_path(what.rom, names.file) };
	known_missing = false;
	for (std::string const &path : paths)
	{
		std::string data;
		if (!read_file(path, data))
			continue;
		if (auto image = decode(data, names.screen, what.vertical, what.max_width, what.max_height))
			return image;
		if (&path == &paths[3])
			known_missing = true;       // empty, or nothing we can show
	}
	return nullptr;
}


// false only when the network did not answer
bool ps5_artwork::download(std::string const &url, std::size_t limit, std::string const &path, std::string &data)
{
	{
		std::lock_guard<std::mutex> guard(m_lock);
		if (clock::now() < m_offline_until)
			return false;
	}

	int status = 0;
	std::string error;
	data.clear();
	bool const answered = ps5_https_get(url, limit, m_stop, status, data, error);
	if (!answered || (status >= 500) || (status == 429))
	{
		if (!m_stop)
		{
			ps5_log("ProsperoArcade: artwork: %s: %s (HTTP %d)\n", url.c_str(), error.empty() ? "refused" : error.c_str(), status);
			std::lock_guard<std::mutex> guard(m_lock);
			m_offline_until = clock::now() + OFFLINE_TIME;
		}
		return false;
	}
	if ((status != 200) || !gunzip(data, limit))
		data.clear();
	if (!write_file(path, data))
		ps5_log("ProsperoArcade: artwork: cannot write %s\n", path.c_str());
	return true;
}


bool ps5_artwork::describe(std::string const &rom, bool from_network, description &result)
{
	{
		std::lock_guard<std::mutex> guard(m_lock);
		auto const found = m_descriptions.find(rom);
		if (found != m_descriptions.end())
		{
			result = found->second;
			return true;
		}
	}

	std::string const path = cache_path(rom, m_italian ? "info_it.json" : "info_en.json");
	std::string data;
	if (!read_file(path, data))
	{
		if (!from_network)
			return true;
		std::string const url = std::string(SERVER) + "service_scraper.php?ajax=query_mame&lang=" + (m_italian ? "it" : "en") + "&game_name=" + rom;
		if (!download(url, MAX_JSON, path, data))
			return false;
	}
	result.known = true;

	// the server leaves raw control characters in its texts
	for (char &ch : data)
		if (static_cast<unsigned char>(ch) < 0x20)
			ch = ' ';
	rapidjson::Document document;
	document.Parse(data.data(), data.size());
	if (!document.HasParseError() && document.IsObject())
	{
		auto const list = document.FindMember("result");
		if ((list != document.MemberEnd()) && list->value.IsArray() && !list->value.Empty() && list->value[0].IsObject())
		{
			auto const &game = list->value[0];
			auto const text =
					[&game] (char const *name) -> std::string
					{
						auto const field = game.FindMember(name);
						if (field == game.MemberEnd())
							return std::string();
						if (field->value.IsString())
							return field->value.GetString();
						return field->value.IsInt() ? std::to_string(field->value.GetInt()) : std::string();
					};
			result.genre = text("genre");
			result.players = text("players");
			if (result.players == "0")
				result.players.clear();
			for (unsigned i = 0; i < unsigned(front_shot::COUNT); i++)
			{
				// only from the server we asked
				std::string const url = text(SHOTS[i].field);
				if (!url.compare(0, std::strlen(SERVER), SERVER))
					result.pictures[i] = url;
			}
		}
	}

	std::lock_guard<std::mutex> guard(m_lock);
	m_descriptions[rom] = result;
	return true;
}


void ps5_artwork::work(request const &what)
{
	description about;
	describe(what.rom, false, about);

	bool known_missing = false;
	std::shared_ptr<front_image const> image = find_picture(what, known_missing);
	if (image)
		publish(what, front_card::picture::READY, image);
	else if (known_missing || !m_download)
		publish(what, front_card::picture::MISSING, nullptr);

	if (!m_download || (about.known && (image || known_missing)))
		return;

	// a picture nobody waits for any more is asked for when they come back
	if (!settled(what))
	{
		std::lock_guard<std::mutex> guard(m_lock);
		if (!image && !known_missing)
			m_pictures.remove_if([&what] (picture const &p) { return p.what == what; });
		return;
	}

	sceKernelMkdir(m_cache.c_str(), 0777);
	sceKernelMkdir((m_cache + "/" + what.rom).c_str(), 0777);
	if (!about.known && !describe(what.rom, true, about))
	{
		if (!image && !known_missing)
			publish(what, front_card::picture::OFFLINE, nullptr);
		return;
	}
	if (image || known_missing)
		return;

	shot_names const &names = SHOTS[unsigned(what.shot)];
	std::string const &url = about.pictures[unsigned(what.shot)];
	std::string data;
	if (url.empty())
		publish(what, front_card::picture::MISSING, nullptr);
	else if (!download(url, MAX_PICTURE, cache_path(what.rom, names.file), data))
		publish(what, front_card::picture::OFFLINE, nullptr);
	else
	{
		image = decode(data, names.screen, what.vertical, what.max_width, what.max_height);
		publish(what, image ? front_card::picture::READY : front_card::picture::MISSING, image);
	}
}
