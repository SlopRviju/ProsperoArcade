// license:BSD-3-Clause
//
// Draws the frontend's screens on a PC with the console's own code.
//
//     tools/make_font.py ~/ps5/mame /tmp
//     clang++ -std=c++20 -O2 -I /tmp -I src/osd/ps5 -I ~/ps5/mame/3rdparty tools/preview/preview.cpp src/osd/ps5/ps5ui.cpp src/osd/ps5/ps5draw.cpp src/osd/ps5/ps5settings.cpp src/osd/ps5/ps5catalog.cpp -lpthread -o preview
//     ./preview <output folder> [<pictures folder> [<systems>]]
//
// Pictures are <rom>.rgba files: width and height as 32-bit integers, then the
// pixels.  Screens are written as .ppm.  <systems> is a list of real systems to
// measure the speed with, a line each, tab between: rom, title, maker, year,
// source file, then 0 or 1 for: home, working, vertical, clone, save states.

#include "ps5catalog.h"
#include "ps5ini.h"
#include "ps5settings.h"
#include "ps5pool.h"
#include "ps5ui.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>

namespace {

constexpr int WIDTH = 1920, HEIGHT = 1080;

struct sample_cards : front_cards
{
	std::string folder;
	front_card::picture fallback = front_card::picture::MISSING;
	std::map<std::string, std::shared_ptr<front_image const> > loaded;

	virtual front_card get(front_game const &game, front_shot shot, int max_width, int max_height) override
	{
		front_card card;
		card.state = fallback;
		if (game.rom == "kinst")
		{
			card.genre = "Picchiaduro / Scontro";
			card.players = "2";
		}
		if (auto const found = loaded.find(game.rom); found != loaded.end())
		{
			card.image = found->second;
			card.state = front_card::picture::READY;
			return card;
		}
		std::ifstream file(folder + "/" + game.rom + ".rgba", std::ios::binary);
		std::int32_t size[2];
		if (!folder.empty() && file.read(reinterpret_cast<char *>(size), sizeof(size)))
		{
			auto image = std::make_shared<front_image>();
			image->width = size[0];
			image->height = size[1];
			image->pixels.resize(std::size_t(size[0]) * size[1]);
			file.read(reinterpret_cast<char *>(image->pixels.data()), std::streamsize(image->pixels.size() * 4));
			card.image = loaded[game.rom] = image;
			card.state = front_card::picture::READY;
		}
		return card;
	}
};

std::vector<front_game> const FEW = {
	{ "kinst", "Killer Instinct (v1.5d)", "Rare / Nintendo", "1994" },
	{ "pacman", "Pac-Man (Midway)", "Namco (Midway license)", "1980" },
	{ "vsnetscr", "Versus Net Soccer (ver EAD)", "Konami", "1996" },
	{ "sf2", "Street Fighter II: The World Warrior (World 910522)", "Capcom", "1991" } };

std::vector<front_game> many()
{
	std::vector<front_game> games = FEW;
	for (int i = 0; i < 400; i++)
	{
		char rom[16], title[48];
		std::snprintf(rom, sizeof(rom), "game%03d", i);
		std::snprintf(title, sizeof(title), "%c%s %d", 'A' + i % 26, "rcade Sample", i);
		games.push_back({ rom, title, "Maker", "1990", (i % 7) != 0 });
	}
	return games;
}

// one of everything the filters look at
std::vector<front_game> varied()
{
	auto const game =
			[] (char const *rom, char const *title, char const *maker, char const *year, char const *source, front_roms roms, bool working = true, bool vertical = false, bool clone = false, bool disk = false)
			{
				front_game result{ rom, title, maker, year, working, vertical };
				result.roms = roms;
				result.kind = catalog_kind(source, false);
				result.system = catalog_system(source, true);
				result.clone = clone;
				result.disk = disk;
				result.saves = working;
				return result;
			};
	return {
			game("kinst", "Killer Instinct (v1.5d)", "Rare / Nintendo (Midway license)", "1994", "midway/kinst.cpp", front_roms::PRESENT, true, false, false, true),
			game("pacman", "Pac-Man (Midway)", "Namco (Midway license)", "1980", "pacman/pacman.cpp", front_roms::PRESENT, true, true, true),
			game("sf2", "Street Fighter II: The World Warrior (World 910522)", "Capcom", "1991", "capcom/cps1.cpp", front_roms::PRESENT),
			game("ssf2", "Super Street Fighter II: The New Challengers (World 931005)", "Capcom", "1993", "capcom/cps2.cpp", front_roms::PRESENT),
			game("ssf2t", "Super Street Fighter II Turbo (World 940223)", "Capcom", "1994", "capcom/cps2.cpp", front_roms::MISSING),
			game("mslug", "Metal Slug - Super Vehicle-001", "Nazca", "1996", "snk/neogeo.cpp", front_roms::MISSING),
			game("m4andycp", "Andy Capp (Barcrest) (MPU4) (DAC)", "Barcrest", "199?", "barcrest/mpu4mod4oki.cpp", front_roms::MISSING, false),
			game("pong", "Pong (Rev E)", "Atari", "1972", "atari/atarittl.cpp", front_roms::NOT_NEEDED) };
}

std::vector<front_game> real(char const *path)
{
	std::vector<front_game> games;
	std::ifstream file(path);
	for (std::string line; std::getline(file, line); )
	{
		std::istringstream fields(line);
		std::string field[10];
		for (std::string &text : field)
			std::getline(fields, text, '\t');
		front_game game{ field[0], field[1], field[2], field[3], field[6] == "1", field[7] == "1" };
		game.kind = catalog_kind(field[4], field[5] == "1");
		game.system = catalog_system(field[4], true);
		game.clone = field[8] == "1";
		game.saves = field[9] == "1";
		// as if one in twenty were on the disk
		game.roms = (games.size() % 20) ? front_roms::MISSING : front_roms::PRESENT;
		games.push_back(std::move(game));
	}
	return games;
}

void save(front_ui &ui, std::string const &path, bool launching = false, int width = WIDTH, int height = HEIGHT)
{
	std::vector<std::uint32_t> frame(std::size_t(width) * height);
	ui.draw(frame.data(), width, height, launching);
	std::ofstream file(path, std::ios::binary);
	file << "P6\n" << width << " " << height << "\n255\n";
	for (std::uint32_t const pixel : frame)
	{
		char const rgb[] = { char(pixel), char(pixel >> 8), char(pixel >> 16) };
		file.write(rgb, 3);
	}
}

struct player
{
	front_ui &ui;
	std::uint64_t now = 1000;
	front_ui::action last = front_ui::action::NONE;

	void hold(unsigned key, unsigned ms) { for (unsigned t = 0; t < ms; t += 16) ui.update(key, now += 16); }
	void idle(unsigned ms) { for (unsigned t = 0; t < ms; t += 16) ui.update(0, now += 16); }
	// a frame drawn before the picture that is saved, so that fades have ended
	void settle() { std::vector<std::uint32_t> f(std::size_t(WIDTH) * HEIGHT); ui.draw(f.data(), WIDTH, HEIGHT); idle(700); }
	void tap(unsigned key)
	{
		ui.update(0, now += 16);
		last = ui.update(key, now += 16);
		ui.update(0, now += 16);
	}
};

int s_failures = 0;
void check(bool ok, char const *what)
{
	std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
	s_failures += !ok;
}

std::string rom(front_ui const &ui) { return ui.selected() ? ui.selected()->rom : ""; }

} // anonymous namespace


int main(int argc, char *argv[])
{
	std::string const out = argc > 1 ? argv[1] : ".";
	sample_cards cards;
	cards.folder = argc > 2 ? argv[2] : "";

	{
		front_ui ui(cards, true);
		ui.set_games(FEW, {});
		player p{ ui };
		check(ui.update(front_ui::CROSS, 990) == front_ui::action::NONE, "a button still held from the game does not launch");
		p.idle(700);
		check(rom(ui) == "kinst", "sorted by title");
		p.settle();
		save(ui, out + "/list.ppm");
		save(ui, out + "/list720.ppm", false, 1280, 720);
		save(ui, out + "/launch.ppm", true);
		p.tap(front_ui::UP);
		check(rom(ui) == "vsnetscr", "up from the first game wraps to the last");
		p.tap(front_ui::DOWN);
		p.tap(front_ui::DOWN);
		p.tap(front_ui::DOWN);
		p.idle(2600);
		check(rom(ui) == "sf2", "down moves");
		p.settle();
		save(ui, out + "/long_title.ppm");

		p.tap(front_ui::TRIANGLE);          // the keyboard opens on Q
		for (int i = 0; i < 7; i++)
			p.tap(front_ui::RIGHT);         // I
		p.tap(front_ui::DOWN);              // K
		p.tap(front_ui::CROSS);
		check(rom(ui) == "kinst", "typing K finds kinst");
		p.idle(320);
		save(ui, out + "/search.ppm");
		p.tap(front_ui::CROSS);             // KK
		check(!ui.selected(), "no match selects nothing");
		p.tap(front_ui::CIRCLE);
		p.tap(front_ui::CROSS);
		check(p.last == front_ui::action::NONE, "nothing to launch without a match");
		save(ui, out + "/no_match.ppm");
		p.tap(front_ui::CIRCLE);
		check(ui.selected() != nullptr, "circle shows every game again");
		p.tap(front_ui::CROSS);
		check(p.last == front_ui::action::LAUNCH, "cross launches");
		p.tap(front_ui::OPTIONS);
		check(p.last == front_ui::action::MAME_MENU, "options opens MAME's menu");
		p.tap(front_ui::CIRCLE);
		save(ui, out + "/quit.ppm");
		p.tap(front_ui::CIRCLE);
		check(p.last == front_ui::action::NONE, "circle cancels quitting");
		p.tap(front_ui::CIRCLE);
		p.tap(front_ui::CROSS);
		check(p.last == front_ui::action::EXIT, "cross confirms quitting");
		ui.show_message("KINST NON SI AVVIA", "kinst.zip: mancano file ROM.\n\nu98-l15.bin NOT FOUND\nu10-l1 NOT FOUND (tried in kinst)\nkinst.chd NOT FOUND\n\nRequired files are missing, the machine cannot be run.");
		save(ui, out + "/message.ppm");
	}
	{
		cards.fallback = front_card::picture::OFFLINE;
		front_ui ui(cards, false);
		ui.set_games(many(), {});
		player p{ ui };
		p.idle(400);
		p.tap(front_ui::R2);
		check(ui.selected()->title[0] == 'B', "R2 goes to the next letter");
		p.tap(front_ui::R1);
		p.tap(front_ui::L2);
		p.tap(front_ui::L2);
		check(ui.selected()->title[0] == 'A', "L2 goes back a letter");
		for (int i = 0; i < 9; i++)
			p.tap(front_ui::R1);
		p.idle(80);
		save(ui, out + "/scrolling.ppm");
		p.idle(700);
		p.settle();
		save(ui, out + "/many.ppm");
	}
	{
		front_ui ui(cards, true);
		ui.set_games({}, { "/data/mame/roms", "/data/roms", "/mnt/usb0/roms ... /mnt/usb8/roms", "PPSA99289/roms" });
		player p{ ui };
		p.idle(700);
		p.tap(front_ui::CROSS | front_ui::DOWN | front_ui::L2);
		check(!ui.selected(), "an empty list survives every key");
		p.settle();
		save(ui, out + "/empty.ppm");
	}
	{
		check(catalog_system("../../../../../src/mame/capcom/cps2.cpp", true) == "Capcom CPS-2", "a source file has its system's name");
		check(catalog_system("src/mame/taito/arkanoid.cpp", true) == "Taito (altri)", "or its maker's");
		check(catalog_kind("src/mame/barcrest/mpu4vid.cpp", false) == front_kind::SLOT, "slot machines are told apart");
		check(catalog_kind("src/mame/nintendo/nes.cpp", true) == front_kind::HOME, "consoles too");
		check(catalog_kind("src/mame/capcom/cps2.cpp", false) == front_kind::ARCADE, "the rest is arcade");

		cards.fallback = front_card::picture::MISSING;
		front_ui ui(cards, true);
		std::vector<std::string> const folders{ "/data/mame/roms", "/data/roms", "/mnt/usb0/roms ... /mnt/usb8/roms", "PPSA99289/roms" };
		ui.set_games(varied(), folders);
		player p{ ui };
		p.idle(700);
		check(ui.listed() == 4, "only the games with ROMs are listed at first");
		p.settle();
		save(ui, out + "/available.ppm");

		p.ui.update(front_ui::LEFT, p.now += 16);
		p.hold(front_ui::LEFT, 1500);
		check(!ui.browsing(), "left opens the filters");
		check(ui.listed() == 4, "and holding it changes none");
		save(ui, out + "/filters.ppm");
		p.tap(front_ui::RIGHT);
		check(rom(ui) != "" && ui.selected()->roms == front_roms::MISSING, "right goes on to the games without ROMs");
		p.tap(front_ui::RIGHT);
		check(rom(ui) == "pong", "then to those that need none");
		p.tap(front_ui::RIGHT);
		check(ui.listed() == 8, "then to all of them");

		p.tap(front_ui::DOWN);
		p.tap(front_ui::DOWN);
		p.tap(front_ui::CROSS);
		p.idle(300);
		save(ui, out + "/systems.ppm");
		p.tap(front_ui::DOWN);              // Atari TTL
		p.tap(front_ui::DOWN);              // Barcrest MPU4
		p.tap(front_ui::DOWN);              // Capcom CPS-1
		p.tap(front_ui::DOWN);              // Capcom CPS-2
		p.tap(front_ui::CROSS);
		check((ui.listed() == 2) && (ui.selected()->system == "Capcom CPS-2"), "a system is picked from its list");
		p.tap(front_ui::DOWN);
		p.tap(front_ui::RIGHT);
		check(ui.listed() == 2, "filters add up");
		p.tap(front_ui::LEFT);
		std::string const kept = ui.filters();
		p.settle();
		save(ui, out + "/filtered.ppm");
		p.tap(front_ui::CIRCLE);
		check(ui.browsing(), "circle closes the filters");
		p.settle();
		save(ui, out + "/chips.ppm");

		front_ui again(cards, true);
		again.set_filters(kept + "nonsense\nworking=perhaps\n=\n");
		again.set_games(varied(), folders);
		check(again.filters() == kept, "filters are found again, and nonsense is not");
		player q{ again };
		check(again.listed() == 2, "and work");

		for (unsigned i = 0; (i < ui.listed()) && (ui.selected()->roms != front_roms::MISSING); i++)
			p.tap(front_ui::DOWN);
		p.tap(front_ui::CROSS);
		check(p.last == front_ui::action::NONE, "a game without ROMs asks first");
		save(ui, out + "/missing.ppm");
		p.tap(front_ui::CIRCLE);
		p.tap(front_ui::CROSS);
		p.tap(front_ui::CROSS);
		check(p.last == front_ui::action::LAUNCH, "but can be tried");

		p.tap(front_ui::TRIANGLE);
		for (int i = 0; i < 7; i++)
			p.tap(front_ui::RIGHT);
		p.tap(front_ui::DOWN);              // K, which no CPS-2 game has
		p.tap(front_ui::CROSS);
		check(!ui.selected(), "the search stays inside the filters");
		p.tap(front_ui::CIRCLE);
		p.settle();
		save(ui, out + "/outside.ppm");
		p.tap(front_ui::LEFT);
		p.tap(front_ui::SQUARE);
		check(ui.selected() != nullptr, "square puts the filters back");
		p.tap(front_ui::CIRCLE);
		p.tap(front_ui::CIRCLE);
		check(ui.browsing() && (ui.listed() == 4), "and circle the search");

		// a maker out of several, without the note after them
		again.set_filters("roms=\nsystem=\nmaker=Nintendo\n");
		check(rom(again) == "kinst", "each of a game's makers finds it");
		again.set_filters("year=2525\n");
		check(!again.selected(), "a filter can leave nothing");
		q.tap(front_ui::LEFT);
		q.tap(front_ui::DOWN);
		q.tap(front_ui::LEFT | front_ui::CROSS);
		q.tap(front_ui::R2 | front_ui::R1 | front_ui::DOWN);
		q.tap(front_ui::CIRCLE);
		q.tap(front_ui::CIRCLE);
		q.settle();
		save(again, out + "/nothing.ppm");
	}
	{
		front_ui ui(cards, true);
		ui.set_games(FEW, {});
		player p{ ui };
		p.idle(700);
		p.tap(front_ui::RIGHT);
		check(ui.browsing(), "without settings right does nothing");
		ui.set_settings({
				{ "Risoluzione", { "1080p", "4K" }, { "Immagine a 1920x1080.", "Immagine a 3840x2160: scritte e bordi pi\u00f9 nitidi." }, 1 },
				{ "Aspetto", { "Nitido", "Morbido", "Arrotondato" }, { "Pixel quadrati.", "Sfuma i pixel.", "Arrotonda i contorni disegnati a mano, poi li sfuma: per i giochi a sprite." }, 0 } });
		p.ui.update(front_ui::RIGHT, p.now += 16);
		p.hold(front_ui::RIGHT, 1500);
		check(!ui.browsing() && (ui.settings()[0].value == 1), "right opens the settings, and holding it changes none");
		p.tap(front_ui::LEFT);
		check(ui.settings()[0].value == 0, "left changes one");
		p.tap(front_ui::LEFT);
		p.tap(front_ui::DOWN);
		p.tap(front_ui::CROSS);
		p.tap(front_ui::RIGHT);
		check((ui.settings()[0].value == 1) && (ui.settings()[1].value == 2), "each has its own value");
		p.settle();
		save(ui, out + "/settings.ppm");
		p.tap(front_ui::RIGHT);
		check(ui.settings()[1].value == 0, "after the last comes the first");
		p.tap(front_ui::CIRCLE);
		check(ui.browsing(), "circle closes them");
		p.settle();
		save(ui, out + "/footer.ppm");
	}
	{
		ps5_ini_values const values{ { "ps5_resolution", "4k" }, { "ps5_filter", "smooth" } };
		std::string const text = "# comment\r\nps5_resolution   1080p\r\n\n  ps5_resolution 720\nps5_resolution_x 1\nskip_gameinfo 1";
		std::string const changed = ps5_change_ini(text, values);
		check(changed == "# comment\r\nps5_resolution            4k\n\nps5_resolution_x 1\nskip_gameinfo 1\nps5_filter                smooth\n", "settings are changed in place, or added");
		check(ps5_change_ini(changed, values) == changed, "and only once");
		check(ps5_change_ini("", values) == "ps5_resolution            4k\nps5_filter                smooth\n", "a new file has only them");
		check((ps5_ini_value(text, "ps5_resolution") == "720") && ps5_ini_value(text, "ps5_filter").empty() && (ps5_ini_value("a \"b c\" # d\r\n#a e", "a") == "b c"), "and are read as MAME reads them");
		ps5_video_settings video = ps5_video_settings::from_ini("PS5_x 1\n");
		check(video.uhd && (video.filter == ps5_filter::SHARP), "without them there are the defaults");
		for (bool const uhd : { false, true })
			for (unsigned i = 0; i < unsigned(ps5_filter::COUNT); i++)
			{
				video.uhd = uhd;
				video.filter = ps5_filter(i);
				check((ps5_video_settings::from_ini(video.change_ini(text)) == video) && (ps5_video_settings::from_panel(video.panel(true)) == video), (std::string("there and back: ") + video.resolution_name() + ", " + video.filter_name()).c_str());
			}
	}
	{
		// with threads and without, through a change of game and every panel
		constexpr int W4 = 3840, H4 = 2160;
		ps5_pool pool(6);
		front_ui alone(cards, true), shared(cards, true);
		shared.set_pool(&pool);
		player p{ alone }, q{ shared };
		std::vector<std::uint32_t> a(std::size_t(W4) * H4), b(a.size());
		bool same = true;
		for (front_ui *const ui : { &alone, &shared })
		{
			ui->set_games(varied(), {});
			ui->set_settings({ { "A", { "B" }, { "C" }, 0 } });
		}
		for (unsigned const key : { 0U, unsigned(front_ui::DOWN), 0U, unsigned(front_ui::LEFT), unsigned(front_ui::CROSS), unsigned(front_ui::CIRCLE), unsigned(front_ui::CIRCLE), unsigned(front_ui::RIGHT), unsigned(front_ui::CIRCLE), unsigned(front_ui::TRIANGLE) })
		{
			p.tap(key);
			q.tap(key);
			p.idle(120);
			q.idle(120);
			alone.draw(a.data(), W4, H4);
			shared.draw(b.data(), W4, H4);
			same = same && (a == b);
		}
		check(same, "several threads draw the same as one, in 4K");
	}
	if (argc > 3)
	{
		std::vector<front_game> const games = real(argv[3]);
		front_ui ui(cards, true);
		player p{ ui };
		auto const timed =
				[&games] (char const *what, auto &&work)
				{
					auto const start = std::chrono::steady_clock::now();
					work();
					std::printf("%5.1f ms  %s, %u systems\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(), what, unsigned(games.size()));
				};
		timed("setting the games", [&] { ui.set_games(games, {}); });
		p.idle(700);
		p.settle();
		save(ui, out + "/real_list.ppm");
		p.tap(front_ui::LEFT);
		timed("changing a filter", [&] { p.tap(front_ui::LEFT); });
		p.settle();
		save(ui, out + "/real_filters.ppm");
		p.tap(front_ui::DOWN);
		p.tap(front_ui::CROSS);
		p.settle();
		save(ui, out + "/real_types.ppm");
		p.tap(front_ui::CIRCLE);
		p.tap(front_ui::DOWN);
		timed("listing the systems", [&] { p.tap(front_ui::CROSS); });
		p.tap(front_ui::R2);
		p.tap(front_ui::R2);
		p.tap(front_ui::R2);
		p.tap(front_ui::R2);
		p.settle();
		save(ui, out + "/real_systems.ppm");
		p.tap(front_ui::CIRCLE);
		p.tap(front_ui::DOWN);
		p.tap(front_ui::CROSS);
		for (int i = 0; i < 4; i++)
			p.tap(front_ui::R2);
		p.settle();
		save(ui, out + "/real_makers.ppm");
		p.tap(front_ui::CIRCLE);
		p.tap(front_ui::CIRCLE);
		p.tap(front_ui::TRIANGLE);
		timed("typing a letter", [&] { p.tap(front_ui::CROSS); });
	}
	if (argc > 3)
	{
		ps5_pool pool(6);
		for (int const height : { 1080, 2160 })
			for (bool const threads : { false, true })
			{
				front_ui ui(cards, true);
				ui.set_games(FEW, {});
				if (threads)
					ui.set_pool(&pool);
				int const width = height * 16 / 9;
				std::vector<std::uint32_t> frame(std::size_t(width) * height);
				std::uint64_t now = 1000;
				std::vector<double> times;
				for (int i = 0; i < 240; i++)
				{
					auto const start = std::chrono::steady_clock::now();
					ui.update((i % 60 == 30) ? front_ui::DOWN : 0, now += 16);
					ui.draw(frame.data(), width, height);
					times.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
				}
				std::sort(times.begin(), times.end());
				std::printf("%dp, %s: %.1f ms typical, %.1f ms while fading (90%%), %.1f ms at worst\n", height, threads ? "six threads" : "one thread", times[120], times[216], times.back());
			}
	}
	return s_failures ? 1 : 0;
}
