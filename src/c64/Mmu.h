#pragma once
/*
* This file is part of libUltra64, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2022 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2000-2001 Simon White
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
#include <array>
#include <cstdint>

#include "../Endian.h"
#include "../EventScheduler.h"
#include "CpuPort.h"
#include "Roms.h"

namespace libUltra64::c64
{

class IoArea;

// The C64's memory: RAM, ROMs, and what the CPU sees of them
class Mmu final
{
public:
	Mmu ( EventScheduler& scheduler, IoArea& io ) noexcept;

	void reset () noexcept;

	// nullptr = built-in stub for the Kernal, unchanged for the others
	void setKernal ( const uint8_t* const rom ) noexcept		{	kernal.set ( rom );		}
	void setBasic ( const uint8_t* const rom ) noexcept			{	basic.set ( rom );		}
	void setCharacters ( const uint8_t* const rom ) noexcept	{	characters.set ( rom );	}

	// The RAM as it is, without ROMs or chips in front of it
	[[ nodiscard ]] uint8_t readRam ( const uint16_t address ) const noexcept		{	return ram[ address ];	}
	void writeRam ( const uint16_t address, const uint8_t value ) noexcept			{	ram[ address ] = value;	}
	void writeRamWord ( const uint16_t address, const uint16_t value ) noexcept		{	writeWord ( &ram[ address ], value );	}
	void fillRam ( const uint16_t start, const uint8_t value, const size_t size ) noexcept			{	std::fill_n ( &ram[ start ], size, value );		}
	void copyToRam ( const uint16_t start, const uint8_t* const source, const size_t size ) noexcept	{	std::copy_n ( source, size, &ram[ start ] );	}

	// Patches in the ROMs, the next reset takes them out again
	void installResetHook ( const uint16_t address ) noexcept	{	kernal.installResetHook ( address );	}
	void installBasicTrap ( const uint16_t address ) noexcept	{	basic.installTrap ( address );			}
	void setBasicSubtune ( const uint8_t tune ) noexcept		{	basic.setSubtune ( tune );				}

	// What's behind the CPU's accesses in chunks of 4k, nullptr = not plain memory. Only a write to the CPU port changes it
	[[ nodiscard ]] sidinline const uint8_t* const* getReadMap () const noexcept	{	return readMap.data ();		}
	[[ nodiscard ]] sidinline uint8_t* const* getWriteMap () const noexcept			{	return writeMap.data ();	}

	// Only in the second half of a cycle, that's when the chips expect the CPU
	[[ nodiscard ]] sidinline uint8_t cpuRead ( const uint16_t address ) noexcept
	{
		if ( const auto memory = readMap[ address >> 12 ]; memory && ! isCpuPort ( address ) ) [[ likely ]]
			return memory[ address & 0xFFF ];

		return readChip ( address );
	}

	sidinline void cpuWrite ( const uint16_t address, const uint8_t value ) noexcept
	{
		if ( const auto memory = writeMap[ address >> 12 ]; memory && ! isCpuPort ( address ) ) [[ likely ]]
			memory[ address & 0xFFF ] = value;
		else
			writeChip ( address, value );
	}

	// Should be the last byte the VIC has read. Ours doesn't read any, so it's a random one
	[[ nodiscard ]] uint8_t getLastReadByte () noexcept
	{
		lastByteSeed = lastByteSeed * 1664525 + 1013904223;
		return uint8_t ( lastByteSeed );
	}

private:
	EventScheduler&	eventScheduler;
	IoArea&			ioArea;

	std::array<uint8_t, 0x10000>	ram;

	KernalRom	kernal;
	BasicRom	basic;
	Rom<0x1000>	characters;
	CpuPort		cpuPort;

	// In 4k chunks, nullptr = the I/O area
	std::array<const uint8_t*, 16>	readMap;
	std::array<uint8_t*, 16>		writeMap;

	uint32_t	lastByteSeed = 3686734;

	[[ nodiscard ]] static sidinline bool isCpuPort ( const uint16_t address ) noexcept	{	return address < 2;	}

	[[ nodiscard ]] uint8_t readChip ( uint16_t address ) noexcept;
	void writeChip ( uint16_t address, uint8_t value ) noexcept;

	void updateMaps () noexcept;
};
//-----------------------------------------------------------------------------

}
