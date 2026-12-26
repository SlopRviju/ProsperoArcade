// license:BSD-3-Clause
//============================================================
//
//  ps5ini.h - reads and changes settings in the text of mame.ini
//
//============================================================
#ifndef MAME_OSD_PS5_PS5INI_H
#define MAME_OSD_PS5_PS5INI_H

#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>


using ps5_ini_values = std::vector<std::pair<std::string, std::string> >;

// the last one counts, as for MAME; empty when it is not there
inline std::string ps5_ini_value(std::string_view text, std::string_view wanted)
{
	std::string result;
	while (!text.empty())
	{
		std::string_view::size_type const end = text.find('\n');
		std::string_view line = text.substr(0, end);
		text.remove_prefix((end == std::string_view::npos) ? text.size() : (end + 1));

		line = line.substr(0, line.find('#'));
		std::string_view::size_type const start = line.find_first_not_of(" \t\r");
		if (start == std::string_view::npos)
			continue;
		line = line.substr(start, line.find_last_not_of(" \t\r") + 1 - start);
		std::string_view::size_type const space = line.find_first_of(" \t");
		if ((space == std::string_view::npos) || (line.substr(0, space) != wanted))
			continue;
		line.remove_prefix(line.find_first_not_of(" \t", space));
		if ((line.size() >= 2) && (line.front() == '"') && (line.back() == '"'))
			line = line.substr(1, line.size() - 2);
		result = line;
	}
	return result;
}


// everything else, comments included, stays as it is; settings that are not
// there yet go to the end
inline std::string ps5_change_ini(std::string_view text, ps5_ini_values const &values)
{
	std::string result;
	std::vector<bool> written(values.size(), false);
	auto const write =
			[&result, &values] (std::size_t i)
			{
				result.append(values[i].first);
				result.append(values[i].first.size() < 25 ? 25 - values[i].first.size() : 1, ' ');
				result.append(" ").append(values[i].second).append("\n");
			};

	while (!text.empty())
	{
		std::string_view::size_type const end = text.find('\n');
		std::string_view const line = text.substr(0, end);
		text.remove_prefix((end == std::string_view::npos) ? text.size() : (end + 1));

		std::string_view::size_type const start = line.find_first_not_of(" \t");
		std::string_view const name = (start == std::string_view::npos) ? std::string_view() : line.substr(start, line.find_first_of(" \t\r", start) - start);
		std::size_t which = 0;
		while ((which < values.size()) && (name != values[which].first))
			which++;
		if (which == values.size())
			result.append(line).append("\n");
		else if (!written[which])
		{
			write(which);
			written[which] = true;
		}
	}
	for (std::size_t i = 0; i < values.size(); i++)
		if (!written[i])
			write(i);
	return result;
}

#endif // MAME_OSD_PS5_PS5INI_H
