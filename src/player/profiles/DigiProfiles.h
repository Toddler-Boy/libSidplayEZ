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

#include <string>
#include <vector>

#include "../../sid/DigiMode.h"

namespace libUltra64::player::profiles
{

// Which tunes play digis, and how
class DigiProfiles final
{
public:
	struct DigiInfo final
	{
		sid::DigiMode	mode = sid::DigiMode::nibble;
		bool			hasDigiPlayer = false;	// digis are likely, but not every song has them
		bool			isCovered = false;		// there's an entry, it can also say that the tune has no digis
		int				chip = 0;				// the only one with digis, counted from 1. 0 = any
	};

	// Both return a description of the first cell that can't be used, empty = none
	[[ nodiscard ]] std::string setDigiPlayers ( const std::string& csvText );
	[[ nodiscard ]] std::string setDigiTunes ( const std::string& csvText );

	// By the tune's path in the collection, or else by the first one of its players that we know
	[[ nodiscard ]] DigiInfo getDigi ( const std::string& path, const std::vector<std::string>& playerIds ) const;

private:
	struct Player final
	{
		std::string		id;
		sid::DigiMode	mode;
	};

	struct Tune final
	{
		std::string		path;
		sid::DigiMode	mode;
		bool			hasDigis;
		int				chip = 0;
	};

	std::vector<Player>	players;
	std::vector<Tune>	tunes;
};
//-----------------------------------------------------------------------------

}
