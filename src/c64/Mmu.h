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
#include "cartridge/Cartridge.h"
#include "cpu/CpuMemory.h"
#include "CpuPort.h"
#include "Roms.h"
#include "TapeDevice.h"
#include "VideoChip.h"

namespace libUltra64::c64
{

class IoArea;
class RamExpansion;

// The C64's memory: RAM, ROMs, and what the CPU sees of them
class Mmu final : public CpuMemory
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

	// The video chip wants to know about every write to these before it happens, one bit per page
	using PageSet = std::array<uint64_t, 4>;

	void setWatchedPages ( const PageSet& pages ) noexcept;
	[[ nodiscard ]] const PageSet& getWatchedPages () const noexcept				{	return watchedPages;		}

	// What the video chip sees: RAM, the character ROM in two of its banks, and parts of some cartridges
	[[ nodiscard ]] sidinline uint8_t readVideo ( const uint16_t address ) const noexcept	{	return videoMap[ address >> 12 ][ address & 0xFFF ];	}
	[[ nodiscard ]] bool isCharacterRomVisible () const noexcept							{	return ! isUltimaxVideo ();	}

	// nullptr = nothing is plugged in
	void setCartridge ( Cartridge* cartridge ) noexcept;
	void mapCartridge ( const Cartridge::Mapping& mapping ) noexcept;

	// What a RAM expansion reads and writes. It's the same as for the CPU, but that one has its port to itself
	[[ nodiscard ]] uint8_t readDma ( const uint16_t address ) noexcept		{	return isPort ( address ) ? ram[ address ] : cpuRead ( address );	}
	[[ nodiscard ]] uint8_t readRamBelowIo ( const uint16_t address ) noexcept	{	return address >> 12 == 0xD && isIoVisible () ? ram[ address ] : readDma ( address );	}
	void writeDma ( uint16_t address, uint8_t value ) noexcept;

	// It wants to know when the CPU writes to $FF00. From then on that address belongs to the expansion until it's done
	enum class Trigger : uint8_t
	{
		off,
		armed,
		fired,
	};

	void setTrigger ( Trigger state ) noexcept;
	void setRamExpansion ( RamExpansion* const expansion ) noexcept	{	ramExpansion = expansion;	}

	// nullptr = nothing is connected
	void setTapeDevice ( TapeDevice* const device ) noexcept	{	tapeDevice = device;	}

	// The last byte the video chip has read, it's what the CPU gets from an address without a device
	void setVideoChip ( VideoChip& chip ) noexcept				{	videoChip = &chip;	setWatchedPages ( {} );	}
	[[ nodiscard ]] uint8_t getLastReadByte () const noexcept	{	return videoChip->getLastReadByte ();	}

private:
	EventScheduler&	eventScheduler;
	IoArea&			ioArea;

	std::array<uint8_t, 0x10000>	ram;

	KernalRom	kernal;
	BasicRom	basic;
	Rom<0x1000>	characters;
	CpuPort		cpuPort;

	// In the CPU's maps nullptr = a chip, a cartridge or nothing at all has to answer, and for writes also a watched page
	std::array<const uint8_t*, 16>	videoMap;

	Cartridge*			cartridge = nullptr;
	Cartridge::Mapping	slot;
	bool				hasSlotChanged = false;

	RamExpansion*	ramExpansion = nullptr;
	Trigger			trigger = Trigger::off;

	TapeDevice*	tapeDevice = nullptr;

	PageSet		watchedPages = {};

	VideoChip*	videoChip = nullptr;

	[[ nodiscard ]] uint8_t readOther ( uint16_t address ) noexcept override;
	void writeOther ( uint16_t address, uint8_t value ) noexcept override;
	void changeRam ( uint16_t address, uint8_t value ) noexcept;

	[[ nodiscard ]] bool isIoVisible () const noexcept			{	return ! readMap[ 0xD000 >> chunkBits ];	}
	[[ nodiscard ]] bool isUltimax () const noexcept			{	return slot.mode == Cartridge::Mode::ultimax;	}
	[[ nodiscard ]] bool isUltimaxVideo () const noexcept		{	return isUltimax () && ! slot.isHiddenFromVideo;	}

	// $8000-$9FFF, and where the other half of a cartridge is
	[[ nodiscard ]] static bool isLowRom ( const size_t address ) noexcept	{	return address >> 13 == 4;	}
	[[ nodiscard ]] bool isHighRom ( size_t address ) const noexcept;
	[[ nodiscard ]] bool isWatched ( const size_t page ) const noexcept	{	return watchedPages[ page >> 6 ] >> ( page & 63 ) & 1;	}

	// Memory without a gap in the map, nullptr = the CPU has to ask
	void mapChunks ( unsigned start, unsigned size, const uint8_t* source ) noexcept;

	void updateMaps () noexcept;
	void updateTapeLines () noexcept;
	void updateVideoMap () noexcept;
	void updateWriteMap ( size_t page ) noexcept;
};
//-----------------------------------------------------------------------------

}
