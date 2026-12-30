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

#include "AudioProfiles.h"

#include "../TinyCSV.h"

namespace libUltra64::player::profiles
{

std::string AudioProfiles::setProfiles ( const std::string& csvText )
{
	profiles.clear ();

	TinyCSV	csv;

	const auto	numRows = csv.parse ( csvText );
	for ( auto i = 0; i < numRows; ++i )
	{
		Settings	profile;
		profile.width = csv.get ( i, "width", profile.width );
		profile.bass = csv.get ( i, "bass", profile.bass );
		profile.fm = csv.get ( i, "fm", profile.fm );

		profiles[ csv.get ( i, "tune" ) ] = profile;
	}

	return csv.getError ();
}
//-----------------------------------------------------------------------------

std::optional<AudioProfiles::Settings> AudioProfiles::getProfile ( const std::string& path ) const
{
	if ( const auto it = profiles.find ( path ); it != profiles.end () )
		return it->second;

	const auto	underscore = path.rfind ( '_' );
	const auto	slash = path.rfind ( '/' );

	if ( underscore == std::string::npos || slash > underscore )
		return std::nullopt;

	const auto	wildcard = path.substr ( 0, slash + 1 ) + "*" + path.substr ( underscore );

	if ( const auto it = profiles.find ( wildcard ); it != profiles.end () )
		return it->second;

	return std::nullopt;
}
//-----------------------------------------------------------------------------

}
