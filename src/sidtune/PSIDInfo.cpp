/*
* This file is part of libsidplayEZ, a SID player engine.
*
*  Copyright 2026 Michael Hartmann
*
*  This program is free software; you can redistribute it and/or modify
*  it under the terms of the GNU General Public License as published by
*  the Free Software Foundation; either version 2 of the License, or
*  (at your option) any later version.
*
*  This program is distributed in the hope that it will be useful,
*  but WITHOUT ANY WARRANTY; without even the implied warranty of
*  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
*  GNU General Public License for more details.
*
*  You should have received a copy of the GNU General Public License
*  along with this program; if not, write to the Free Software
*  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
*/

#include "PSIDInfo.h"

#include <algorithm>
#include <string_view>

namespace libsidplayfp::psidinfo
{

//-----------------------------------------------------------------------------

// Strings of any length with zeros in between, empty if there aren't three
static std::optional<strings_t> readVariable ( std::string_view area )
{
	// The title has no padding in front, so an empty one is not to be skipped
	if ( area.starts_with ( '\0' ) )
		return {};

	strings_t	strings;

	for ( auto& str : strings )
	{
		const auto	start = area.find_first_not_of ( '\0' );
		if ( start == std::string_view::npos )
			return {};

		area.remove_prefix ( start );
		str = area.substr ( 0, area.find ( '\0' ) );
		area.remove_prefix ( str.size () );
	}

	return strings;
}
//-----------------------------------------------------------------------------

strings_t read ( const uint16_t version, const std::span<const uint8_t> area )
{
	std::array<char, areaSize>	padded = {};
	std::copy_n ( area.begin (), std::min ( area.size (), padded.size () ), padded.begin () );

	const auto	view = std::string_view ( padded.data (), padded.size () );

	if ( version == 5 )
		if ( const auto strings = readVariable ( view ) )
			return *strings;

	// Fixed-width fields, which may use all 32 chars with no trailing zero
	strings_t	strings;

	for ( auto offset = size_t ( 0 ); auto& str : strings )
	{
		const auto	field = view.substr ( offset, fieldSize );
		str = field.substr ( 0, field.find ( '\0' ) );
		offset += fieldSize;
	}

	return strings;
}
//-----------------------------------------------------------------------------

std::optional<std::array<uint8_t, areaSize>> writeV5 ( const strings_t& strings )
{
	const auto	title = strings[ 0 ].size ();
	const auto	author = strings[ 1 ].size ();
	const auto	released = strings[ 2 ].size ();

	// Every field stays in its old place as long as it can
	auto	authorPos = fieldSize;
	auto	releasedPos = 2 * fieldSize;

	if ( title > fieldSize || author > fieldSize || released > fieldSize )
	{
		if ( title + author + released > maxTotalLength || title == 0 || author == 0 || released == 0 )
			return {};

		if ( released <= fieldSize && title + author + 2 <= releasedPos )
		{
			authorPos = title + 1 + ( releasedPos - title - author - 2 ) / 2;
		}
		else
		{
			releasedPos = areaSize - released;

			if ( title >= fieldSize || author + released + 1 > 2 * fieldSize )
				authorPos = title + 1 + ( maxTotalLength - title - author - released ) / 2;
		}
	}

	std::array<uint8_t, areaSize>	area = {};
	std::ranges::copy ( strings[ 0 ], area.begin () );
	std::ranges::copy ( strings[ 1 ], area.begin () + ptrdiff_t ( authorPos ) );
	std::ranges::copy ( strings[ 2 ], area.begin () + ptrdiff_t ( releasedPos ) );

	return area;
}
//-----------------------------------------------------------------------------

}
