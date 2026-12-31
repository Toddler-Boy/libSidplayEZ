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

#include "GeoRam.h"

#include <algorithm>
#include <bit>
#include <cassert>

namespace libUltra64::c64
{

GeoRam::GeoRam ( const size_t size )
	: memory ( size )
{
	assert ( std::has_single_bit ( size ) && size <= maxSize );
}
//-----------------------------------------------------------------------------

void GeoRam::reset () noexcept
{
	std::ranges::fill ( memory, uint8_t ( 0 ) );
	page = 0;
	block = 0;
}
//-----------------------------------------------------------------------------

uint8_t& GeoRam::at ( const uint16_t address ) noexcept
{
	return memory[ ( size_t ( block ) << 14 | size_t ( page ) << 8 | ( address & 0xFF ) ) & ( memory.size () - 1 ) ];
}
//-----------------------------------------------------------------------------

uint8_t GeoRam::peek ( const uint16_t address ) noexcept
{
	return at ( address );
}
//-----------------------------------------------------------------------------

// The registers show up in the whole upper half of the page
void GeoRam::poke ( const uint16_t address, const uint8_t value ) noexcept
{
	if ( isWindow ( address ) )
		at ( address ) = value;
	else if ( address >= 0xDF80 )
		( address & 1 ? block : page ) = address & 1 ? value : uint8_t ( value & 0x3F );
}
//-----------------------------------------------------------------------------

}
