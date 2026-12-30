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

#include "TuneOverrides.h"

#include <algorithm>

#include "../StringUtils.h"
#include "../TinyCSV.h"

namespace libUltra64::player::profiles
{

std::string TuneOverrides::setOverrides ( const std::string& csvText )
{
	entries.clear ();

	TinyCSV	csv;

	const auto	numRows = csv.parse ( csvText );
	for ( auto i = 0; i < numRows; ++i )
	{
		auto&	entry = entries.emplace_back ();

		entry.tune = csv.get ( i, "tune" );
		entry.startTune = uint16_t ( csv.get ( i, "start", 0 ) );

		const auto	chip = csv.get ( i, "chip" );
		if ( chip == "6581" )		entry.chipModel = 1;
		else if ( chip == "8580" )	entry.chipModel = 2;

		const auto	clock = stringutils::toUpper ( csv.get ( i, "clock" ) );
		if ( clock == "PAL" )		entry.clock = 1;
		else if ( clock == "NTSC" )	entry.clock = 2;
	}

	return csv.getError ();
}
//-----------------------------------------------------------------------------

TuneOverrides::Override TuneOverrides::getOverride ( const std::string& path ) const
{
	const auto	entry = std::ranges::find_if ( entries, [ &path ] ( const auto& candidate ) { return path.starts_with ( candidate.tune ); } );

	return entry == entries.end () ? Override {} : *entry;
}
//-----------------------------------------------------------------------------

}
