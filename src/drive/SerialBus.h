#pragma once
/*
* This file is part of libUltra64, based on VICE
*
* Copyright 2026 Michael Hartmann
* Copyright Andreas Boose, VICE Project
* Copyright Ettore Perazzoli, VICE Project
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
#include <memory>

#include "../c64/SerialDevice.h"
#include "Drive.h"

namespace libUltra64::drive
{

/**
* The cable from the C64 to up to four drives. All of them are on the same wires: everybody can pull a line down, and
* everybody sees it. A drive that looks at the lines makes the others catch up with it first
*/
class SerialBus final : public c64::SerialDevice, private Drive::Bus
{
public:
	static constexpr auto	firstNumber = 8;
	static constexpr auto	maxDrives = 4;

	/**
	* The new drive gets turned on at once, the C64 can already be running
	*
	* @param number 8 to 11
	* @param drive nullptr = only takes the old one away
	* @return the old one, nullptr = there was none
	*/
	std::unique_ptr<Drive> changeDrive ( int number, std::unique_ptr<Drive> drive ) noexcept;

	// nullptr = there's none
	[[ nodiscard ]] Drive* getDrive ( const int number ) const noexcept	{	return drives[ size_t ( number - firstNumber ) ].get ();	}

	// SerialDevice
	void setClockFrequency ( double clockFrequency ) noexcept override;
	void reset () noexcept override;
	void runUntil ( event_clock_t time ) noexcept override;
	void setLines ( event_clock_t time, const Lines& lines ) noexcept override;
	[[ nodiscard ]] Lines getLines ( event_clock_t time ) noexcept override;

private:
	std::array<std::unique_ptr<Drive>, maxDrives>	drives;

	// What the C64 does
	Lines			computerLines;

	// How many of the drives' ticks a cycle of the C64 has, with 32 bits behind the point
	uint64_t		ticksPerCycle = uint64_t ( 2 ) << 32;
	uint64_t		fraction = 0;
	event_clock_t	computerTime = 0;
	event_clock_t	ticks = 0;

	// Drive::Bus
	[[ nodiscard ]] Lines getLinesAt ( event_clock_t atTicks ) noexcept override;
};
//-----------------------------------------------------------------------------

}
