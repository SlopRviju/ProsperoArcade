// license:BSD-3-Clause
//============================================================
//
//  ps5ui.cpp - the frontend's screen
//
//  Modern on the outside: smooth type, a blurred backdrop and
//  an accent colour taken from the game's own picture, things
//  that slide into place.  Retro at heart: a pixel logo and
//  labels, and pictures shown on a CRT with its scan lines.
//
//  Sizes are in 1/1080ths of the display's height.
//
//============================================================

#include "ps5draw.h"
#include "ps5pool.h"
#include "ps5ui.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string_view>
#include <utility>

using namespace front_draw;


namespace {

// the list
constexpr int LIST_X = 72, LIST_Y = 162, LIST_W = 852, ROW_H = 74, ROWS = 10;
constexpr int LIST_H = ROWS * ROW_H;
constexpr int STAGE_LIST_X = 98, STAGE_LIST_W = 624, STAGE_FOOTER_Y = 1034;    // with a stage behind
constexpr int CAPTION_X = 1340, CAPTION_W = 1040;
// the game: its picture on a 4:3 screen, then what is known about it
constexpr int CARD_X = 984, CARD_W = 840, SHOT_Y = 142, SHOT_H = 630;
constexpr int FOOTER_Y = 1012, CHIPS_Y = 130;
// the filter panel, over the list
constexpr int PANEL_X = 48, PANEL_Y = 126, PANEL_W = 900, PANEL_H = 838;
constexpr int PANEL_ROWS_Y = PANEL_Y + 104, PANEL_ROW_H = 70;
constexpr int CHOICE_ROWS = 10;
// the settings, over the game
constexpr int SETTINGS_X = 972, SETTINGS_W = 876;

constexpr char const *KEY_ROWS[] = { "1234567890", "QWERTYUIOP", "ASDFGHJKL-", "ZXCVBNM'.&" };
constexpr int KEY_ROW_COUNT = 5;        // the last one is space / delete / done
constexpr int KEY_COLUMNS = 10;

constexpr unsigned REPEAT_KEYS = front_ui::UP | front_ui::DOWN | front_ui::LEFT | front_ui::RIGHT | front_ui::L1 | front_ui::R1;
constexpr std::uint64_t REPEAT_DELAY = 350, REPEAT_RATE = 70;
constexpr std::uint64_t FADE_TIME = 350;

} // anonymous namespace


//============================================================
//  words
//============================================================

struct front_ui::words
{
	char const *game, *games, *found_one, *found, *play, *search, *picture, *clear, *quit, *menu, *page;
	char const *systems, *favourite, *press_start, *loading, *no_picture, *offline, *not_working, *player, *players;
	char const *search_title, *type, *del, *space, *done, *close;
	char const *no_match, *no_games, *no_games_text, *quit_title, *quit_text, *quit_hint, *ok, *starting;
	char const *shots[unsigned(front_shot::COUNT)];
	char const *filters, *change, *choose, *reset, *back, *letter, *more_outside, *nothing_left, *thousands;
	char const *no_rom, *no_rom_title, *no_rom_text, *no_rom_hint;
	char const *facets[unsigned(front_filter::COUNT)];
	char const *any[unsigned(front_filter::COUNT)];
	char const *roms[unsigned(front_roms::COUNT)];
	char const *kinds[unsigned(front_kind::COUNT)];
	// no and yes
	char const *working_is[2], *clone_is[2], *vertical_is[2], *disk_is[2], *saves_is[2], *favourite_is[2];
	char const *sold;
	char const *settings, *turn;

	static words const &pick(bool italian);
};


front_ui::words const &front_ui::words::pick(bool italian)
{
	static constexpr words ENGLISH = {
			"game", "games", "found", "found", "Play", "Search", "Picture", "Show all", "Quit", "MAME menu", "Page",
			"Systems", "Favourite", "INSERT COIN", "LOADING...", "NO PICTURE", "PICTURES OFFLINE", "Does not work properly", "player", "players",
			"Search by ROM name or title", "Type", "Delete", "Space", "Done", "Close",
			"Nothing found for", "No games yet", "Copy the ROMs (.zip or .7z, with MAME's names) into one of these folders:",
			"Quit?", "Close ProsperoArcade and go back to the console?", "Cross: quit     Circle: stay", "Press a button to go on", "GET READY!",
			{ "IN GAME", "TITLE SCREEN", "MARQUEE", "CABINET", "FLYER", "BOX" },
			"Filters", "Change", "Choose", "Reset", "Back", "Letter", "more outside the filters", "No game passes these filters", ",",
			"ROM missing", "ROM not found", "It needs %s.zip (or .7z) in one of these folders:\n\n", "Cross: try anyway     Circle: back",
			{ "Games", "Type", "System", "Maker", "Year", "Emulation", "Versions", "Screen", "Disk (CHD)", "Save states",
				"Favourites", "Region", "Edition", "Emulator", "Drive" },
			{ "All", "All", "All", "All", "All", "All", "All", "All", "All", "All", "All", "All", "All", "All", "All" },
			{ "Available", "Unavailable", "No ROMs needed" },
			{ "Arcade", "Consoles and computers", "Handhelds and TV games", "Slot machines", "Pinball" },
			{ "Not working", "Working" }, { "Originals only", "Clones only" }, { "Horizontal", "Vertical" },
			{ "Not needed", "Needed" }, { "Not supported", "Supported" }, { "The others", "Favourites only" }, "As sold", "Video", "Turn the box" };
	static constexpr words ITALIAN = {
			"gioco", "giochi", "trovato", "trovati", "Gioca", "Cerca", "Immagine", "Mostra tutti", "Esci", "Menu MAME", "Pagina",
			"Sistemi", "Preferito", "INSERT COIN", "CARICAMENTO...", "NESSUNA IMMAGINE", "IMMAGINI OFFLINE", "Non funziona bene", "giocatore", "giocatori",
			"Cerca per nome ROM o titolo", "Scrivi", "Cancella", "Spazio", "Fine", "Chiudi",
			"Nessun gioco trovato per", "Nessun gioco", "Copia le ROM (.zip o .7z, con i nomi di MAME) in una di queste cartelle:",
			"Uscire?", "Chiudere ProsperoArcade e tornare alla console?", "Croce: esci     Cerchio: resta", "Premi un tasto per continuare", "PREPARATI!",
			{ "IN GIOCO", "TITOLO", "INSEGNA", "CABINATO", "VOLANTINO", "SCATOLA" },
			"Filtri", "Cambia", "Scegli", "Azzera", "Indietro", "Lettera", "fuori dai filtri", "Nessun gioco con questi filtri", ".",
			"ROM mancante", "ROM non trovata", "Serve %s.zip (o .7z) in una di queste cartelle:\n\n", "Croce: prova lo stesso     Cerchio: indietro",
			{ "Giochi", "Tipo", "Sistema", "Produttore", "Anno", "Emulazione", "Versioni", "Schermo", "Disco (CHD)", "Salvataggi",
				"Preferiti", "Regione", "Edizione", "Emulatore", "Disco" },
			{ "Tutti", "Tutti", "Tutti", "Tutti", "Tutti", "Tutti", "Tutte", "Tutti", "Tutti", "Tutti", "Tutti", "Tutte", "Tutte", "Tutti", "Tutti" },
			{ "Disponibili", "Non disponibili", "Senza ROM" },
			{ "Arcade", "Console e computer", "Portatili e giochi TV", "Slot machine", "Flipper" },
			{ "Non funzionanti", "Funzionanti" }, { "Solo originali", "Solo cloni" }, { "Orizzontale", "Verticale" },
			{ "Non richiesto", "Richiesto" }, { "Non supportati", "Supportati" }, { "Gli altri", "Solo preferiti" }, "Originale", "Video", "Gira la scatola" };
	return italian ? ITALIAN : ENGLISH;
}


//============================================================
//  filters
//============================================================

namespace {

// how each filter and its fixed values are written in the saved text
constexpr char const *FILTER_KEYS[] = { "roms", "type", "system", "maker", "year", "working", "clone", "vertical", "disk", "saves", "favourite", "region", "edition", "emulator", "place" };
constexpr char const *ROMS_VALUES[] = { "present", "missing", "none" };
constexpr char const *KIND_VALUES[] = { "arcade", "home", "handheld", "slot", "pinball" };
constexpr char const *FLAG_VALUES[] = { "no", "yes" };
constexpr char const *SOLD = "sold";    // the edition of a game with none
static_assert(std::size(FILTER_KEYS) == std::size_t(front_filter::COUNT));
static_assert(std::size(ROMS_VALUES) == std::size_t(front_roms::COUNT));
static_assert(std::size(KIND_VALUES) == std::size_t(front_kind::COUNT));

// the companies in "Rare / Nintendo (Midway license)", one at a time
template <typename T>
void each_maker(std::string_view makers, T &&handle)
{
	std::string_view::size_type const note = makers.find(" (");
	if (note && (note != std::string_view::npos))
		makers = makers.substr(0, note);
	while (!makers.empty())
	{
		std::string_view::size_type const slash = makers.find(" / ");
		handle(makers.substr(0, slash));
		makers = (slash == std::string_view::npos) ? std::string_view() : makers.substr(slash + 3);
	}
}

// what a game has for a filter; makers and regions can be more than one
template <typename T>
void each_value(front_game const &game, front_filter which, T &&handle)
{
	switch (which)
	{
	case front_filter::ROMS:    handle(std::string_view(ROMS_VALUES[unsigned(game.roms)])); break;
	case front_filter::KIND:    handle(std::string_view(KIND_VALUES[unsigned(game.kind)])); break;
	case front_filter::SYSTEM:  handle(std::string_view(game.system)); break;
	case front_filter::MAKER:   each_maker(game.maker, handle); break;
	case front_filter::YEAR:    handle(std::string_view(game.year)); break;
	case front_filter::WORKING: handle(std::string_view(FLAG_VALUES[game.working])); break;
	case front_filter::CLONE:   handle(std::string_view(FLAG_VALUES[game.clone])); break;
	case front_filter::SCREEN:  handle(std::string_view(FLAG_VALUES[game.vertical])); break;
	case front_filter::DISK:    handle(std::string_view(FLAG_VALUES[game.disk])); break;
	case front_filter::SAVES:   handle(std::string_view(FLAG_VALUES[game.saves])); break;
	case front_filter::FAVOURITE: handle(std::string_view(FLAG_VALUES[game.favourite])); break;
	case front_filter::REGION:
		for (std::string_view regions = game.region; !regions.empty(); )
		{
			std::string_view::size_type const comma = regions.find(", ");
			handle(regions.substr(0, comma));
			regions = (comma == std::string_view::npos) ? std::string_view() : regions.substr(comma + 2);
		}
		break;
	case front_filter::EDITION: handle(game.edition.empty() ? std::string_view(SOLD) : std::string_view(game.edition)); break;
	case front_filter::EMULATOR: handle(std::string_view(game.emulator)); break;
	case front_filter::PLACE:   handle(std::string_view(game.place)); break;
	case front_filter::COUNT:   break;
	}
}

// filters whose values are found in the games rather than known beforehand
bool open_ended(front_filter which)
{
	switch (which)
	{
	case front_filter::SYSTEM:
	case front_filter::MAKER:
	case front_filter::YEAR:
	case front_filter::REGION:
	case front_filter::EDITION:
	case front_filter::EMULATOR:
	case front_filter::PLACE:
		return true;
	default:
		return false;
	}
}

std::vector<std::string> fixed_values(front_filter which)
{
	if (which == front_filter::ROMS)
		return { std::begin(ROMS_VALUES), std::end(ROMS_VALUES) };
	if (which == front_filter::KIND)
		return { std::begin(KIND_VALUES), std::end(KIND_VALUES) };
	// the one most looked for comes first
	bool const yes_first = (which == front_filter::WORKING) || (which == front_filter::DISK) || (which == front_filter::SAVES) || (which == front_filter::FAVOURITE);
	return { FLAG_VALUES[yes_first], FLAG_VALUES[!yes_first] };
}

char list_letter(std::string const &text)
{
	unsigned char const ch = text.empty() ? 0 : text[0];
	return std::isalpha(ch) ? char(std::toupper(ch)) : '#';
}

// where the next letter of a list starts, or this one or the one before it
template <typename T>
int next_letter(int index, int count, int direction, T &&letter)
{
	if (direction > 0)
	{
		char const from = letter(index);
		while ((index < count - 1) && (letter(index) == from))
			index++;
	}
	else
	{
		if ((index > 0) && (letter(index - 1) != letter(index)))
			index--;
		while ((index > 0) && (letter(index - 1) == letter(index)))
			index--;
	}
	return index;
}

} // anonymous namespace


bool front_ui::has_filter(front_filter which) const
{
	return std::find(m_style.filters.begin(), m_style.filters.end(), which) != m_style.filters.end();
}


// the games that can be played, whatever they are
void front_ui::reset_filters()
{
	m_filters = { };
	if (has_filter(front_filter::ROMS))
		m_filters[unsigned(front_filter::ROMS)] = ROMS_VALUES[0];
}


bool front_ui::passes(front_game const &game, front_filter except) const
{
	for (front_filter const which : m_style.filters)
	{
		std::string const &wanted = m_filters[unsigned(which)];
		if (wanted.empty() || (which == except))
			continue;
		bool found = false;
		each_value(game, which, [&found, &wanted] (std::string_view value) { found = found || (value == wanted); });
		if (!found)
			return false;
	}
	return true;
}


std::string front_ui::choice_label(front_filter which, std::string const &value) const
{
	unsigned const row = unsigned(which);
	if (value.empty())
		return m_words_now->any[row];
	if ((which == front_filter::EDITION) && (value == SOLD))
		return m_words_now->sold;
	if (open_ended(which))
		return value;
	if (which == front_filter::ROMS)
		return m_words_now->roms[std::find(std::begin(ROMS_VALUES), std::end(ROMS_VALUES), value) - std::begin(ROMS_VALUES)];
	if (which == front_filter::KIND)
		return m_words_now->kinds[std::find(std::begin(KIND_VALUES), std::end(KIND_VALUES), value) - std::begin(KIND_VALUES)];
	unsigned const flag = value == FLAG_VALUES[1];
	switch (which)
	{
	case front_filter::WORKING: return m_words_now->working_is[flag];
	case front_filter::CLONE:   return m_words_now->clone_is[flag];
	case front_filter::SCREEN:  return m_words_now->vertical_is[flag];
	case front_filter::DISK:    return m_words_now->disk_is[flag];
	case front_filter::FAVOURITE: return m_words_now->favourite_is[flag];
	default:                    return m_words_now->saves_is[flag];
	}
}


// what a filter can be set to, with the others as they are: values no game
// has are left out when there are many, so that the lists stay short
std::vector<front_ui::choice> front_ui::choices(front_filter which) const
{
	std::map<std::string, unsigned, std::less<> > counts;
	unsigned total = 0;
	for (front_game const &game : m_games)
	{
		if (!passes(game, which))
			continue;
		total++;
		each_value(
				game,
				which,
				[&counts] (std::string_view value)
				{
					if (value.empty())
						return;
					auto const found = counts.find(value);
					if (found != counts.end())
						found->second++;
					else
						counts.emplace(value, 1);
				});
	}

	std::vector<choice> result{ { "", choice_label(which, ""), total } };
	std::string const &current = m_filters[unsigned(which)];
	if (open_ended(which))
	{
		if (!current.empty())
			counts.try_emplace(current, 0);
		for (auto const &[value, count] : counts)
			result.push_back({ value, choice_label(which, value), count });
		std::stable_sort(
				result.begin() + 1,
				result.end(),
				[] (choice const &a, choice const &b) { return upper(a.label) < upper(b.label); });
	}
	else
	{
		for (std::string const &value : fixed_values(which))
		{
			auto const found = counts.find(value);
			result.push_back({ value, choice_label(which, value), (found != counts.end()) ? found->second : 0 });
		}
	}
	return result;
}


void front_ui::set_filter(front_filter which, std::string const &value)
{
	m_filters[unsigned(which)] = value;
	refilter();
}


bool front_ui::default_filters() const
{
	for (front_filter const which : m_style.filters)
		if (m_filters[unsigned(which)] != ((which == front_filter::ROMS) ? ROMS_VALUES[0] : ""))
			return false;
	return true;
}


std::string front_ui::filters() const
{
	std::string text;
	for (front_filter const which : m_style.filters)
		text.append(FILTER_KEYS[unsigned(which)]).append("=").append(m_filters[unsigned(which)]).append("\n");
	return text;
}


void front_ui::set_filters(std::string_view text)
{
	while (!text.empty())
	{
		std::string_view::size_type const end = text.find('\n');
		std::string_view line = text.substr(0, end);
		text = (end == std::string_view::npos) ? std::string_view() : text.substr(end + 1);
		if (!line.empty() && (line.back() == '\r'))
			line.remove_suffix(1);
		std::string_view::size_type const equals = line.find('=');
		if (equals == std::string_view::npos)
			continue;
		std::string const value(line.substr(equals + 1));
		for (unsigned i = 0; i < m_filters.size(); i++)
		{
			if ((line.substr(0, equals) != FILTER_KEYS[i]) || !has_filter(front_filter(i)))
				continue;
			std::vector<std::string> const known = open_ended(front_filter(i)) ? std::vector<std::string>{ value } : fixed_values(front_filter(i));
			if (value.empty() || (std::find(known.begin(), known.end(), value) != known.end()))
				m_filters[i] = value;
		}
	}
	refilter();
}


//============================================================
//  state
//============================================================

front_ui::front_ui(front_cards &cards, bool italian)
	: m_cards(cards)
	, m_words_now(&words::pick(italian))
{
	reset_filters();
}


void front_ui::set_style(front_style style)
{
	m_style = std::move(style);
	m_query.clear();
	m_mode = mode::LIST;
	m_shot = 0;
	m_filter_row = 0;
	m_games.clear();
	m_keys.clear();
	reset_filters();
	filter();
}


void front_ui::set_italian(bool italian)
{
	m_words_now = &words::pick(italian);
}


void front_ui::set_scene(std::shared_ptr<front_image const> scene)
{
	m_style.scene = std::move(scene);
}


void front_ui::set_games(std::vector<front_game> games, std::vector<std::string> folders)
{
	set_list(arrange(std::move(games), m_style.in_order), std::move(folders));
}


front_ui::game_list front_ui::arrange(std::vector<front_game> games, bool in_order)
{
	std::vector<std::pair<key_text, unsigned> > order;
	order.reserve(games.size());
	for (unsigned i = 0; i < games.size(); i++)
		order.emplace_back(key_text{ upper(games[i].rom), upper(games[i].title) }, i);
	if (!in_order)
		std::stable_sort(order.begin(), order.end(), [] (auto const &a, auto const &b) { return a.first.title < b.first.title; });
	game_list result;
	result.games.reserve(games.size());
	result.keys.reserve(games.size());
	for (auto &[key, index] : order)
	{
		result.any_present = result.any_present || (games[index].roms == front_roms::PRESENT);
		result.keys.push_back(std::move(key));
		result.games.push_back(std::move(games[index]));
	}
	return result;
}


void front_ui::set_list(game_list list, std::vector<std::string> folders)
{
	std::string const keep = selected() ? selected()->key() : std::string();
	m_folders = std::move(folders);
	m_games = std::move(list.games);
	m_keys = std::move(list.keys);
	m_any_present = list.any_present;
	filter();
	select_game(keep);
}


front_ui::game_list front_ui::take_games()
{
	game_list result{ std::move(m_games), std::move(m_keys), m_any_present };
	m_games.clear();
	m_keys.clear();
	m_visible.clear();
	m_any_present = false;
	return result;
}


bool front_ui::select_game(std::string const &key)
{
	for (std::size_t i = 0; i < m_visible.size(); i++)
	{
		if (m_games[m_visible[i]].key() == key)
		{
			select(int(i));
			m_scroll = float(m_top);
			m_bar = float(m_selected);
			return true;
		}
	}
	return false;
}


void front_ui::set_favourite(std::string const &key, bool favourite)
{
	for (front_game &game : m_games)
		if (game.key() == key)
			game.favourite = favourite;
	refilter();
}


void front_ui::open_search()
{
	m_mode = mode::SEARCH;
	m_key_row = 1;
	m_key_column = 0;
}


void front_ui::show_message(std::string title, std::string text)
{
	m_message_title = std::move(title);
	m_message = std::move(text);
	m_mode = mode::MESSAGE;
}


front_game const *front_ui::selected() const
{
	return m_visible.empty() ? nullptr : &m_games[m_visible[m_selected]];
}


// the pictures the selected game can have
std::vector<front_shot> const &front_ui::shots() const
{
	front_game const *const game = selected();
	return (game && !game->rom.empty() && !m_style.set_shots.empty()) ? m_style.set_shots : m_style.shots;
}


// a filter can put another kind of game under the selection
unsigned front_ui::shot_index() const
{
	return (m_shot < shots().size()) ? m_shot : 0;
}


void front_ui::select(int index)
{
	index = std::clamp(index, 0, std::max(int(m_visible.size()) - 1, 0));
	if (index != m_selected)
	{
		m_selected = index;
		m_selected_at = m_now;
		m_shot = 0;
		m_turned = false;
	}
	m_top = std::clamp(m_top, m_selected - ROWS + 1, m_selected);
	m_top = std::clamp(m_top, 0, std::max(int(m_visible.size()) - ROWS, 0));
}


// best matches first: the exact ROM name, ROM names and then titles that start
// with the text, words of a title that do, anything that contains it
void front_ui::filter()
{
	std::string const query = upper(m_query);
	std::vector<std::pair<int, unsigned> > ranked;
	m_filtered_out = 0;
	for (unsigned i = 0; i < m_games.size(); i++)
	{
		int rank = 0;
		if (!query.empty())
		{
			std::string const &rom = m_keys[i].rom, &title = m_keys[i].title;
			std::size_t const in_rom = rom.find(query), in_title = title.find(query);
			if (rom == query)
				rank = 0;
			else if (!in_rom)
				rank = 1;
			else if (!in_title)
				rank = 2;
			else if (title.find(' ' + query) != std::string::npos)
				rank = 3;
			else if ((in_rom != std::string::npos) || (in_title != std::string::npos))
				rank = 4;
			else
				continue;
		}
		if (passes(m_games[i]))
			ranked.emplace_back(rank, i);
		else
			m_filtered_out++;
	}
	std::stable_sort(ranked.begin(), ranked.end(), [] (auto const &a, auto const &b) { return a.first < b.first; });

	m_visible.clear();
	for (auto const &entry : ranked)
		m_visible.push_back(entry.second);
	m_selected = -1;
	m_top = 0;
	select(0);
	m_scroll = m_bar = 0;
}


void front_ui::refilter()
{
	std::string const keep = selected() ? selected()->key() : std::string();
	int const place = m_selected;
	filter();
	if (!select_game(keep) && m_style.inside)
		select(place);                  // it has just left the list: what follows it
}


void front_ui::jump_letter(int direction)
{
	if (m_visible.empty())
		return;
	int const index = next_letter(m_selected, int(m_visible.size()), direction, [this] (int index) { return list_letter(m_games[m_visible[index]].title); });
	m_top = index;                      // with what follows it in sight
	select(index);
}


//============================================================
//  input
//============================================================

unsigned front_ui::key_presses(unsigned held, std::uint64_t now)
{
	unsigned pressed = held & ~m_held;
	if (pressed)
	{
		m_repeat_at = now + REPEAT_DELAY;
	}
	else if ((held & REPEAT_KEYS) && (held == m_held) && (now >= m_repeat_at))
	{
		pressed = held & REPEAT_KEYS;
		m_repeat_at = now + REPEAT_RATE;
	}
	m_held = held;
	return pressed;
}


front_ui::action front_ui::update(unsigned held, std::uint64_t now)
{
	if (!m_now)
		m_selected_at = now;
	m_now = now;

	float const glide = 1.0f - std::exp(-float(std::min<std::uint64_t>(now - m_moved_at, 100)) / 55.0f);
	m_moved_at = now;
	m_scroll += (m_top - m_scroll) * glide;
	m_bar += (m_selected - m_bar) * glide;

	unsigned const pressed = key_presses(held, now);
	action result = action::NONE;
	switch (m_mode)
	{
	case mode::LIST:
		update_list(pressed, result);
		break;
	case mode::SEARCH:
		update_search(pressed);
		break;
	case mode::FILTERS:
		update_filters(pressed);
		break;
	case mode::CHOICES:
		update_choices(pressed);
		break;
	case mode::SETTINGS:
		update_settings(pressed);
		break;
	case mode::CONFIRM_LAUNCH:
		if (pressed & CROSS)
			result = action::LAUNCH;
		if (pressed & (CROSS | CIRCLE))
			m_mode = mode::LIST;
		break;
	case mode::CONFIRM_EXIT:
		if (pressed & CROSS)
			result = action::EXIT;
		if (pressed & (CROSS | CIRCLE))
			m_mode = mode::LIST;
		break;
	case mode::MESSAGE:
		if (pressed & (CROSS | CIRCLE | SQUARE | TRIANGLE))
			m_mode = mode::LIST;
		break;
	}
	return result;
}


void front_ui::update_list(unsigned pressed, action &result)
{
	int const count = int(m_visible.size());
	if ((pressed & UP) && count)
		select(m_selected ? (m_selected - 1) : (count - 1));
	if ((pressed & DOWN) && count)
		select((m_selected < count - 1) ? (m_selected + 1) : 0);
	if (pressed & L1)
		select(m_selected - ROWS);
	if (pressed & R1)
		select(m_selected + ROWS);
	if (pressed & L2)
		jump_letter(-1);
	if (pressed & R2)
		jump_letter(1);

	if ((pressed & SQUARE) && !staged())
		m_shot = (shot_index() + 1) % unsigned(shots().size());
	else if ((pressed & SQUARE) && can_turn())
		m_turned = !m_turned;
	if ((pressed & TRIANGLE) && !m_games.empty())
		open_search();
	if (pressed & CIRCLE)
	{
		if (!m_query.empty())
		{
			m_query.clear();
			refilter();
		}
		else if (m_style.inside)
			result = action::BACK;
		else
			m_mode = mode::CONFIRM_EXIT;
	}
	if ((pressed & CROSS) && count)
	{
		if (selected()->roms == front_roms::MISSING)
			m_mode = mode::CONFIRM_LAUNCH;
		else
			result = action::LAUNCH;
	}
	else if ((pressed & OPTIONS) && m_style.inside)
		result = count ? action::FAVOURITE : action::NONE;
	else if (pressed & OPTIONS)
		result = action::MAME_MENU;
	else if ((pressed & LEFT) && !(m_held & (UP | DOWN)) && !m_games.empty())
	{
		// a stick leaning while it scrolls is not a request for the panel, and
		// one still held afterwards must not change the first filter
		m_mode = mode::FILTERS;
		m_panel_at = m_now;
		m_repeat_at = ~std::uint64_t(0);
	}
	else if ((pressed & RIGHT) && !(m_held & (UP | DOWN)) && !m_settings.empty())
	{
		m_mode = mode::SETTINGS;
		m_panel_at = m_now;
		m_repeat_at = ~std::uint64_t(0);
	}
}


void front_ui::update_settings(unsigned pressed)
{
	unsigned const rows = unsigned(m_settings.size());
	if (pressed & UP)
		m_setting_row = (m_setting_row + rows - 1) % rows;
	if (pressed & DOWN)
		m_setting_row = (m_setting_row + 1) % rows;

	front_setting &setting = m_settings[m_setting_row];
	unsigned const count = unsigned(setting.values.size());
	if (pressed & LEFT)
		setting.value = (setting.value + count - 1) % count;
	if (pressed & (RIGHT | CROSS))
		setting.value = (setting.value + 1) % count;
	if (pressed & (CIRCLE | OPTIONS))
		m_mode = mode::LIST;
}


void front_ui::update_filters(unsigned pressed)
{
	unsigned const rows = unsigned(m_style.filters.size());
	if (pressed & UP)
		m_filter_row = (m_filter_row + rows - 1) % rows;
	if (pressed & DOWN)
		m_filter_row = (m_filter_row + 1) % rows;

	if (pressed & (LEFT | RIGHT | CROSS))
	{
		std::vector<choice> found = choices(filter_row());
		std::string const &current = m_filters[unsigned(filter_row())];
		int const count = int(found.size());
		int index = 0;
		while ((index < count - 1) && (found[index].value != current))
			index++;
		if (pressed & CROSS)
		{
			m_choices = std::move(found);
			m_choice = 0;
			m_choice_top = 0;
			select_choice(index);
			m_mode = mode::CHOICES;
			return;
		}
		set_filter(filter_row(), found[(index + ((pressed & LEFT) ? (count - 1) : 1)) % count].value);
	}
	if (pressed & SQUARE)
	{
		reset_filters();
		refilter();
	}
	if (pressed & (CIRCLE | OPTIONS))
		m_mode = mode::LIST;
}


void front_ui::select_choice(int index)
{
	int const count = int(m_choices.size());
	m_choice = std::clamp(index, 0, std::max(count - 1, 0));
	m_choice_top = std::clamp(m_choice_top, m_choice - CHOICE_ROWS + 1, m_choice);
	m_choice_top = std::clamp(m_choice_top, 0, std::max(count - CHOICE_ROWS, 0));
}


void front_ui::update_choices(unsigned pressed)
{
	int const count = int(m_choices.size());
	if (pressed & UP)
		select_choice(m_choice ? (m_choice - 1) : (count - 1));
	if (pressed & DOWN)
		select_choice((m_choice < count - 1) ? (m_choice + 1) : 0);
	if (pressed & (L1 | LEFT))
		select_choice(m_choice - CHOICE_ROWS);
	if (pressed & (R1 | RIGHT))
		select_choice(m_choice + CHOICE_ROWS);
	if (pressed & (L2 | R2))
	{
		// "All" comes before every letter
		auto const letter = [this] (int index) { return index ? list_letter(m_choices[index].label) : '\0'; };
		int const index = next_letter(m_choice, count, (pressed & R2) ? 1 : -1, letter);
		m_choice_top = index;
		select_choice(index);
	}
	if (pressed & CROSS)
		set_filter(filter_row(), m_choices[m_choice].value);
	if (pressed & (CROSS | CIRCLE | OPTIONS))
		m_mode = mode::FILTERS;
}


void front_ui::update_search(unsigned pressed)
{
	if (pressed & UP)
		m_key_row = (m_key_row + KEY_ROW_COUNT - 1) % KEY_ROW_COUNT;
	if (pressed & DOWN)
		m_key_row = (m_key_row + 1) % KEY_ROW_COUNT;

	// the bottom row is three wide keys: columns 0-3, 4-6 and 7-9
	bool const wide = m_key_row == KEY_ROW_COUNT - 1;
	int const zone = (m_key_column < 4) ? 0 : (m_key_column < 7) ? 1 : 2;
	static constexpr int ZONE_COLUMN[] = { 1, 5, 8 };
	if (pressed & LEFT)
		m_key_column = wide ? ZONE_COLUMN[(zone + 2) % 3] : ((m_key_column + KEY_COLUMNS - 1) % KEY_COLUMNS);
	if (pressed & RIGHT)
		m_key_column = wide ? ZONE_COLUMN[(zone + 1) % 3] : ((m_key_column + 1) % KEY_COLUMNS);

	char typed = 0;
	bool erase = pressed & SQUARE;
	bool done = pressed & (CIRCLE | TRIANGLE | OPTIONS);
	if (pressed & CROSS)
	{
		if (!wide)
			typed = KEY_ROWS[m_key_row][m_key_column];
		else if (!zone)
			typed = ' ';
		else if (zone == 1)
			erase = true;
		else
			done = true;
	}

	if (typed && (m_query.size() < 24))
	{
		m_query.push_back(typed);
		filter();                       // the best match is selected
	}
	if (erase && !m_query.empty())
	{
		m_query.pop_back();
		filter();
	}
	if (done)
	{
		m_mode = mode::LIST;
		if (m_query.find_first_not_of(' ') == std::string::npos)
		{
			m_query.clear();
			filter();
		}
	}
}


//============================================================
//  backdrop
//============================================================

namespace {

constexpr int SMALL_W = 64, SMALL_H = 36;

struct color3 { float r, g, b; };

// the picture's most present lively colour, bright enough to write on
std::uint32_t pick_accent(front_image const &image, std::uint32_t fallback)
{
	float weight[24] = { }, hues[24] = { };
	std::size_t const step = std::max<std::size_t>(image.pixels.size() / 20000, 1);
	for (std::size_t i = 0; i < image.pixels.size(); i += step)
	{
		std::uint32_t const pixel = image.pixels[i];
		float const r = pixel & 0xff, g = (pixel >> 8) & 0xff, b = (pixel >> 16) & 0xff;
		float const high = std::max({ r, g, b }), range = high - std::min({ r, g, b });
		if ((high < 70) || (range < 0.35f * high))
			continue;
		float hue = (high == r) ? ((g - b) / range) : (high == g) ? (2.0f + (b - r) / range) : (4.0f + (r - g) / range);
		hue = std::fmod(hue + 6.0f, 6.0f) / 6.0f;
		int const bin = std::min(int(hue * 24), 23);
		float const amount = (range / 255.0f) * (high / 255.0f);
		weight[bin] += amount;
		hues[bin] += amount * hue;
	}
	int const best = int(std::max_element(std::begin(weight), std::end(weight)) - std::begin(weight));
	return (weight[best] > 20.0f) ? from_hue(hues[best] / weight[best], 0.58f, 1.0f) : fallback;
}

// the picture as a CRT shows it: scan lines, darker towards the edges
std::shared_ptr<front_image const> make_tube(front_image const &image, int line)
{
	auto result = std::make_shared<front_image>(image);
	std::vector<float> across(image.width);
	for (int x = 0; x < image.width; x++)
		across[x] = std::pow(std::abs(2.0f * x / image.width - 1.0f), 4.0f) * 0.28f;
	for (int y = 0; y < image.height; y++)
	{
		float const down = 1.0f - std::pow(std::abs(2.0f * y / image.height - 1.0f), 4.0f) * 0.28f;
		float const scan = (skin.scan_lines && ((y % line) == line - 1)) ? 176.0f : 256.0f;
		std::uint32_t *const pixels = &result->pixels[std::size_t(y) * image.width];
		for (int x = 0; x < image.width; x++)
			pixels[x] = mix(0xff000000U, pixels[x], unsigned(scan * (down - across[x])));
	}
	return result;
}

// the picture shrunk to a few cells and smoothed: only its light is left
std::vector<color3> make_light(front_image const &image)
{
	std::vector<color3> cells(std::size_t(SMALL_W) * SMALL_H);
	for (int y = 0; y < SMALL_H; y++)
		for (int x = 0; x < SMALL_W; x++)
		{
			int const x0 = x * image.width / SMALL_W, x1 = std::max((x + 1) * image.width / SMALL_W, x0 + 1);
			int const y0 = y * image.height / SMALL_H, y1 = std::max((y + 1) * image.height / SMALL_H, y0 + 1);
			color3 sum{ 0, 0, 0 };
			for (int py = y0; py < y1; py++)
				for (int px = x0; px < x1; px++)
				{
					std::uint32_t const pixel = image.pixels[std::size_t(std::min(py, image.height - 1)) * image.width + std::min(px, image.width - 1)];
					sum.r += pixel & 0xff;
					sum.g += (pixel >> 8) & 0xff;
					sum.b += (pixel >> 16) & 0xff;
				}
			float const count = float((x1 - x0) * (y1 - y0));
			cells[std::size_t(y) * SMALL_W + x] = { sum.r / count, sum.g / count, sum.b / count };
		}

	for (int pass = 0; pass < 6; pass++)
	{
		bool const across = !(pass % 2);
		std::vector<color3> const from = cells;
		for (int y = 0; y < SMALL_H; y++)
			for (int x = 0; x < SMALL_W; x++)
			{
				color3 sum{ 0, 0, 0 };
				for (int o = -4; o <= 4; o++)
				{
					int const sx = std::clamp(across ? (x + o) : x, 0, SMALL_W - 1), sy = std::clamp(across ? y : (y + o), 0, SMALL_H - 1);
					color3 const &c = from[std::size_t(sy) * SMALL_W + sx];
					sum.r += c.r;
					sum.g += c.g;
					sum.b += c.b;
				}
				cells[std::size_t(y) * SMALL_W + x] = { sum.r / 9, sum.g / 9, sum.b / 9 };
			}
	}
	return cells;
}

// without a picture: a slow wash of the accent colour
std::vector<color3> make_wash(std::uint32_t accent)
{
	std::vector<color3> cells(std::size_t(SMALL_W) * SMALL_H);
	for (int y = 0; y < SMALL_H; y++)
		for (int x = 0; x < SMALL_W; x++)
		{
			float const dx = (x - SMALL_W * 0.72f) / SMALL_W, dy = (y - SMALL_H * 0.35f) / SMALL_H;
			float const light = 0.55f * std::exp(-(dx * dx * 5 + dy * dy * 3)) + 0.06f;
			cells[std::size_t(y) * SMALL_W + x] = { (accent & 0xff) * light, ((accent >> 8) & 0xff) * light, ((accent >> 16) & 0xff) * light };
		}
	return cells;
}

void paint_backdrop(std::vector<std::uint32_t> &out, int width, int height, std::vector<color3> const &light, int top, int bottom)
{
	static constexpr float DITHER[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
	int const line = std::max(height / 270, 2);

	std::vector<int> column(width);
	std::vector<float> part(width), side(width);
	for (int x = 0; x < width; x++)
	{
		float const u = std::clamp((x + 0.5f) * SMALL_W / width - 0.5f, 0.0f, SMALL_W - 1.001f);
		column[x] = int(u);
		part[x] = u - int(u);
		// the list side is darker, so that white text always reads
		side[x] = std::min(0.55f + 0.6f * float(x) / width, 1.0f);
	}
	color3 cells[SMALL_W];
	for (int y = top; y < bottom; y++)
	{
		float const v = std::clamp((y + 0.5f) * SMALL_H / height - 0.5f, 0.0f, SMALL_H - 1.001f);
		color3 const *const above = &light[std::size_t(int(v)) * SMALL_W], *const below = above + SMALL_W;
		float const fy = v - int(v), down = float(y) / height;
		// dark under the footer, and a hint of scan lines everywhere
		float const level = (0.42f - 0.22f * down * down) * ((skin.scan_lines && ((y % line) == line - 1)) ? 0.86f : 1.0f);
		for (int c = 0; c < SMALL_W; c++)
			cells[c] = {
					(above[c].r + (below[c].r - above[c].r) * fy) * level,
					(above[c].g + (below[c].g - above[c].g) * fy) * level,
					(above[c].b + (below[c].b - above[c].b) * fy) * level };
		std::uint32_t *const pixels = &out[std::size_t(y) * width];
		for (int x = 0; x < width; x++)
		{
			color3 const &a = cells[column[x]], &b = cells[column[x] + 1];
			float const noise = DITHER[y & 3][x & 3] / 16.0f;
			std::uint32_t const red = std::uint32_t((a.r + (b.r - a.r) * part[x]) * side[x] + 10 + noise);
			std::uint32_t const green = std::uint32_t((a.g + (b.g - a.g) * part[x]) * side[x] + 9 + noise);
			std::uint32_t const blue = std::uint32_t((a.b + (b.b - a.b) * part[x]) * side[x] + 18 + noise);
			pixels[x] = 0xff000000U | (blue << 16) | (green << 8) | red;
		}
	}
}

} // anonymous namespace


// calls [work] for all the rows, in bands if there are threads for them
void front_ui::share(int height, std::function<void (int top, int bottom)> const &work) const
{
	constexpr int ROWS = 48;
	if (m_pool)
		m_pool->run(unsigned(height + ROWS - 1) / ROWS, [height, &work] (unsigned band, unsigned) { work(int(band) * ROWS, std::min(int(band + 1) * ROWS, height)); });
	else
		work(0, height);
}


// the scene, darker where there is something to read
void front_ui::paint_scene(int width, int height)
{
	front_image const &scene = *m_style.scene;
	m_backdrop.resize(std::size_t(width) * height);
	std::uint32_t const under = (skin.shade == rgb(0)) ? rgb(0x0a0a10) : skin.shade;
	std::vector<unsigned> level(width);
	std::vector<int> column(width);
	for (int x = 0; x < width; x++)
	{
		float const across = float(x) / width;
		level[x] = unsigned(256 * std::clamp(0.24f + 0.42f * across, 0.0f, 1.0f));
		column[x] = x * scene.width / width;
	}
	for (int y = 0; y < height; y++)
	{
		std::uint32_t const *const from = &scene.pixels[std::size_t(y * scene.height / height) * scene.width];
		std::uint32_t *const to = &m_backdrop[std::size_t(y) * width];
		float const down = float(y) / height;
		unsigned const low = unsigned(256 * (1.0f - 0.55f * std::clamp((down - 0.86f) / 0.1f, 0.0f, 1.0f)));
		for (int x = 0; x < width; x++)
			to[x] = mix(under, from[column[x]], level[x] * low >> 8);
	}
}


void front_ui::update_backdrop(int width, int height, front_card const &card)
{
	front_game const *const game = selected();
	std::string const rom = game ? game->key() : std::string();
	std::size_t const size = std::size_t(width) * height;

	// while a picture is on its way the old light stays
	bool const ready = card.image && (card.state == front_card::picture::READY);
	bool const fresh = m_backdrop.size() != size;
	bool const new_scene = m_backdrop_scene != m_style.scene;
	if (!fresh && !new_scene && ((game && (card.state == front_card::picture::LOADING)) || ((m_backdrop_image == card.image) && (ready || (m_backdrop_rom == rom)))))
		return;

	std::uint32_t hash = 2166136261U;
	for (char const ch : rom)
		hash = (hash ^ static_cast<unsigned char>(ch)) * 16777619U;
	std::uint32_t const plain = m_style.color ? m_style.color : from_hue(float(hash % 360) / 360.0f, 0.58f, 1.0f);

	// with a scene only the colour follows the game
	bool const repaint = fresh || new_scene || !m_style.scene;
	if (!fresh)
	{
		m_accent_from = accent();
		if (repaint)
			std::swap(m_backdrop_from, m_shown); // draw() makes the other anew
		else
			m_backdrop_from.clear();
		m_backdrop_at = m_now;
	}
	m_accent = skin.accent ? skin.accent : ready ? pick_accent(*card.image, plain) : plain;
	if (repaint && m_style.scene)
		paint_scene(width, height);
	else if (repaint)
	{
		std::vector<color3> const light = ready ? make_light(*card.image) : make_wash(m_accent);
		m_backdrop.resize(size);
		share(height, [&] (int top, int bottom) { paint_backdrop(m_backdrop, width, height, light, top, bottom); });
	}
	m_backdrop_scene = m_style.scene;
	m_backdrop_image = card.image;
	m_backdrop_rom = rom;
	if (fresh)
	{
		m_backdrop_from.clear();
		m_accent_from = m_accent;
	}
}


// everything again: the skin has changed
void front_ui::repaint()
{
	m_backdrop.clear();
	m_tube_source.reset();
}


std::uint32_t front_ui::accent() const
{
	std::uint64_t const age = m_now - m_backdrop_at;
	return (age >= FADE_TIME) ? m_accent : mix(m_accent_from, m_accent, unsigned(age * 256 / FADE_TIME));
}


//============================================================
//  drawing
//============================================================

int front_ui::list_x() const { return staged() ? STAGE_LIST_X : LIST_X; }
int front_ui::list_w() const { return staged() ? STAGE_LIST_W : LIST_W; }
int front_ui::footer_y() const { return staged() ? STAGE_FOOTER_Y : FOOTER_Y; }


void front_ui::draw_header(canvas &out) const
{
	int const LIST_X = list_x(), LIST_W = list_w();
	if (!out.in_sight(0, out.px(CHIPS_Y + 40)))
		return;
	if (staged())
		out.text(face::BOLD, 40, LIST_X - 2, 74, out.fit(face::BOLD, 40, m_style.logo, 900), skin.text);
	else
		draw_logo(out, 96, 74, m_style.logo, 580);

	if (m_games.empty() || (m_mode == mode::FILTERS) || (m_mode == mode::CHOICES))
		return;                         // the panel says it all
	std::uint32_t const color = accent();
	std::string const text = with_dots(unsigned(m_visible.size()), m_words_now->thousands) + ' '
			+ (m_query.empty() ? ((m_visible.size() == 1) ? m_words_now->game : m_words_now->games) : ((m_visible.size() == 1) ? m_words_now->found_one : m_words_now->found));
	float right = staged() ? (out.width() * 1080.0f / out.height() - 96) : (LIST_X + LIST_W - 24);
	right -= out.text_width(face::REGULAR, 28, text);
	out.text(face::REGULAR, 28, right, 74, text, skin.soft);

	// what narrows the list: the search first, then the filters, and how many
	// more there are when they do not fit
	std::vector<std::pair<std::string, bool> > chips;
	if (!m_query.empty())
		chips.emplace_back(m_query, true);
	for (front_filter const which : m_style.filters)
	{
		std::string const &value = m_filters[unsigned(which)];
		if (value.empty())
			continue;
		std::string label = choice_label(which, value);
		// "Needed" says nothing without its filter's name
		if ((which == front_filter::DISK) || (which == front_filter::SAVES))
			label = std::string(m_words_now->facets[unsigned(which)]) + ": " + label;
		chips.emplace_back(std::move(label), false);
	}
	float x = LIST_X;
	float const end = LIST_X + LIST_W;
	for (std::size_t i = 0; i < chips.size(); i++)
	{
		std::string const label = out.fit(face::BOLD, 24, chips[i].first, 330);
		float const w = out.text_width(face::BOLD, 24, label) + 34;
		float const spare = (i + 1 < chips.size()) ? 64 : 0;
		if (x + w + spare > end)
		{
			out.text(face::BOLD, 24, x + 6, CHIPS_Y, "+" + std::to_string(chips.size() - i), skin.soft);
			break;
		}
		if (chips[i].second)
		{
			out.panel(x, CHIPS_Y - 19, w, 38, 19, color, 256);
			out.text(face::BOLD, 24, x + 17, CHIPS_Y, label, skin.ink);
		}
		else
		{
			out.panel(x, CHIPS_Y - 19, w, 38, 19, skin.shade, 90);
			out.outline(x, CHIPS_Y - 19, w, 38, 19, 2, color, 150);
			out.text(face::BOLD, 24, x + 17, CHIPS_Y, label, color);
		}
		x += w + 10;
	}
}


void front_ui::draw_list(canvas &out) const
{
	int const LIST_X = list_x(), LIST_W = list_w();
	if (m_visible.empty() && m_query.empty() && !m_any_present && (m_games.empty() || default_filters()))
	{
		out.text(face::BOLD, 56, 96, 250, m_words_now->no_games, skin.text);
		float y = 330;
		for (std::string const &line : out.wrap(face::REGULAR, 32, m_style.where_to.empty() ? m_words_now->no_games_text : m_style.where_to, 780, 3))
		{
			out.text(face::REGULAR, 32, 96, y, line, skin.soft);
			y += 44;
		}
		y += 22;
		for (std::string const &folder : m_folders)
		{
			out.panel(96, y - 25, out.text_width(face::REGULAR, 28, folder) + 44, 50, 14, skin.shade, 110);
			out.text(face::REGULAR, 28, 118, y, folder, skin.text);
			y += 62;
		}
		return;
	}
	if (m_visible.empty())
	{
		if (m_query.empty())
		{
			out.text(face::REGULAR, 34, 96, 220, m_words_now->nothing_left, skin.soft);
			return;
		}
		out.text(face::REGULAR, 34, 96, 220, m_words_now->no_match, skin.soft);
		out.text(face::BOLD, 56, 96, 286, out.fit(face::BOLD, 56, m_query, 780), skin.text);
		if (m_filtered_out)
			out.text(face::REGULAR, 34, 96, 352, with_dots(m_filtered_out, m_words_now->thousands) + ' ' + m_words_now->more_outside, accent());
		return;
	}

	if (staged())
	{
		float const h = std::min(int(m_visible.size()), ROWS) * ROW_H + 32;
		out.panel(LIST_X - 18, LIST_Y - 16, LIST_W + 36, h, 30, skin.panel, 212);
		out.outline(LIST_X - 18, LIST_Y - 16, LIST_W + 36, h, 30, 1.5f, skin.text, 32);
	}
	out.clip(LIST_Y - 40, LIST_Y + LIST_H + 40);
	float const bar_y = LIST_Y + (m_bar - m_scroll) * ROW_H;
	std::uint32_t const color = accent();
	if (!staged())
		out.glow(LIST_X, bar_y + 3, LIST_W, ROW_H - 6, 20, 34, color, 90);
	out.panel(LIST_X, bar_y + 3, LIST_W, ROW_H - 6, 20, color, 256);

	int const first = std::max(int(m_scroll) - 1, 0);
	for (int index = first; (index < int(m_visible.size())) && (index < first + ROWS + 3); index++)
	{
		front_game const &game = m_games[m_visible[index]];
		float const middle = LIST_Y + (index - m_scroll + 0.5f) * ROW_H;
		// rows about to leave fade out
		float const inside = std::min(middle - LIST_Y, LIST_Y + LIST_H - middle) / (ROW_H * 0.5f);
		unsigned const alpha = unsigned(256 * std::clamp(inside, 0.0f, 1.0f));
		if (!alpha || !out.in_sight(out.px(middle - ROW_H * 0.5f), out.px(middle + ROW_H * 0.5f) + 1))
			continue;                   // another thread's

		bool const lit = std::abs(index - m_bar) < 0.5f;
		face const weight = lit ? face::BOLD : face::REGULAR;
		std::string const &tag = (staged() && !game.year.empty()) ? game.year : game.tag.empty() ? game.rom : game.tag;
		float const rom_x = LIST_X + LIST_W - 24 - (staged() ? out.text_width(face::REGULAR, 25, tag) : out.dots_width(3, tag));
		float const left = LIST_X + 24, right = rom_x - (game.favourite ? 60 : 26);
		// games that cannot be played are there, but in the shade
		bool const missing = game.roms == front_roms::MISSING;
		std::uint32_t const ink = lit ? skin.ink : (game.working && !missing) ? skin.text : skin.soft;
		unsigned const shade = (missing && !lit) ? (alpha * 150 / 256) : alpha;
		int const width = out.text_width(weight, 34, game.title);
		if (lit && (width > right - left))
		{
			// slide a long title back and forth, resting at both ends
			float const travel = width - (right - left);
			float const period = travel * 2 + 240;
			float step = std::fmod(float(m_now - m_selected_at) * 0.12f, period);
			if (step > period / 2)
				step = period - step;
			out.text(weight, 34, left - std::clamp(step - 60, 0.0f, travel), middle, game.title, ink, shade, left, right);
		}
		else
			out.text(weight, 34, left, middle, out.fit(weight, 34, game.title, int(right - left)), ink, shade);
		if (staged())
			out.text(face::REGULAR, 25, rom_x, middle, tag, lit ? skin.ink : skin.text, (lit ? 215 : 150) * shade / 256);
		else
			out.dots(rom_x, middle, 3, tag, lit ? skin.ink : skin.text, (lit ? 190 : 105) * shade / 256);
		if (game.favourite)
			draw_star(out, rom_x - 40, middle, lit ? skin.ink : skin.star, alpha);
	}
	out.unclip();

	if (m_visible.size() > std::size_t(ROWS))
	{
		float const thumb = std::max(LIST_H * float(ROWS) / m_visible.size(), 60.0f);
		float const place = m_scroll / (m_visible.size() - ROWS);
		float const bar_x = LIST_X + LIST_W + (staged() ? 7 : 14);
		out.panel(bar_x, LIST_Y, 6, LIST_H, 3, skin.text, 26);
		out.panel(bar_x, LIST_Y + (LIST_H - thumb) * std::clamp(place, 0.0f, 1.0f), 6, thumb, 3, skin.text, 150);
	}
}


void front_ui::draw_card(canvas &out, front_card const &card) const
{
	front_game const *const game = selected();
	if (!game)
		return;
	std::uint32_t const color = accent();

	// which picture this is
	char const *const label = m_words_now->shots[unsigned(shot())];
	int const count = int(shots().size());
	out.dots(CARD_X + 4, 104, 3, label, color);
	for (int i = 0; i < count; i++)
	{
		bool const lit = i == int(shot_index());
		out.panel(CARD_X + CARD_W - (count - i) * 24, 97, 14, 14, 3, lit ? color : skin.text, lit ? 256 : 60);
	}

	// the tube takes the picture's shape
	bool const ready = card.image && (card.state == front_card::picture::READY);
	float width = CARD_W, height = SHOT_H;
	int const full_w = out.px(CARD_W), full_h = out.px(SHOT_H);
	int x0 = out.px(CARD_X), y0 = out.px(SHOT_Y);
	if (ready)
	{
		width = CARD_W * float(card.image->width) / full_w;
		height = SHOT_H * float(card.image->height) / full_h;
		x0 += (full_w - card.image->width) / 2;
		y0 += (full_h - card.image->height) / 2;
	}
	float const x = CARD_X + (CARD_W - width) / 2, y = SHOT_Y + (SHOT_H - height) / 2;
	out.glow(x, y, width, height, 26, 70, color, 80);
	out.panel(x - 6, y - 6, width + 12, height + 12, 32, rgb(0x08080c), 256);
	if (ready)
		out.screen(*m_tube, x0, y0, 26);
	else
	{
		// a set waiting for its signal
		out.panel(x, y, width, height, 26, rgb(0x101018), 256);
		int const line = std::max(out.px(4), 2);
		for (int py = out.px(y + 8); py < out.px(y + height - 8); py += line)
			for (int px = out.px(x + 8); skin.scan_lines && (px < out.px(x + width - 8)); px++)
				out.blend(px, py, 0xff000000U, 90);
		std::string const rom = game->rom.empty() ? out.fit_dots(5, upper(game->title), CARD_W - 60) : upper(game->rom);
		int const cell = std::clamp(int(560 / std::max(pixel_width(rom), 1)), 5, 14);
		out.dots(CARD_X + (CARD_W - out.dots_width(cell, rom)) / 2.0f, SHOT_Y + SHOT_H / 2 - 24, cell, rom, color);
		char const *const text = (card.state == front_card::picture::LOADING) ? m_words_now->loading
				: (card.state == front_card::picture::OFFLINE) ? m_words_now->offline : m_words_now->no_picture;
		if ((card.state != front_card::picture::LOADING) || ((m_now / 350) % 2))
			out.dots(CARD_X + (CARD_W - out.dots_width(3, text)) / 2.0f, SHOT_Y + SHOT_H / 2 + 76, 3, text, rgb(0xb9bdd0));
	}
	out.outline(x - 6, y - 6, width + 12, height + 12, 32, 2, skin.text, 46);

	float line_y = SHOT_Y + SHOT_H + 44;
	for (std::string const &line : out.wrap(face::BOLD, 46, game->title, CARD_W, 2))
	{
		out.text(face::BOLD, 46, CARD_X, line_y, line, skin.text);
		line_y += 52;
	}

	// chips, as many as fit on the row
	line_y += 4;
	float chip_x = CARD_X;
	auto const chip =
			[&out, &chip_x, line_y] (std::string const &text, std::uint32_t fill, unsigned alpha, std::uint32_t ink)
			{
				float const room = CARD_X + CARD_W - chip_x - 40;
				if (text.empty() || (room < 90))
					return;
				std::string const words = out.fit(face::REGULAR, 26, text, int(room));
				float const w = out.text_width(face::REGULAR, 26, words) + 36;
				out.panel(chip_x, line_y - 23, w, 46, 23, fill, alpha);
				out.text(face::REGULAR, 26, chip_x + 18, line_y, words, ink);
				chip_x += w + 10;
			};
	if (game->roms == front_roms::MISSING)
		chip(m_words_now->no_rom, skin.star, 256, skin.ink);
	if (!game->working)
		chip(m_words_now->not_working, skin.alarm, 256, skin.ink);
	chip(game->year, skin.text, 36, skin.text);
	chip(out.fit(face::REGULAR, 26, game->maker, 330), skin.text, 36, skin.text);
	// "Taito (others)" would only repeat the maker
	if (has_filter(front_filter::SYSTEM) && !game->system.ends_with(" (altri)") && !game->system.ends_with(" (others)"))
		chip(out.fit(face::REGULAR, 26, game->system, 330), skin.text, 36, skin.text);
	if (!card.players.empty())
		chip(card.players + " " + ((card.players == "1") ? m_words_now->player : m_words_now->players), skin.text, 36, skin.text);
	chip(game->region, skin.text, 36, skin.text);
	chip(game->edition, skin.text, 36, skin.text);
	chip(card.genre, skin.text, 36, skin.text);
	chip(game->place, skin.text, 36, skin.text);
}


// under the game on the stage: what it is, and what stands in its way
void front_ui::draw_caption(canvas &out, front_card const &card) const
{
	front_game const *const game = selected();
	if (!game || !out.in_sight(out.px(700), out.px(1010)))
		return;
	std::string line;
	for (std::string const &part : { game->maker, game->year, card.genre, (has_filter(front_filter::SYSTEM) && !game->system.ends_with(" (altri)") && !game->system.ends_with(" (others)")) ? game->system : std::string(), game->region, game->edition })
		if (!part.empty())
			line.append(line.empty() ? "" : ", ").append(part);
	out.centered(face::BOLD, 52, CAPTION_X + 2, 929, out.fit(face::BOLD, 52, game->title, CAPTION_W), skin.shade, 130);
	out.centered(face::BOLD, 52, CAPTION_X, 926, out.fit(face::BOLD, 52, game->title, CAPTION_W), skin.text);
	out.centered(face::REGULAR, 28, CAPTION_X, 975, out.fit(face::REGULAR, 28, line, CAPTION_W), skin.text, 215);

	std::vector<std::pair<char const *, std::uint32_t> > warnings;
	if (game->roms == front_roms::MISSING)
		warnings.emplace_back(m_words_now->no_rom, skin.star);
	if (!game->working)
		warnings.emplace_back(m_words_now->not_working, skin.alarm);
	float y = 868;
	for (auto const &[words, color] : warnings)
	{
		float const w = out.text_width(face::BOLD, 26, words) + 36;
		out.panel(CAPTION_X - w / 2, y - 23, w, 46, 23, color, 256);
		out.centered(face::BOLD, 26, CAPTION_X, y, words, skin.ink);
		y -= 54;
	}
}


void front_ui::draw_footer(canvas &out) const
{
	int const FOOTER_Y = footer_y();
	if (!out.in_sight(out.px(FOOTER_Y - 45), out.px(FOOTER_Y + 45)))
		return;
	float x = 96;
	auto const words =
			[&out, &x, FOOTER_Y] (char const *text)
			{
				x = out.text(face::REGULAR, 27, x, FOOTER_Y, text, skin.text, 225) + 34;
			};
	auto const hint =
			[&out, &x, &words, FOOTER_Y] (key which, char const *text)
			{
				x = draw_button(out, x, FOOTER_Y, which);
				words(text);
			};
	auto const key =
			[&out, &x, &words, FOOTER_Y] (char const *name, char const *text)
			{
				x = draw_key_name(out, x, FOOTER_Y, name);
				words(text);
			};
	if (m_mode == mode::FILTERS)
	{
		x = draw_arrows(out, x, FOOTER_Y, true, true);
		words(m_words_now->change);
		hint(CROSS, m_words_now->choose);
		hint(SQUARE, m_words_now->reset);
		hint(CIRCLE, m_words_now->close);
		return;
	}
	if (m_mode == mode::SETTINGS)
	{
		x = draw_arrows(out, x, FOOTER_Y, true, true);
		words(m_words_now->change);
		hint(CIRCLE, m_words_now->close);
		return;
	}
	if (m_mode == mode::CHOICES)
	{
		hint(CROSS, m_words_now->choose);
		hint(CIRCLE, m_words_now->back);
		if (m_choices.size() > std::size_t(CHOICE_ROWS))
		{
			key("L1 R1", m_words_now->page);
			key("L2 R2", m_words_now->letter);
		}
		return;
	}
	if (selected())
		hint(CROSS, m_words_now->play);
	if (!m_games.empty())
	{
		x = draw_arrows(out, x, FOOTER_Y, true, false);
		words(m_words_now->filters);
		hint(TRIANGLE, m_words_now->search);
	}
	if (!m_settings.empty())
	{
		x = draw_arrows(out, x, FOOTER_Y, false, true);
		words(m_words_now->settings);
	}
	if (selected() && (!staged() || can_turn()))
		hint(SQUARE, staged() ? m_words_now->turn : m_words_now->picture);
	hint(CIRCLE, !m_query.empty() ? m_words_now->clear : m_style.inside ? m_words_now->systems : m_words_now->quit);
	if (m_visible.size() > std::size_t(ROWS))
		key("L1 R1", m_words_now->page);
	if (!m_style.inside || selected())
		key("OPTIONS", m_style.inside ? m_words_now->favourite : m_words_now->menu);

	if (selected() && !staged() && ((m_now / 600) % 2))
		out.dots(CARD_X + CARD_W - out.dots_width(3, m_words_now->press_start), FOOTER_Y, 3, m_words_now->press_start, skin.star);
}


void front_ui::draw_search(canvas &out) const
{
	static constexpr int x = 460, y = 492, w = 1000, h = 560;
	out.glow(x, y, w, h, 34, 60, 0xff000000U, 180);
	out.panel(x, y, w, h, 34, skin.panel, 256);
	out.outline(x, y, w, h, 34, 2, skin.text, 40);
	std::uint32_t const color = accent();

	static constexpr int inner = x + 36, inner_w = w - 72;
	out.panel(inner, y + 32, inner_w, 72, 20, skin.shade, 150);
	if (m_query.empty())
		out.text(face::REGULAR, 32, inner + 26, y + 68, m_words_now->search_title, skin.soft, 190);
	else
		out.text(face::BOLD, 36, inner + 26, y + 68, m_query, skin.text);
	if ((m_now / 450) % 2)
		out.panel(inner + 26 + (m_query.empty() ? -8 : out.text_width(face::BOLD, 36, m_query) + 6), y + 48, 4, 40, 2, color, 256);

	float const cell_w = inner_w / float(KEY_COLUMNS);
	static constexpr int cell_h = 68, keys_y = y + 122;
	auto const cap =
			[&out, cell_w, color] (int row, int column, int span, std::string_view label, bool lit)
			{
				float const kx = inner + column * cell_w + 5, ky = keys_y + row * cell_h + 5, kw = span * cell_w - 10;
				out.panel(kx, ky, kw, cell_h - 10, 14, lit ? color : skin.text, lit ? 256 : 24);
				out.centered(face::BOLD, 30, kx + kw / 2, ky + (cell_h - 10) / 2.0f, label, lit ? skin.ink : skin.text);
			};
	for (int row = 0; row < KEY_ROW_COUNT - 1; row++)
		for (int column = 0; column < KEY_COLUMNS; column++)
			cap(row, column, 1, std::string_view(&KEY_ROWS[row][column], 1), (row == m_key_row) && (column == m_key_column));
	bool const wide = m_key_row == KEY_ROW_COUNT - 1;
	cap(4, 0, 4, m_words_now->space, wide && (m_key_column < 4));
	cap(4, 4, 3, m_words_now->del, wide && (m_key_column >= 4) && (m_key_column < 7));
	cap(4, 7, 3, m_words_now->done, wide && (m_key_column >= 7));

	float hint_x = inner + 5;
	for (auto const &[which, text] : { std::pair(CROSS, m_words_now->type), std::pair(SQUARE, m_words_now->del), std::pair(CIRCLE, m_words_now->close) })
	{
		hint_x = draw_button(out, hint_x, y + h - 42, which);
		hint_x = out.text(face::REGULAR, 27, hint_x, y + h - 42, text, skin.text, 225) + 34;
	}
}


// what LEFT and RIGHT are for, on the two sides of a value
static void draw_choosers(canvas &out, float left, float right, float middle)
{
	int const dot = std::max(out.px(3), 1);
	for (int column = 0; column < 4; column++)
		for (int at = -column; at <= column; at++)
		{
			out.square(out.px(left) + column * dot, out.px(middle) + at * dot - dot / 2, dot, skin.ink);
			out.square(out.px(right) - column * dot, out.px(middle) + at * dot - dot / 2, dot, skin.ink);
		}
}


void front_ui::draw_filters(canvas &out) const
{
	// slides in from the left
	float const age = std::min(float(m_now - m_panel_at) / 160.0f, 1.0f);
	float const x = PANEL_X - 60 * (1 - age) * (1 - age);
	std::uint32_t const color = accent();
	out.glow(x, PANEL_Y, PANEL_W, PANEL_H, 34, 60, 0xff000000U, 180);
	out.panel(x, PANEL_Y, PANEL_W, PANEL_H, 34, skin.panel, 256);
	out.outline(x, PANEL_Y, PANEL_W, PANEL_H, 34, 2, skin.text, 40);

	bool const picking = m_mode == mode::CHOICES;
	unsigned const row = unsigned(filter_row());
	out.dots(x + 40, PANEL_Y + 54, 4, upper(picking ? m_words_now->facets[row] : m_words_now->filters), color);
	std::string const total = with_dots(unsigned(m_visible.size()), m_words_now->thousands) + ' ' + ((m_visible.size() == 1) ? m_words_now->game : m_words_now->games);
	out.text(face::REGULAR, 28, x + PANEL_W - 40 - out.text_width(face::REGULAR, 28, total), PANEL_Y + 54, total, skin.soft);

	float const inner = x + 24, inner_w = PANEL_W - 48;
	auto const line =
			[&out, color, inner, inner_w] (int index, bool lit, std::string_view left, std::uint32_t left_ink, std::string const &right, std::uint32_t right_ink, unsigned alpha)
			{
				float const top = PANEL_ROWS_Y + index * PANEL_ROW_H, middle = top + PANEL_ROW_H / 2.0f;
				if (lit)
					out.panel(inner, top + 3, inner_w, PANEL_ROW_H - 6, 18, color, 256);
				float const edge = inner + inner_w - 44;
				int const right_w = out.text_width(face::BOLD, 32, right);
				out.text(face::BOLD, 32, edge - right_w, middle, right, lit ? skin.ink : right_ink, alpha);
				out.text(lit ? face::BOLD : face::REGULAR, 32, inner + 20, middle, out.fit(lit ? face::BOLD : face::REGULAR, 32, left, int(edge - right_w - inner - 50)), lit ? skin.ink : left_ink, alpha);
				return std::pair(edge - right_w, middle);
			};

	if (picking)
	{
		for (int i = 0; (i < CHOICE_ROWS) && (m_choice_top + i < int(m_choices.size())); i++)
		{
			choice const &entry = m_choices[m_choice_top + i];
			bool const lit = m_choice_top + i == m_choice, current = entry.value == m_filters[row];
			auto const [start, middle] = line(i, lit, entry.label, current ? color : skin.text, with_dots(entry.count, m_words_now->thousands), skin.soft, (entry.count || lit) ? 256 : 110);
			if (current)
				out.panel(inner + inner_w - 28, middle - 6, 12, 12, 6, lit ? skin.ink : color, 256);
		}
		if (m_choices.size() > std::size_t(CHOICE_ROWS))
		{
			float const height = CHOICE_ROWS * PANEL_ROW_H;
			float const thumb = std::max(height * CHOICE_ROWS / m_choices.size(), 50.0f);
			out.panel(x + PANEL_W - 16, PANEL_ROWS_Y, 6, height, 3, skin.text, 26);
			out.panel(x + PANEL_W - 16, PANEL_ROWS_Y + (height - thumb) * m_choice_top / (m_choices.size() - CHOICE_ROWS), 6, thumb, 3, skin.text, 150);
		}
		return;
	}

	for (unsigned i = 0; i < m_style.filters.size(); i++)
	{
		bool const lit = i == m_filter_row;
		front_filter const which = m_style.filters[i];
		std::string const &wanted = m_filters[unsigned(which)];
		std::string const value = out.fit(face::BOLD, 32, choice_label(which, wanted), 520);
		auto const [start, middle] = line(int(i), lit, m_words_now->facets[unsigned(which)], skin.soft, value, wanted.empty() ? skin.text : color, 256);
		if (lit)
			draw_choosers(out, start - 28, inner + inner_w - 18, middle);
	}
}


void front_ui::draw_settings(canvas &out) const
{
	// slides in from the right
	float const age = std::min(float(m_now - m_panel_at) / 160.0f, 1.0f);
	float const x = SETTINGS_X + 60 * (1 - age) * (1 - age);
	std::uint32_t const color = accent();
	out.glow(x, PANEL_Y, SETTINGS_W, PANEL_H, 34, 60, 0xff000000U, 180);
	out.panel(x, PANEL_Y, SETTINGS_W, PANEL_H, 34, skin.panel, 256);
	out.outline(x, PANEL_Y, SETTINGS_W, PANEL_H, 34, 2, skin.text, 40);
	out.dots(x + 40, PANEL_Y + 54, 4, upper(m_words_now->settings), color);
	if (!m_settings_owner.empty())
		out.text(face::REGULAR, 28, x + SETTINGS_W - 40 - out.text_width(face::REGULAR, 28, m_settings_owner), PANEL_Y + 54, m_settings_owner, skin.soft);

	// what the value does is written at the bottom, for the row one is on
	constexpr int SPACING = 100, NOTES_H = 190;
	float const inner = x + 24, inner_w = SETTINGS_W - 48;
	for (unsigned i = 0; i < m_settings.size(); i++)
	{
		front_setting const &setting = m_settings[i];
		bool const lit = i == m_setting_row;
		float const top = PANEL_ROWS_Y + int(i) * SPACING, middle = top + PANEL_ROW_H / 2.0f;
		if (lit)
			out.panel(inner, top + 3, inner_w, PANEL_ROW_H - 6, 18, color, 256);
		std::string const &value = setting.values[setting.value];
		float const start = inner + inner_w - 44 - out.text_width(face::BOLD, 32, value);
		out.text(face::BOLD, 32, start, middle, value, lit ? skin.ink : color);
		out.text(lit ? face::BOLD : face::REGULAR, 32, inner + 20, middle, setting.name, lit ? skin.ink : skin.soft);
		if (lit)
			draw_choosers(out, start - 28, inner + inner_w - 18, middle);
		if (!lit)
			continue;
		float y = PANEL_Y + PANEL_H - NOTES_H;
		out.panel(inner + 20, y - 40, inner_w - 40, 2, 0, skin.text, 40);
		for (std::string const &line : out.wrap(face::REGULAR, 28, setting.notes[setting.value], int(inner_w - 40), 4))
		{
			out.text(face::REGULAR, 28, inner + 20, y, line, skin.soft);
			y += 40;
		}
	}
}


void front_ui::draw_box(canvas &out, std::string const &title, std::string const &text, std::string const &hint, bool shout) const
{
	front_draw::draw_box(out, title, text, hint, shout, accent());
}


// the colour alone, when what is behind is somebody else's to draw
void front_ui::light_up(front_card const &card)
{
	front_game const *const game = selected();
	std::string const rom = game ? game->key() : std::string();
	bool const ready = card.image && (card.state == front_card::picture::READY);
	if ((game && (card.state == front_card::picture::LOADING)) || ((m_backdrop_image == card.image) && (m_backdrop_rom == rom)))
		return;
	std::uint32_t const plain = m_style.color ? m_style.color : rgb(0x8fb6ff);
	m_accent_from = m_backdrop_at ? accent() : plain;
	m_accent = skin.accent ? skin.accent : ready ? pick_accent(*card.image, plain) : plain;
	m_backdrop_image = card.image;
	m_backdrop_rom = rom;
	m_backdrop_at = m_now;
}


void front_ui::draw(std::uint32_t *frame, int width, int height, bool launching)
{
	canvas const out(frame, width, height);
	front_card card;
	if (selected())
		card = m_cards.get(*selected(), shot(), out.px(CARD_W), out.px(SHOT_H));

	if (staged())
	{
		light_up(card);
		m_style.stage(frame, width, height);
		if (!launching)
			share(height, [&] (int top, int bottom)
					{
						canvas out(frame, width, height);
						out.band(top, bottom);
						paint(out, card, false);
					});
		return;
	}

	update_backdrop(width, height, card);
	if (card.image && (m_tube_source != card.image))
	{
		m_tube = make_tube(*card.image, std::max(out.px(4), 2));
		m_tube_source = card.image;
	}
	std::uint64_t const age = m_now - m_backdrop_at;
	bool const fading = (age < FADE_TIME) && (m_backdrop_from.size() == m_backdrop.size());
	bool const changed = fading || (m_shown_at != m_backdrop_at) || (m_shown.size() != m_backdrop.size());
	unsigned const alpha = unsigned(age * 256 / FADE_TIME);
	m_shown.resize(m_backdrop.size());
	share(height, [&] (int top, int bottom)
			{
				std::size_t const first = std::size_t(top) * width, last = std::size_t(bottom) * width;
				if (fading)
					for (std::size_t i = first; i < last; i++)
						m_shown[i] = mix(m_backdrop_from[i], m_backdrop[i], alpha);
				else if (changed)
					std::copy(&m_backdrop[first], &m_backdrop[0] + last, &m_shown[first]);
				std::copy(&m_shown[first], &m_shown[0] + last, frame + first);

				canvas out(frame, width, height);
				out.band(top, bottom);
				paint(out, card, launching);
			});
	if (!fading)
		m_shown_at = m_backdrop_at;
}


void front_ui::paint(canvas &out, front_card const &card, bool launching) const
{
	draw_header(out);
	draw_list(out);
	if (staged())
	{
		if (m_mode != mode::SEARCH)     // the keyboard is over it
			draw_caption(out, card);
	}
	else
		draw_card(out, card);
	draw_footer(out);

	if (launching && selected())
		draw_box(out, m_words_now->starting, selected()->title, selected()->rom.empty() ? selected()->emulator : selected()->rom, true);
	else if (m_mode == mode::MESSAGE)
		draw_box(out, m_message_title, m_message, m_words_now->ok, false);
	else if (m_mode == mode::CONFIRM_EXIT)
		draw_box(out, m_words_now->quit_title, m_words_now->quit_text, m_words_now->quit_hint, false);
	else if (m_mode == mode::SEARCH)
		draw_search(out);
	else if ((m_mode == mode::FILTERS) || (m_mode == mode::CHOICES))
		draw_filters(out);
	else if (m_mode == mode::SETTINGS)
		draw_settings(out);
	else if ((m_mode == mode::CONFIRM_LAUNCH) && selected())
	{
		std::string const &rom = selected()->rom;
		std::string text(std::strlen(m_words_now->no_rom_text) + rom.size() + 1, '\0');
		text.resize(std::size_t(std::snprintf(text.data(), text.size(), m_words_now->no_rom_text, rom.c_str())));
		for (std::string const &folder : m_folders)
			text.append(folder).append("\n");
		draw_box(out, m_words_now->no_rom_title, text, m_words_now->no_rom_hint, false);
	}
}
