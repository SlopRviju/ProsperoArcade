// license:BSD-3-Clause
//============================================================
//
//  ps5ui.h - the frontend's screen: game list, search and
//  game card
//
//  Depends on neither MAME nor the console, so it can be built
//  and looked at on a PC (tools/preview).
//
//============================================================
#ifndef MAME_OSD_PS5_PS5UI_H
#define MAME_OSD_PS5_PS5UI_H

#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>


enum class front_kind { ARCADE, HOME, HANDHELD, SLOT, PINBALL, COUNT };

// whether a game's ROMs are there; some systems have none to look for
enum class front_roms { PRESENT, MISSING, NOT_NEEDED, COUNT };

struct front_game
{
	std::string rom;
	std::string title;
	std::string maker;
	std::string year;
	bool working = true;
	bool vertical = false;              // the monitor stands on its side
	front_roms roms = front_roms::PRESENT;
	front_kind kind = front_kind::ARCADE;
	std::string system{};               // the hardware it runs on
	bool clone = false;                 // a variant of another game
	bool disk = false;                  // needs a hard disk or CD image
	bool saves = false;                 // save states work

	// only the standalone frontend, whose games are files too, fills these in
	std::string id{};                   // unique among all games; [rom] when empty
	std::string tag{};                  // shown instead of [rom]
	std::string region{};
	std::string edition{};              // "Beta", "Hack"...; empty for the game as it was sold
	std::string emulator{};
	std::string place{};                // the drive it is on
	std::string art{};                  // whose pictures it has: a system's
	std::string file{};                 // its file's name, without folder and extension
	bool favourite = false;

	std::string const &key() const { return id.empty() ? rom : id; }
};


// what the list can be narrowed by, in the order of the filter panel
enum class front_filter
{
	ROMS, KIND, SYSTEM, MAKER, YEAR, WORKING, CLONE, SCREEN, DISK, SAVES,
	FAVOURITE, REGION, EDITION, EMULATOR, PLACE,
	COUNT
};


// pictures of a game, in the order SQUARE goes through them
enum class front_shot { INGAME, TITLE, MARQUEE, CABINET, FLYER, BOX, COUNT };

// pixels are 0xAABBGGRR, like the display's
struct front_image
{
	int width = 0;
	int height = 0;
	std::vector<std::uint32_t> pixels;
};

struct front_card
{
	enum class picture { LOADING, READY, MISSING, OFFLINE };

	picture state = picture::MISSING;
	std::shared_ptr<front_image const> image;
	std::string genre;
	std::string players;
};


// where pictures and descriptions come from; called every frame, so it must
// answer right away with what it has
class front_cards
{
public:
	virtual ~front_cards() = default;
	virtual front_card get(front_game const &game, front_shot shot, int max_width, int max_height) = 0;
};


// something to choose in the settings panel, already in the user's language
struct front_setting
{
	std::string name;
	std::vector<std::string> values;
	std::vector<std::string> notes;     // what each value does
	unsigned value = 0;
};


// what changes between ProsperoArcade's own list, which is all there is, and one
// of the lists of the standalone frontend
struct front_style
{
	std::string logo = "PROSPEROARCADE";
	std::vector<front_filter> filters{
			front_filter::ROMS, front_filter::KIND, front_filter::SYSTEM, front_filter::MAKER, front_filter::YEAR,
			front_filter::WORKING, front_filter::CLONE, front_filter::SCREEN, front_filter::DISK, front_filter::SAVES };
	std::vector<front_shot> shots{ front_shot::INGAME, front_shot::TITLE, front_shot::MARQUEE, front_shot::CABINET, front_shot::FLYER };
	std::vector<front_shot> set_shots{};    // for ROM sets among other games: a cabinet has no box; [shots] when empty
	bool inside = false;                // there is a screen to go back to, and favourites
	bool in_order = false;              // the games are sorted already
	std::string where_to{};             // what to do when there are no games
	std::shared_ptr<front_image const> scene{};  // shown behind everything
	std::uint32_t color = 0;            // the scene's

	// draws all that is behind the list, the game included, every frame: the
	// list then takes the left side alone, and the card gives way to a caption
	std::function<void (std::uint32_t *frame, int width, int height)> stage{};
};


namespace front_draw { class canvas; }  // ps5draw.h
class ps5_pool;                         // ps5pool.h

class front_ui
{
public:
	enum key : unsigned
	{
		UP = 0x001, DOWN = 0x002, LEFT = 0x004, RIGHT = 0x008,
		CROSS = 0x010, CIRCLE = 0x020, SQUARE = 0x040, TRIANGLE = 0x080,
		L1 = 0x100, R1 = 0x200, L2 = 0x400, R2 = 0x800, OPTIONS = 0x1000
	};

	enum class action { NONE, LAUNCH, MAME_MENU, EXIT, BACK, FAVOURITE };

	front_ui(front_cards &cards, bool italian);

	// before the games; the scene alone may also change later
	void set_style(front_style style);
	void set_italian(bool italian);
	void set_scene(std::shared_ptr<front_image const> scene);
	void repaint();

	// [folders] is shown when there is no game at all
	// what searching and sorting look at, in capitals
	struct key_text
	{
		std::string rom;
		std::string title;
	};
	struct game_list
	{
		std::vector<front_game> games;
		std::vector<key_text> keys;     // one for each game
		bool any_present = false;
	};

	void set_games(std::vector<front_game> games, std::vector<std::string> folders);
	// putting tens of thousands of games in order takes longer than a frame:
	// it can be done on another thread, and what there was be thrown away there
	static game_list arrange(std::vector<front_game> games, bool in_order);
	void set_list(game_list list, std::vector<std::string> folders);
	game_list take_games();

	// the filters as text, to find them again the next time; lines that make
	// no sense are ignored
	std::string filters() const;
	void set_filters(std::string_view text);

	// the panel RIGHT opens; without settings there is none
	void set_settings(std::vector<front_setting> settings, std::string owner = std::string())
	{
		m_settings = std::move(settings);
		m_settings_owner = std::move(owner);
		m_setting_row = 0;
	}
	std::vector<front_setting> const &settings() const { return m_settings; }

	// a message box, closed by any face button
	void show_message(std::string title, std::string text);

	// [held] is a mask of keys, [now] a clock in milliseconds
	action update(unsigned held, std::uint64_t now);

	// after an absence: buttons must be released before they count
	void resume() { m_held = ~0U; }

	// threads to draw with; without them draw() does it all by itself
	void set_pool(ps5_pool *pool) { m_pool = pool; }

	// a width x height frame, 16:9
	void draw(std::uint32_t *frame, int width, int height, bool launching = false);

	front_game const *selected() const;
	int place() const { return m_selected; }
	front_game const &listed(int index) const { return m_games[m_visible[std::size_t(index)]]; }
	std::uint32_t accent() const;       // the selected game's colour
	front_shot shot() const { return shots()[shot_index()]; }
	bool turned() const { return m_turned; }    // on the stage, the box shows its back
	bool select_game(std::string const &key);
	void set_favourite(std::string const &key, bool favourite);
	void open_search();
	std::size_t listed() const { return m_visible.size(); }

	// whether the list is what the buttons act on, with nothing open over it
	bool browsing() const { return m_mode == mode::LIST; }
	bool searched() const { return !m_query.empty(); }

private:
	enum class mode { LIST, SEARCH, FILTERS, CHOICES, SETTINGS, CONFIRM_LAUNCH, CONFIRM_EXIT, MESSAGE };

	// one value a filter can have; an empty one lets everything through
	struct choice
	{
		std::string value;
		std::string label;
		unsigned count = 0;             // games there would be with it
	};

	front_filter filter_row() const { return m_style.filters[m_filter_row]; }
	bool has_filter(front_filter which) const;
	void reset_filters();
	void filter();
	void refilter();                    // keeps the selected game if it can
	bool passes(front_game const &game, front_filter except = front_filter::COUNT) const;
	std::vector<choice> choices(front_filter which) const;
	std::string choice_label(front_filter which, std::string const &value) const;
	void set_filter(front_filter which, std::string const &value);
	bool default_filters() const;
	void select_choice(int index);
	void update_filters(unsigned pressed);
	void update_choices(unsigned pressed);
	void update_settings(unsigned pressed);
	void select(int index);
	std::vector<front_shot> const &shots() const;
	unsigned shot_index() const;
	void jump_letter(int direction);
	unsigned key_presses(unsigned held, std::uint64_t now);
	void update_list(unsigned pressed, action &result);
	void update_search(unsigned pressed);

	void share(int height, std::function<void (int top, int bottom)> const &work) const;
	void paint(front_draw::canvas &out, front_card const &card, bool launching) const;
	void paint_scene(int width, int height);
	void update_backdrop(int width, int height, front_card const &card);
	void light_up(front_card const &card);
	bool staged() const { return bool(m_style.stage); }
	bool can_turn() const { return selected() && selected()->rom.empty(); }     // arcade games have no box
	int list_x() const;
	int list_w() const;
	int footer_y() const;
	void draw_caption(front_draw::canvas &out, front_card const &card) const;
	void draw_header(front_draw::canvas &out) const;
	void draw_list(front_draw::canvas &out) const;
	void draw_card(front_draw::canvas &out, front_card const &card) const;
	void draw_footer(front_draw::canvas &out) const;
	void draw_search(front_draw::canvas &out) const;
	void draw_filters(front_draw::canvas &out) const;
	void draw_settings(front_draw::canvas &out) const;
	void draw_box(front_draw::canvas &out, std::string const &title, std::string const &text, std::string const &hint, bool shout) const;

	front_cards &m_cards;
	ps5_pool *m_pool = nullptr;
	struct words;
	words const *m_words_now;

	front_style m_style;
	std::vector<front_game> m_games;
	std::vector<key_text> m_keys;       // one for each game
	std::vector<std::string> m_folders;
	std::vector<unsigned> m_visible;    // indices into m_games
	std::string m_query;
	std::array<std::string, std::size_t(front_filter::COUNT)> m_filters;
	unsigned m_filtered_out = 0;        // games the search finds but the filters hide
	bool m_any_present = false;
	int m_selected = 0;
	int m_top = 0;
	unsigned m_shot = 0;                // index into shots()
	bool m_turned = false;

	mode m_mode = mode::LIST;
	std::string m_message_title;
	std::string m_message;
	unsigned m_filter_row = 0;          // index into the style's
	std::vector<choice> m_choices;      // of the filter being picked
	int m_choice = 0;
	int m_choice_top = 0;
	std::uint64_t m_panel_at = 0;       // when the filter panel was opened
	std::vector<front_setting> m_settings;
	std::string m_settings_owner;       // the emulator they are for, when there are more
	unsigned m_setting_row = 0;
	int m_key_row = 1;
	int m_key_column = 0;

	std::uint64_t m_now = 0;
	std::uint64_t m_selected_at = 0;
	std::uint64_t m_repeat_at = 0;
	unsigned m_held = ~0U;              // nothing counts until everything is released once

	std::uint64_t m_moved_at = 0;
	float m_scroll = 0;                 // m_top and m_selected, on their way there
	float m_bar = 0;

	// the light behind everything, fading from one game's to the next
	std::vector<std::uint32_t> m_backdrop;
	std::vector<std::uint32_t> m_backdrop_from;
	std::vector<std::uint32_t> m_shown;
	std::shared_ptr<front_image const> m_backdrop_image;
	std::string m_backdrop_rom;
	std::shared_ptr<front_image const> m_backdrop_scene;
	std::uint64_t m_backdrop_at = 0;
	std::uint64_t m_shown_at = 0;
	std::shared_ptr<front_image const> m_tube;          // the picture, ready for the CRT
	std::shared_ptr<front_image const> m_tube_source;
	std::uint32_t m_accent = 0xffffffffU;
	std::uint32_t m_accent_from = 0xffffffffU;
};

#endif // MAME_OSD_PS5_PS5UI_H
