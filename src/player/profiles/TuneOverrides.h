#pragma once
/*
* This file is part of libUltra64
*
* Copyright 2023-2026 Michael Hartmann
*
* This program is free software; you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation; either version 2 of the License, or
* (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License
* along with this program; if not, write to the Free Software
* Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
*/

#include <cstdint>
#include <string>
#include <vector>

namespace libUltra64::player::profiles
{

// What we know better than the files
class TuneOverrides final
{
public:
	// 0 = leave it as it is
	struct Override final
	{
		std::string	tune;
		uint16_t	startTune = 0;	// counted from 1
		uint8_t		chipModel = 0;	// 1 = 6581, 2 = 8580
		uint8_t		clock = 0;		// 1 = PAL, 2 = NTSC, only counts if the file doesn't know it
	};

	// Returns a description of the first cell that can't be used, empty = none
	[[ nodiscard ]] std::string setOverrides ( const std::string& csvText );

	// By the tune's path in the collection
	[[ nodiscard ]] Override getOverride ( const std::string& path ) const;

	[[ nodiscard ]] const std::vector<Override>& getAllOverrides () const noexcept	{	return entries;	}

private:
	std::vector<Override>	entries;
};
//-----------------------------------------------------------------------------

}
