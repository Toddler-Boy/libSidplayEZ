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

#include <optional>
#include <string>
#include <unordered_map>

namespace libUltra64::player::profiles
{

// How a tune should sound, for the ones that need something else than the others
class AudioProfiles final
{
public:
	struct Settings final
	{
		int		width = 0;		// of the stereo image, in %
		double	bass = 0.0;		// dB
		double	fm = 0.0;		// dB, the FM chip against the SIDs
	};

	// Returns a description of the first cell that can't be used, empty = none
	[[ nodiscard ]] std::string setProfiles ( const std::string& csvText );

	// By the tune's path in the collection. An entry can also be for all tunes in a folder that end the
	// same, like "/MUSICIANS/N/Nata/*_2SID.sid"
	[[ nodiscard ]] std::optional<Settings> getProfile ( const std::string& path ) const;

private:
	std::unordered_map<std::string, Settings>	profiles;
};
//-----------------------------------------------------------------------------

}
