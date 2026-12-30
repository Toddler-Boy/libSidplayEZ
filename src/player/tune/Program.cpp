/*
* This file is part of libUltra64, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2021 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2000-2001 Simon White
* Copyright 1999-2002 Michael Schwendt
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

#include "Program.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <string_view>

#include "../StringUtils.h"

namespace libUltra64::player::tune::program
{

static constexpr Error	truncated = "The file is cut off";

// A P00 file starts with this and the program's name, then there's a byte that only relative files use
static constexpr std::string_view	p00Magic { "C64File", 8 };
static constexpr auto	p00NameSize = size_t ( 17 );
static constexpr auto	p00HeaderSize = p00Magic.size () + p00NameSize + 1;

// PETSCII to ASCII, 1 = no output
static constexpr std::array<uint8_t, 256>	petsciiTable =
{
	0x00,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x0d,0x01,0x01,
	0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,
	0x20,0x21,0x01,0x23,0x24,0x25,0x26,0x27,0x28,0x29,0x2a,0x2b,0x2c,0x2d,0x2e,0x2f,
	0x30,0x31,0x32,0x33,0x34,0x35,0x36,0x37,0x38,0x39,0x3a,0x3b,0x3c,0x3d,0x3e,0x3f,
	0x40,0x41,0x42,0x43,0x44,0x45,0x46,0x47,0x48,0x49,0x4a,0x4b,0x4c,0x4d,0x4e,0x4f,
	0x50,0x51,0x52,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x5b,0x24,0x5d,0x20,0x20,
	// alternative: CHR$(92=0x5c) => ISO Latin-1(0xa3)
	0x2d,0x23,0x7c,0x2d,0x2d,0x2d,0x2d,0x7c,0x7c,0x5c,0x5c,0x2f,0x5c,0x5c,0x2f,0x2f,
	0x5c,0x23,0x5f,0x23,0x7c,0x2f,0x58,0x4f,0x23,0x7c,0x23,0x2b,0x7c,0x7c,0x26,0x5c,
	// 0x80-0xFF
	0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,
	0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,
	0x20,0x7c,0x23,0x2d,0x2d,0x7c,0x23,0x7c,0x23,0x2f,0x7c,0x7c,0x2f,0x5c,0x5c,0x2d,
	0x2f,0x2d,0x2d,0x7c,0x7c,0x7c,0x7c,0x2d,0x2d,0x2d,0x2f,0x5c,0x5c,0x2f,0x2f,0x23,
	0x2d,0x23,0x7c,0x2d,0x2d,0x2d,0x2d,0x7c,0x7c,0x5c,0x5c,0x2f,0x5c,0x5c,0x2f,0x2f,
	0x5c,0x23,0x5f,0x23,0x7c,0x2f,0x58,0x4f,0x23,0x7c,0x23,0x2b,0x7c,0x7c,0x26,0x5c,
	0x20,0x7c,0x23,0x2d,0x2d,0x7c,0x23,0x7c,0x23,0x2f,0x7c,0x7c,0x2f,0x5c,0x5c,0x2d,
	0x2f,0x2d,0x2d,0x7c,0x7c,0x7c,0x7c,0x2d,0x2d,0x2d,0x2f,0x5c,0x5c,0x2f,0x2f,0x23
};
//-----------------------------------------------------------------------------

// With its dot, in lower case
[[ nodiscard ]] static std::string extensionOf ( const std::string& filename )
{
	const auto	dot = filename.rfind ( '.' );

	return dot == std::string::npos ? std::string () : stringutils::toLower ( filename.substr ( dot ) );
}
//-----------------------------------------------------------------------------

[[ nodiscard ]] static std::string petsciiToAscii ( const std::span<const uint8_t> text )
{
	constexpr auto	cursorLeft = 0x9D;
	constexpr auto	maxLength = size_t ( 32 );

	std::string	result;

	for ( const auto c : text )
	{
		if ( c == 0x00 || c == 0x0D )
			break;

		if ( c == cursorLeft )
		{
			if ( ! result.empty () )
				result.pop_back ();
		}
		else if ( const auto ascii = petsciiTable[ c ]; ascii >= ' ' && result.size () < maxLength )
		{
			result += char ( ascii );
		}
	}

	return result;
}
//-----------------------------------------------------------------------------

bool isPrg ( const std::string& filename )
{
	const auto	extension = extensionOf ( filename );

	return extension == ".prg" || extension == ".c64";
}
//-----------------------------------------------------------------------------

bool isP00 ( const std::span<const uint8_t> file, const std::string& filename )
{
	auto isDigit = [] ( const char c )	{	return c >= '0' && c <= '9';	};

	const auto	extension = extensionOf ( filename );

	return extension.size () == 4 && isDigit ( extension[ 2 ] ) && isDigit ( extension[ 3 ] ) && std::string_view ( "dspur" ).contains ( extension[ 1 ] )
			&& file.size () >= p00Magic.size () && std::ranges::equal ( file.first ( p00Magic.size () ), p00Magic );
}
//-----------------------------------------------------------------------------

Error parsePrg ( const std::span<const uint8_t> file, Info& info )
{
	if ( file.size () < 2 )
		return truncated;

	info.numSongs = 1;
	info.environment = Environment::basic;

	return nullptr;
}
//-----------------------------------------------------------------------------

Error parseP00 ( const std::span<const uint8_t> file, const std::string& filename, Info& info, Layout& layout )
{
	if ( extensionOf ( filename )[ 1 ] != 'p' )
		return "Only programs can be played, not other files from a disk";

	if ( file.size () < p00HeaderSize + 2 )
		return truncated;

	info.title = petsciiToAscii ( file.subspan ( p00Magic.size (), p00NameSize ) );
	info.numSongs = 1;
	info.environment = Environment::basic;

	layout.dataStart = p00HeaderSize;

	return nullptr;
}
//-----------------------------------------------------------------------------

}
