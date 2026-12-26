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

} // anonymous namespace


ps5_video_settings ps5_video_settings::parse(std::string_view resolution, std::string_view filter)
{
	ps5_video_settings result;
	result.uhd = resolution.substr(0, 4) != "1080";
	for (unsigned i = 0; i < std::size(FILTER_NAMES); i++)
		if (filter == FILTER_NAMES[i])
			result.filter = ps5_filter(i);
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


ps5_video_settings ps5_video_settings::from_ini(std::string_view text)
{
	return parse(ps5_ini_value(text, PS5OPTION_RESOLUTION), ps5_ini_value(text, PS5OPTION_FILTER));
}


std::string ps5_video_settings::change_ini(std::string_view text) const
{
	return ps5_change_ini(text, { { PS5OPTION_RESOLUTION, resolution_name() }, { PS5OPTION_FILTER, filter_name() } });
}


std::vector<front_setting> ps5_video_settings::panel(bool italian) const
{
	ps5_video_words const &words = ps5_video_words::pick(italian);
	std::vector<front_setting> result(2);
	result[0].name = words.resolution;
	result[0].values.assign(std::begin(words.resolutions), std::end(words.resolutions));
	result[0].notes.assign(std::begin(words.resolution_notes), std::end(words.resolution_notes));
	result[0].value = uhd;
	result[1].name = words.filter;
	result[1].values.assign(std::begin(words.filters), std::end(words.filters));
	result[1].notes.assign(std::begin(words.filter_notes), std::end(words.filter_notes));
	result[1].value = unsigned(filter);
	return result;
}


ps5_video_settings ps5_video_settings::from_panel(std::vector<front_setting> const &panel)
{
	ps5_video_settings result;
	result.uhd = panel[0].value != 0;
	result.filter = ps5_filter(panel[1].value);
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
			"4K is too slow for this game: drawing at 1080p" };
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
			"Il 4K \u00e8 troppo lento per questo gioco: disegno a 1080p" };
	return italian ? ITALIAN : ENGLISH;
}
