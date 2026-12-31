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

#include "SerialBus.h"

#include <algorithm>
#include <utility>

namespace libUltra64::drive
{

std::unique_ptr<Drive> SerialBus::changeDrive ( const int number, std::unique_ptr<Drive> drive ) noexcept
{
	if ( drive )
	{
		drive->connect ( *this, number );
		drive->reset ( ticks, computerLines.attention );
	}

	return std::exchange ( drives[ size_t ( number - firstNumber ) ], std::move ( drive ) );
}
//-----------------------------------------------------------------------------

void SerialBus::setClockFrequency ( const double clockFrequency ) noexcept
{
	ticksPerCycle = uint64_t ( Drive::ticksPerSecond / clockFrequency * double ( uint64_t ( 1 ) << 32 ) + 0.5 );
}
//-----------------------------------------------------------------------------

void SerialBus::reset () noexcept
{
	computerLines = {};
	fraction = 0;
	computerTime = 0;
	ticks = 0;

	for ( const auto& drive : drives )
		if ( drive )
			drive->reset ( ticks, computerLines.attention );
}
//-----------------------------------------------------------------------------

void SerialBus::runUntil ( const event_clock_t time ) noexcept
{
	// More at once wouldn't fit into 64 bits
	constexpr auto	maxCycles = event_clock_t ( 1 ) << 24;

	while ( computerTime < time )
	{
		const auto	cycles = std::min ( time - computerTime, maxCycles );
		computerTime += cycles;

		fraction += uint64_t ( cycles ) * ticksPerCycle;
		ticks += event_clock_t ( fraction >> 32 );
		fraction &= 0xFFFFFFFF;

		for ( const auto& drive : drives )
			if ( drive )
				drive->runUntil ( ticks );

		for ( const auto& drive : drives )
			if ( drive )
				drive->forgetOldLines ();
	}
}
//-----------------------------------------------------------------------------

// Some of the drives may already be further
c64::SerialDevice::Lines SerialBus::getLinesAt ( const event_clock_t atTicks ) noexcept
{
	auto	lines = computerLines;

	for ( const auto& drive : drives )
	{
		if ( ! drive )
			continue;

		drive->runUntil ( atTicks );

		const auto	own = drive->getLinesAt ( atTicks );

		lines.clock &= own.clock;
		lines.data &= own.data;
	}

	return lines;
}
//-----------------------------------------------------------------------------

void SerialBus::setLines ( const event_clock_t time, const Lines& lines ) noexcept
{
	runUntil ( time );

	computerLines = lines;

	for ( const auto& drive : drives )
		if ( drive )
			drive->setAttention ( lines.attention );
}
//-----------------------------------------------------------------------------

c64::SerialDevice::Lines SerialBus::getLines ( const event_clock_t time ) noexcept
{
	runUntil ( time );

	return getLinesAt ( ticks );
}
//-----------------------------------------------------------------------------

}
