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

#include "StringUtils.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <sstream>
#include <utility>

namespace libUltra64::player::stringutils
{

std::string toLower ( std::string text )
{
	std::ranges::transform ( text, text.begin (), [] ( const unsigned char c ) { return char ( std::tolower ( c ) ); } );
	return text;
}
//-----------------------------------------------------------------------------

std::string toUpper ( std::string text )
{
	std::ranges::transform ( text, text.begin (), [] ( const unsigned char c ) { return char ( std::toupper ( c ) ); } );
	return text;
}
//-----------------------------------------------------------------------------

std::string trim ( std::string text )
{
	auto isText = [] ( const unsigned char c )	{	return ! std::isspace ( c );	};

	text.erase ( text.begin (), std::ranges::find_if ( text, isText ) );
	text.erase ( std::find_if ( text.rbegin (), text.rend (), isText ).base (), text.end () );

	return text;
}
//-----------------------------------------------------------------------------

std::vector<std::string> split ( const std::string& text, const char separator )
{
	std::vector<std::string>	parts;

	std::istringstream	stream ( text );
	std::string			part;
	while ( std::getline ( stream, part, separator ) )
		if ( auto trimmed = trim ( part ); ! trimmed.empty () )
			parts.push_back ( std::move ( trimmed ) );

	return parts;
}
//-----------------------------------------------------------------------------

std::string latin1ToUtf8 ( const std::string_view text )
{
	std::string	out;
	out.reserve ( text.size () );

	for ( const auto character : text )
	{
		const auto	c = uint8_t ( character );

		if ( c < 0x80 )
		{
			out += character;
		}
		else
		{
			out += char ( 0xC0 | ( c >> 6 ) );
			out += char ( 0x80 | ( c & 0x3F ) );
		}
	}

	return out;
}
//-----------------------------------------------------------------------------

std::string utf8ToLatin1 ( const std::string& text )
{
	std::string	out;

	for ( auto in = text.c_str (); *in; )
	{
		const auto	c = uint8_t ( *in++ );
		const auto	isLatin1 = c == 0xC2 || c == 0xC3;

		// Cut off in the middle of a character
		if ( isLatin1 && ! *in )
			break;

		if ( isLatin1 )
			out += char ( *in++ + ( c == 0xC3 ? 0x40 : 0 ) );
		else
			out += char ( c );
	}

	return out;
}
//-----------------------------------------------------------------------------

}
