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

#include <cstddef>
#include <cstdint>
#include <vector>

#include "../../EventCallback.h"
#include "RamExpansion.h"

namespace libUltra64::c64
{

class Machine;

/**
* The RAM Expansion Unit, 1700, 1764 and 1750: it stops the CPU and copies up to 64k by itself, a byte per cycle. Its
* registers have room for an address with 24 bits, so it can have up to 16 MB
*/
class Reu final : public RamExpansion
{
public:
	static constexpr auto	maxSize = size_t ( 16 ) << 20;

	/**
	* @param machine it still has to be plugged in there
	* @param size a power of two, from 128k up to the maximum
	*/
	explicit Reu ( Machine& machine, size_t size = maxSize );

	// RamExpansion
	void reset () noexcept override;
	[[ nodiscard ]] bool answers ( uint16_t address, bool hasCartridge ) const noexcept override;
	void trigger () noexcept override;

	// Bank
	void poke ( uint16_t address, uint8_t value ) noexcept override;
	[[ nodiscard ]] uint8_t peek ( uint16_t address ) noexcept override;

private:
	enum class Transfer : uint8_t
	{
		toReu,
		toC64,
		swap,
		verify,
	};

	// What a transfer counts, and what it starts with again after an autoload
	struct Counters final
	{
		uint16_t	c64Address = 0;
		uint32_t	reuAddress = 0;
		uint16_t	length = 0xFFFF;
	};

	Machine&	machine;

	std::vector<uint8_t>	memory;

	Counters	counters;
	Counters	start;

	uint8_t		status = 0;
	uint8_t		command = 0;
	uint8_t		interruptMask = 0;
	uint8_t		addressControl = 0;

	bool		isActive = false;
	bool		isIrqActive = false;

	// A swap reads in one cycle and writes in the next one
	bool		isSwapRead = false;
	uint8_t		swapC64 = 0;
	uint8_t		swapReu = 0;

	bool		hasFailed = false;	// while it verifies

	bool		wasWriting = false;	// the cycle before was a write to the C64
	bool		isBusLate = false;	// the video chip has asked for the bus already
	bool		isReadLate = false;	// that of a swap
	bool		isFinishing = false;

	EventCallback<Reu>	startEvent;
	EventCallback<Reu>	transferEvent;
	EventCallback<Reu>	endEvent;

	[[ nodiscard ]] Transfer getTransfer () const noexcept	{	return Transfer ( command & 3 );	}

	void execute () noexcept;
	void begin () noexcept;
	[[ nodiscard ]] bool hasBus () noexcept;
	void transfer () noexcept;
	void end () noexcept;

	[[ nodiscard ]] uint8_t read ( uint16_t address ) const noexcept;
	void countOn () noexcept;
	void finish ( uint8_t newStatus ) noexcept;
	void updateIrq () noexcept;
};
//-----------------------------------------------------------------------------

}
