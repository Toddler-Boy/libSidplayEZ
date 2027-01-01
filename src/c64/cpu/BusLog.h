#pragma once
/*
* This file is part of libUltra64
*
* Copyright 2027 Michael Hartmann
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
#include <optional>

#include "../../Event.h"

namespace libUltra64::c64
{

// What the CPU had on its bus in the last half cycles. At 2 MHz the VIC reads that instead of the memory
class BusLog final
{
public:
	// The VIC has to look at a byte within that many cycles
	static constexpr auto	numCycles = 512u;

	void clear () noexcept		{	entries.fill ( -1 );	}

	sidinline void add ( const event_clock_t halfCycle, const uint8_t value ) noexcept	{	entries[ size_t ( halfCycle ) % entries.size () ] = halfCycle << 8 | value;	}

	// Nothing = the CPU didn't have the bus
	[[ nodiscard ]] std::optional<uint8_t> find ( const event_clock_t halfCycle ) const noexcept
	{
		const auto	entry = entries[ size_t ( halfCycle ) % entries.size () ];

		return entry >> 8 == halfCycle ? std::optional ( uint8_t ( entry ) ) : std::nullopt;
	}

private:
	// The half cycle, and the byte in the lowest 8 bits
	std::array<event_clock_t, numCycles * 2>	entries;
};
//-----------------------------------------------------------------------------

}
