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

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "../../EventCallback.h"
#include "../Bank.h"

namespace libUltra64::c64
{

class Machine;
struct CartridgeFile;

/**
* What's plugged into the expansion port. It's a bank for its registers at $DE00-$DFFF, its ROM goes in front of the
* C64's memory: the Mmu reads plain memory by itself and asks for everything else
*/
class Cartridge : public Bank
{
public:
	// The lines GAME and EXROM tell the C64 where the ROM belongs
	enum class Mode : uint8_t
	{
		rom8k,		// $8000
		rom16k,		// $8000 and $A000
		off,
		ultimax,	// $8000 and $E000. There's no other ROM and only 4k of RAM
	};

	struct Mapping final
	{
		Mode			mode = Mode::off;
		const uint8_t*	low = nullptr;			// 8k at $8000
		const uint8_t*	high = nullptr;			// 8k at $A000 or $E000
		bool			isLowPlain = true;		// false = the CPU gets it from readRom ()
		bool			isHighPlain = true;
		bool			wantsWrites = false;	// at $8000, together with the RAM behind it. In Ultimax mode it always gets them
		bool			isHiddenFromVideo = false;	// the video chip doesn't notice the Ultimax mode
	};

	virtual ~Cartridge () = default;

	/**
	* @param machine the cartridge still has to be plugged in there
	* @return nullptr = there's no emulation for this type
	*/
	[[ nodiscard ]] static std::unique_ptr<Cartridge> create ( const CartridgeFile& file, Machine& machine );

	// Power on, and the reset button
	virtual void reset () noexcept = 0;

	// Freezers have a button of their own
	[[ nodiscard ]] virtual bool hasFreezeButton () const noexcept	{	return false;	}
	void freeze () noexcept;

	// Only for what isn't plain memory
	[[ nodiscard ]] virtual uint8_t readRom ( uint16_t address ) noexcept;
	virtual void writeRom ( uint16_t, uint8_t ) noexcept			{}

	//
	// What games keep on it, like scores
	//

	// Something is new since the last getSavedData ()
	[[ nodiscard ]] virtual bool hasNewData () const noexcept		{	return false;	}
	[[ nodiscard ]] virtual std::vector<uint8_t> getSavedData ()	{	return {};	}

	// Ignores what isn't from the same kind of cartridge
	virtual void setSavedData ( std::span<const uint8_t> )			{}

protected:
	Machine&	machine;

	explicit Cartridge ( Machine& machine ) noexcept;

	void map ( const Mapping& mapping ) noexcept;
	[[ nodiscard ]] uint8_t readOpenBus () noexcept;

	// The CPU is on its way into the NMI's code, that comes from the cartridge
	virtual void takeOver () noexcept	{}

private:
	EventCallback<Cartridge>	takeOverEvent;
	void runTakeOver () noexcept		{	takeOver ();	}
};
//-----------------------------------------------------------------------------

}
