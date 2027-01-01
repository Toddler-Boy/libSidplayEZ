#pragma once
/*
* This file is part of libUltra64
*
* Copyright 2023-2026 Michael Hartmann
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

#include "Bank.h"

namespace libUltra64::c64
{

/**
* The video chip as the rest of the C64 sees it, it gets plugged in like the sound chips. It runs by
* itself with its own events, stops the CPU with Machine::setBusAvailable () and asks for
* interrupts with Machine::setIrq ()
*/
class VideoChip : public Bank
{
public:
	enum class Model : uint8_t
	{
		mos6567R56A,	// old NTSC
		mos6567R8,		// NTSC-M
		mos6569,		// PAL-B
		mos6572,		// PAL-N
		mos6573,		// PAL-M
		mos6569R1,		// the first PAL ones
		mos8562,		// NTSC, in the C64C
		mos8565,		// PAL, in the C64C
		mos8564,		// NTSC, in the C128
		mos8566,		// PAL, in the C128
	};

	virtual void setModel ( Model model ) noexcept = 0;

	// Also goes back to the first 16k of the memory
	virtual void reset () noexcept = 0;

	/**
	* CIA 2 selects the 16k it can see
	*
	* @param address the first one of them
	* @param isByDirection the port's direction has changed and not its value, that makes a difference in a C64C
	*/
	virtual void setMemoryBank ( uint16_t address, bool isByDirection ) noexcept = 0;

	// A cartridge has replaced a part of what it sees, or it's gone
	virtual void memoryChanged () noexcept = 0;

	/**
	* It may be behind and only do its work when somebody could notice. This brings it to the present, before
	* somebody looks at it from outside of the machine
	*/
	virtual void catchUp () noexcept = 0;

	// Somebody is about to change a byte in the color RAM or in one of the pages from Mmu::setWatchedPages ()
	virtual void beforeWrite ( uint16_t address, uint8_t value ) noexcept = 0;

	// What it has read last. That's still on the bus when the CPU reads from an address without a device
	[[ nodiscard ]] virtual uint8_t getLastReadByte () noexcept = 0;

	// The light pen's line goes low and high
	virtual void triggerLightpen () noexcept = 0;
	virtual void clearLightpen () noexcept = 0;

protected:
	~VideoChip () = default;
};
//-----------------------------------------------------------------------------

}
