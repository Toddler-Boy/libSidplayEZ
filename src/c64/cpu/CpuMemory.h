#pragma once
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

#include <array>
#include <cstdint>

#include "../../config.h"

namespace libUltra64::c64
{

/**
* What the CPU reads from and writes to. Plain memory is in the two maps, the CPU handles that by itself. The first two
* bytes never are: a 6510 has its port there
*/
class CpuMemory
{
public:
	// Reads are in chunks of 2k, writes in pages of 256 bytes
	static constexpr auto	chunkBits = 11;
	static constexpr auto	chunkSize = 1 << chunkBits;
	static constexpr auto	chunkMask = chunkSize - 1;

	// nullptr = not plain memory
	[[ nodiscard ]] sidinline const uint8_t* const* getReadMap () const noexcept	{	return readMap.data ();		}
	[[ nodiscard ]] sidinline uint8_t* const* getWriteMap () const noexcept			{	return writeMap.data ();	}

	// Only in a C64: does a chip answer there?
	[[ nodiscard ]] sidinline bool isIo ( const uint16_t address ) const noexcept	{	return address >> 12 == 0xD && ! readMap[ address >> chunkBits ];	}

	// The chips expect the CPU in the second half of a cycle
	[[ nodiscard ]] sidinline uint8_t cpuRead ( const uint16_t address ) noexcept
	{
		if ( const auto memory = readMap[ address >> chunkBits ]; memory && ! isPort ( address ) ) [[ likely ]]
			return memory[ address & chunkMask ];

		return readOther ( address );
	}

	sidinline void cpuWrite ( const uint16_t address, const uint8_t value ) noexcept
	{
		if ( const auto memory = writeMap[ address >> 8 ]; memory && ! isPort ( address ) ) [[ likely ]]
			memory[ address & 0xFF ] = value;
		else
			writeOther ( address, value );
	}

protected:
	std::array<const uint8_t*, 0x10000 / chunkSize>	readMap;
	std::array<uint8_t*, 256>						writeMap;

	~CpuMemory () = default;

	[[ nodiscard ]] static sidinline bool isPort ( const uint16_t address ) noexcept	{	return address < 2;	}

	[[ nodiscard ]] virtual uint8_t readOther ( uint16_t address ) noexcept = 0;
	virtual void writeOther ( uint16_t address, uint8_t value ) noexcept = 0;
};
//-----------------------------------------------------------------------------

}
