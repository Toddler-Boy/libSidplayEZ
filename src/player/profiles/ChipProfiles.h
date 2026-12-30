#pragma once
/*
* This file is part of libUltra64
*
* Copyright 2025-2026 Michael Hartmann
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
#include <unordered_map>

#include "../../sid/Settings.h"

namespace libUltra64::player::profiles
{

// The chip somebody made their tunes on
struct ChipProfile final
{
	std::string	name;
	std::string	folder;		// in the collection, everything in it gets this profile
	bool		isApproved = false;

	sid::Settings	settings;

	// Tunes made on somebody else's chip, usually collaborations: "file#song" to the name of a profile
	std::unordered_map<std::string, std::string>	exceptions;

	// As they are in the CSV
	std::string		exceptionsCsv;
};
//-----------------------------------------------------------------------------

class ChipProfiles final
{
public:
	/**
	* @param merge replaces the profiles with the same name and keeps all others
	* @return a description of the first cell that can't be used, empty = none
	*/
	[[ nodiscard ]] std::string setProfiles ( const std::string& csvText, bool merge = false );

	// By the tune's path in the collection. Nameless and with the default settings if nobody has one
	[[ nodiscard ]] ChipProfile getProfile ( const std::string& path, unsigned song ) const;

private:
	std::unordered_map<std::string, ChipProfile>	profiles;
};
//-----------------------------------------------------------------------------

}
