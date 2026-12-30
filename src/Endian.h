#pragma once
/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2021 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2000 Simon White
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

#include <cstdint>

#include "config.h"

namespace libUltraSID
{

[[ nodiscard ]] sidinline uint8_t lowByte ( const uint16_t word ) noexcept		{	return uint8_t ( word );		}
[[ nodiscard ]] sidinline uint8_t highByte ( const uint16_t word ) noexcept		{	return uint8_t ( word >> 8 );	}

sidinline void setLowByte ( uint16_t& word, const uint8_t byte ) noexcept		{	word = uint16_t ( ( word & 0xFF00 ) | byte );		}
sidinline void setHighByte ( uint16_t& word, const uint8_t byte ) noexcept		{	word = uint16_t ( ( word & 0x00FF ) | byte << 8 );	}

[[ nodiscard ]] sidinline uint16_t makeWord ( const uint8_t high, const uint8_t low ) noexcept	{	return uint16_t ( high << 8 | low );	}

// Little endian, like the 6510
[[ nodiscard ]] sidinline uint16_t readWord ( const uint8_t* const source ) noexcept	{	return makeWord ( source[ 1 ], source[ 0 ] );	}

sidinline void writeWord ( uint8_t* const target, const uint16_t word ) noexcept
{
	target[ 0 ] = lowByte ( word );
	target[ 1 ] = highByte ( word );
}
//-----------------------------------------------------------------------------

}
