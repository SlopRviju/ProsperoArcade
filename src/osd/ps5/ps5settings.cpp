// license:BSD-3-Clause
//============================================================
//
//  ps5settings.cpp - the video settings
//
//============================================================

#include "ps5settings.h"
#include "ps5ini.h"
#include "ps5ui.h"

#include <iterator>
#include <utility>


namespace {

constexpr char const *RESOLUTION_NAMES[] = { "1080p", "4k" };
constexpr char const *FILTER_NAMES[] = { "sharp", "smooth", "rounded" };
static_assert(std::size(FILTER_NAMES) == std::size_t(ps5_filter::COUNT));
constexpr char const *TUBE_NAMES[] = { "off", "flat", "curved" };
static_assert(std::size(TUBE_NAMES) == std::size_t(ps5_tube::COUNT));

} // anonymous namespace


ps5_video_settings ps5_video_settings::parse(std::string_view resolution, std::string_view filter, std::string_view tube, std::string_view bezel)
{
	ps5_video_settings result;
	result.uhd = resolution.substr(0, 4) != "1080";
	for (unsigned i = 0; i < std::size(FILTER_NAMES); i++)
		if (filter == FILTER_NAMES[i])
			result.filter = ps5_filter(i);
	for (unsigned i = 0; i < std::size(TUBE_NAMES); i++)
		if (tube == TUBE_NAMES[i])
			result.tube = ps5_tube(i);
	result.bezel = bezel == "1";
	return result;
}


char const *ps5_video_settings::resolution_name() const
{
	return RESOLUTION_NAMES[uhd];
}


char const *ps5_video_settings::filter_name() const
{
	return FILTER_NAMES[unsigned(filter)];
}


char const *ps5_video_settings::tube_name() const
{
	return TUBE_NAMES[unsigned(tube)];
}


ps5_video_settings ps5_video_settings::from_ini(std::string_view text)
{
	return parse(ps5_ini_value(text, PS5OPTION_RESOLUTION), ps5_ini_value(text, PS5OPTION_FILTER),
			ps5_ini_value(text, PS5OPTION_TUBE), ps5_ini_value(text, PS5OPTION_BEZEL));
}


std::string ps5_video_settings::change_ini(std::string_view text) const
{
	return ps5_change_ini(text, {
			{ PS5OPTION_RESOLUTION, resolution_name() }, { PS5OPTION_FILTER, filter_name() },
			{ PS5OPTION_TUBE, tube_name() }, { PS5OPTION_BEZEL, bezel_name() } });
}


std::vector<front_setting> ps5_video_settings::panel(bool italian) const
{
	ps5_video_words const &words = ps5_video_words::pick(italian);
	std::vector<front_setting> result(4);
	result[0].name = words.resolution;
	result[0].values.assign(std::begin(words.resolutions), std::end(words.resolutions));
	result[0].notes.assign(std::begin(words.resolution_notes), std::end(words.resolution_notes));
	result[0].value = uhd;
	result[1].name = words.filter;
	result[1].values.assign(std::begin(words.filters), std::end(words.filters));
	result[1].notes.assign(std::begin(words.filter_notes), std::end(words.filter_notes));
	result[1].value = unsigned(filter);
	result[2].name = words.tube;
	result[2].values.assign(std::begin(words.tubes), std::end(words.tubes));
	result[2].notes.assign(std::begin(words.tube_notes), std::end(words.tube_notes));
	result[2].value = unsigned(tube);
	result[3].name = words.bezel;
	result[3].values.assign(std::begin(words.bezels), std::end(words.bezels));
	result[3].notes.assign(std::begin(words.bezel_notes), std::end(words.bezel_notes));
	result[3].value = bezel;
	return result;
}


ps5_video_settings ps5_video_settings::from_panel(std::vector<front_setting> const &panel)
{
	ps5_video_settings result;
	result.uhd = panel[0].value != 0;
	result.filter = ps5_filter(panel[1].value);
	result.tube = ps5_tube(panel[2].value);
	result.bezel = panel[3].value != 0;
	return result;
}


ps5_video_words const &ps5_video_words::pick(bool italian)
{
	static constexpr ps5_video_words ENGLISH = {
			"Resolution", "Game picture",
			{ "1080p", "4K" },
			{ "Draws at 1920 x 1080: the least work for the console.", "Draws at 3840 x 2160, for a sharper picture, menus and artwork." },
			"4K starts the next time you open the app.",
			"The console did not grant 4K: the picture is 1080p.",
			{ "Sharp", "Smooth", "Rounded" },
			{ "Square pixels, all of the same size, as they were drawn.",
				"Blends the pixels into each other (bicubic).",
				"Rounds the stairs on the outlines (Scale2x), then blends. For games drawn by hand; it changes little in 3D ones." },
			"4K is too slow for this game: drawing at 1080p",
			"Arcade screen", "Bezel",
			{ "Off", "Flat CRT", "Curved CRT" },
			{ "The picture as it is, with square corners.",
				"A cabinet's monitor: scan lines, coloured phosphors and round corners.",
				"The same on bent glass, a little darker towards the corners." },
			{ "Off", "On" },
			{ "Black around the picture, which is as big as it can be.",
				"The monitor's frame around a slightly smaller picture, with the game's flyer and cabinet beside it. Your own go in the bezels folder." } };
	static constexpr ps5_video_words ITALIAN = {
			"Risoluzione", "Immagine del gioco",
			{ "1080p", "4K" },
			{ "Disegna a 1920 x 1080: il minor lavoro per la console.", "Disegna a 3840 x 2160: immagine, menu e grafica pi\u00f9 nitidi." },
			"Il 4K parte alla prossima apertura dell'app.",
			"La console non ha concesso il 4K: l'immagine \u00e8 a 1080p.",
			{ "Nitida", "Morbida", "Arrotondata" },
			{ "Pixel quadrati, tutti uguali, come furono disegnati.",
				"Sfuma i pixel l'uno nell'altro (bicubico).",
				"Arrotonda le scalette dei contorni (Scale2x), poi sfuma. Per i giochi disegnati a mano; in quelli 3D cambia poco." },
			"Il 4K \u00e8 troppo lento per questo gioco: disegno a 1080p",
			"Schermo arcade", "Cornice",
			{ "Spento", "CRT piatto", "CRT curvo" },
			{ "L'immagine com'\u00e8, con gli angoli squadrati.",
				"Il monitor di un cabinato: linee di scansione, fosfori colorati e angoli smussati.",
				"Lo stesso su vetro bombato, un po' pi\u00f9 scuro verso gli angoli." },
			{ "No", "S\u00ec" },
			{ "Nero intorno all'immagine, che \u00e8 la pi\u00f9 grande possibile.",
				"La cornice del monitor intorno a un'immagine un po' pi\u00f9 piccola, con volantino e cabinato del gioco ai lati. Le tue vanno nella cartella bezels." } };
	return italian ? ITALIAN : ENGLISH;
}
