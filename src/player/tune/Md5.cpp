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

#include "Md5.h"

#include <algorithm>
#include <array>
#include <bit>

namespace libUltra64::player::tune
{

static constexpr auto	blockSize = size_t ( 64 );

using State = std::array<uint32_t, 4>;
//-----------------------------------------------------------------------------

static void addBlock ( State& state, const std::span<const uint8_t, blockSize> block )
{
	// The sines of 1 to 64
	static constexpr uint32_t	sines[ 64 ] =
	{
		0xD76AA478, 0xE8C7B756, 0x242070DB, 0xC1BDCEEE, 0xF57C0FAF, 0x4787C62A, 0xA8304613, 0xFD469501,
		0x698098D8, 0x8B44F7AF, 0xFFFF5BB1, 0x895CD7BE, 0x6B901122, 0xFD987193, 0xA679438E, 0x49B40821,
		0xF61E2562, 0xC040B340, 0x265E5A51, 0xE9B6C7AA, 0xD62F105D, 0x02441453, 0xD8A1E681, 0xE7D3FBC8,
		0x21E1CDE6, 0xC33707D6, 0xF4D50D87, 0x455A14ED, 0xA9E3E905, 0xFCEFA3F8, 0x676F02D9, 0x8D2A4C8A,
		0xFFFA3942, 0x8771F681, 0x6D9D6122, 0xFDE5380C, 0xA4BEEA44, 0x4BDECFA9, 0xF6BB4B60, 0xBEBFBC70,
		0x289B7EC6, 0xEAA127FA, 0xD4EF3085, 0x04881D05, 0xD9D4D039, 0xE6DB99E5, 0x1FA27CF8, 0xC4AC5665,
		0xF4292244, 0x432AFF97, 0xAB9423A7, 0xFC93A039, 0x655B59C3, 0x8F0CCC92, 0xFFEFF47D, 0x85845DD1,
		0x6FA87E4F, 0xFE2CE6E0, 0xA3014314, 0x4E0811A1, 0xF7537E82, 0xBD3AF235, 0x2AD7D2BB, 0xEB86D391,
	};

	static constexpr int	shifts[ 4 ][ 4 ] = { { 7, 12, 17, 22 }, { 5, 9, 14, 20 }, { 4, 11, 16, 23 }, { 6, 10, 15, 21 } };

	auto	[ a, b, c, d ] = state;

	for ( auto i = 0u; i < 64u; ++i )
	{
		uint32_t	mix;
		uint32_t	word;

		switch ( i / 16u )
		{
			case 0:		mix = ( b & c ) | ( ~b & d );	word = i;				break;
			case 1:		mix = ( b & d ) | ( c & ~d );	word = 5u * i + 1u;		break;
			case 2:		mix = b ^ c ^ d;				word = 3u * i + 5u;		break;
			default:	mix = c ^ ( b | ~d );			word = 7u * i;			break;
		}

		const auto	bytes = block.subspan ( word % 16u * 4u, 4 );
		const auto	value = uint32_t ( bytes[ 0 ] ) | uint32_t ( bytes[ 1 ] ) << 8 | uint32_t ( bytes[ 2 ] ) << 16 | uint32_t ( bytes[ 3 ] ) << 24;

		const auto	next = b + std::rotl ( a + mix + value + sines[ i ], shifts[ i / 16u ][ i % 4u ] );

		a = d;
		d = c;
		c = b;
		b = next;
	}

	state[ 0 ] += a;
	state[ 1 ] += b;
	state[ 2 ] += c;
	state[ 3 ] += d;
}
//-----------------------------------------------------------------------------

std::string md5 ( const std::span<const uint8_t> data )
{
	State	state = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476 };

	const auto	rest = data.size () % blockSize;

	for ( auto i = size_t ( 0 ); i + blockSize <= data.size (); i += blockSize )
		addBlock ( state, data.subspan ( i ).first<blockSize> () );

	// The rest, a one bit, zeros, and the number of bits in the last 8 bytes
	std::array<uint8_t, blockSize * 2>	tail = {};
	const auto	tailSize = rest < blockSize - 8 ? blockSize : blockSize * 2;

	std::ranges::copy ( data.last ( rest ), tail.begin () );
	tail[ rest ] = 0x80;

	for ( auto i = size_t ( 0 ); i < 8; ++i )
		tail[ tailSize - 8 + i ] = uint8_t ( uint64_t ( data.size () ) * 8u >> ( i * 8u ) );

	for ( auto i = size_t ( 0 ); i < tailSize; i += blockSize )
		addBlock ( state, std::span ( tail ).subspan ( i ).first<blockSize> () );

	std::string	text;

	for ( const auto part : state )
		for ( auto bit = 0; bit < 32; bit += 8 )
		{
			constexpr auto	digits = "0123456789abcdef";

			text += digits[ part >> ( bit + 4 ) & 15 ];
			text += digits[ part >> bit & 15 ];
		}

	return text;
}
//-----------------------------------------------------------------------------

}
