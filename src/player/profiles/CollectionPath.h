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

#include <algorithm>
#include <string>

namespace libUltra64::player::profiles
{

// Where a tune is in the HVSC, e.g. "/MUSICIANS/H/Hubbard_Rob/Commando.sid". Empty for all others
[[ nodiscard ]] inline std::string collectionPath ( std::string filename )
{
	std::ranges::replace ( filename, '\\', '/' );

	for ( const auto folder : { "/MUSICIANS/", "/DEMOS/", "/GAMES/" } )
		if ( const auto pos = filename.rfind ( folder ); pos != std::string::npos )
			return filename.substr ( pos );

	return {};
}
//-----------------------------------------------------------------------------

}
