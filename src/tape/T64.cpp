/*
* This file is part of libUltra64
*
* Copyright 2026 Michael Hartmann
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

#include "T64.h"

#include <algorithm>
#include <string_view>

#include "../Endian.h"

namespace libUltra64::tape
{

constexpr std::string_view	t64Magic = "C64";
constexpr auto	t64HeaderSize = size_t ( 64 );
constexpr auto	t64EntrySize = size_t ( 32 );
constexpr auto	t64NameSize = size_t ( 16 );

//-----------------------------------------------------------------------------

std::string T64::load ( const std::span<const uint8_t> content )
{
	programs.clear ();

	if ( content.size () < t64HeaderSize + t64EntrySize || ! std::ranges::equal ( content.first ( t64Magic.size () ), t64Magic ) )
		return "This isn't a T64 file";

	struct Entry
	{
		size_t	offset;
		size_t	size;		// zero = unknown
		size_t	index;
	};

	std::vector<Entry>	entries;

	auto getEntry = [ content ] ( const size_t index )	{	return content.subspan ( t64HeaderSize + index * t64EntrySize, t64EntrySize );	};

	// Many files have a wrong number of used entries, that's why the types decide
	const auto	numEntries = std::max ( size_t ( content[ 0x22 ] | content[ 0x23 ] << 8 ), size_t ( 1 ) );

	for ( auto i = size_t ( 0 ); i < numEntries && t64HeaderSize + ( i + 1 ) * t64EntrySize <= content.size (); ++i )
	{
		constexpr auto	normalFile = 1;

		const auto	entry = getEntry ( i );

		if ( entry[ 0 ] != normalFile )
			continue;

		const auto	start = entry[ 2 ] | entry[ 3 ] << 8;
		const auto	end = entry[ 4 ] | entry[ 5 ] << 8;
		const auto	offset = size_t ( entry[ 8 ] | entry[ 9 ] << 8 | entry[ 10 ] << 16 ) | size_t ( entry[ 11 ] ) << 24;

		if ( offset < content.size () )
			entries.push_back ( { offset, end > start ? size_t ( end - start ) : 0, i } );
	}

	for ( const auto& [ offset, size, index ] : entries )
	{
		// The end address is often wrong too, but a program never goes further than to the next one
		auto	available = content.size () - offset;

		for ( const auto& other : entries )
			if ( other.offset > offset )
				available = std::min ( available, other.offset - offset );

		const auto	entry = getEntry ( index );
		const auto	bytes = content.subspan ( offset, size == 0 ? available : std::min ( size, available ) );
		const auto	name = entry.subspan ( 16, t64NameSize );

		auto&	program = programs.emplace_back ();

		program.address = makeWord ( entry[ 3 ], entry[ 2 ] );
		program.bytes.assign ( bytes.begin (), bytes.begin () + std::ptrdiff_t ( std::min ( bytes.size (), size_t ( 0x10000 ) - program.address ) ) );
		program.name.assign ( name.begin (), name.end () );

		while ( ! program.name.empty () && ( program.name.back () == ' ' || uint8_t ( program.name.back () ) == 0xA0 || program.name.back () == 0 ) )
			program.name.pop_back ();
	}

	return programs.empty () ? "There's no program in this file" : "";
}
//-----------------------------------------------------------------------------

}
