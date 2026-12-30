/*
* This file is part of libUltra64, based on libsidplayfp
*
* Copyright 2026 Michael Hartmann
* Copyright 2013-2014 Leandro Nini
* Copyright 2001 Dag Lem <resid@nimrod.no>
* Copyright 1989-1997 André Fachat (a.fachat@physik.tu-chemnitz.de)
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

#include "Reloc65.h"

#include <algorithm>
#include <array>

#include "../../Endian.h"

namespace libUltra64::player::driver
{

std::span<uint8_t> relocate65 ( const std::span<uint8_t> image, const int address ) noexcept
{
	constexpr std::array<uint8_t, 5>	magic = { 1, 0, 'o', '6', '5' };
	constexpr auto	headerSize = 8 + 9 * 2;
	constexpr auto	unsupportedModes = 0x2000 | 0x4000;		// 32 bit, only whole pages

	if ( image.size () < headerSize || ! std::ranges::equal ( image.first ( magic.size () ), magic ) || readWord ( &image[ 6 ] ) & unsupportedModes )
		return {};

	const auto	offset = address - readWord ( &image[ 8 ] );
	const auto	programSize = readWord ( &image[ 10 ] );
	const auto	dataSize = readWord ( &image[ 14 ] );

	// Options, each starts with its length
	auto	pos = size_t ( headerSize );
	while ( image[ pos ] )
		pos += image[ pos ];
	++pos;

	const auto	program = image.subspan ( pos, programSize );
	pos += programSize + dataSize;

	// Names of undefined references
	auto	numNames = readWord ( &image[ pos ] );
	for ( pos += 2; numNames > 0; --numNames )
		while ( image[ pos++ ] );

	// The addresses in the program: how far to go to the next one, its type and the segment it points to
	for ( auto target = -1; image[ pos ]; )
	{
		const auto	distance = image[ pos++ ];

		if ( distance == 0xFF )
		{
			target += 0xFE;
			continue;
		}

		target += distance;

		constexpr auto	programSegment = 2;

		const auto	entry = image[ pos++ ];
		const auto	add = ( entry & 0x07 ) == programSegment ? offset : 0;
		const auto	p = &program[ size_t ( target ) ];

		switch ( entry & 0xE0 )
		{
			case 0x80:		// both bytes
				writeWord ( p, uint16_t ( readWord ( p ) + add ) );
				break;

			case 0x40:		// the high byte, the low one is in the table
				*p = highByte ( uint16_t ( makeWord ( *p, image[ pos++ ] ) + add ) );
				break;

			case 0x20:		// the low byte
				*p = uint8_t ( *p + add );
				break;

			default:
				break;
		}
	}

	return program;
}
//-----------------------------------------------------------------------------

}
