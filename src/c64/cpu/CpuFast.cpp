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

//
// The 8502 at 2 MHz. The rules are the ones vice-grue has measured on a real PAL C128, see c128cpusc.c there
//

#include "Cpu.h"

#include <algorithm>
#include <utility>

#include "../../Endian.h"

namespace libUltra64::c64
{

void Cpu::setFast ( const bool shouldBeFast, const unsigned cyclesSinceRefresh, const unsigned cyclesPerLine ) noexcept
{
	const auto	cycleStart = eventScheduler.getHalfCycle () & ~event_clock_t ( 1 );

	refreshStart = cycleStart - 2 * event_clock_t ( cyclesSinceRefresh );
	refreshPeriod = 2 * event_clock_t ( cyclesPerLine );

	isFastWanted = shouldBeFast;

	// It gets slow by itself when it comes to the next cycle
	if ( ! isFastWanted || isRunningFast )
		return;

	eventScheduler.cancel ( changeSpeedEvent );
	eventScheduler.schedule ( changeSpeedEvent, 0, EVENT_CLOCK_PHI1 );
}
//-----------------------------------------------------------------------------

void Cpu::changeSpeed () noexcept
{
	if ( ! isFastWanted || isRunningFast )
		return;

	isRunningFast = true;

	// Keeps whole instructions at 1 MHz away
	rdy = false;
	bus = &recorder;

	eventScheduler.cancel ( noStealEvent );
	eventScheduler.cancel ( stealEvent );

	isWaitingForDma = isDmaActive;
	isFirstFastCycle = ! isDmaActive;

	if ( ! isDmaActive )
		eventScheduler.scheduleFirst ( fastEvent, 1 );
}
//-----------------------------------------------------------------------------

// The first cycle at 1 MHz. RDY doesn't matter for that one, but the VIC can still see its byte
void Cpu::leaveFast () noexcept
{
	if ( ! isDmaActive )
		runFastCycle ();

	isRunningFast = false;
	isFirstFastCycle = false;
	losesNextHalf = false;
	rdy = isBusAvailable;
	bus = &cpuMemory;

	if ( const auto cycles = std::exchange ( cyclesUntilIrqRemoval, 0 ) )
	{
		eventScheduler.cancel ( removeIrqEvent );
		eventScheduler.schedule ( removeIrqEvent, unsigned ( cycles - 1 ), EVENT_CLOCK_PHI1 );
	}

	if ( isDmaActive )
		eventWithSteals ();
	else
		eventScheduler.schedule ( rdy ? static_cast<Event&> ( noStealEvent ) : static_cast<Event&> ( stealEvent ), 1 );

	// Somebody has changed it again in this very cycle
	if ( isFastWanted )
		eventScheduler.schedule ( changeSpeedEvent, 0, EVENT_CLOCK_PHI1 );
}
//-----------------------------------------------------------------------------

void Cpu::runFastCycle () noexcept
{
	if ( cyclesUntilIrqRemoval && --cyclesUntilIrqRemoval == 0 )
		removeIrq ();

	fastCycleTable[ size_t ( cycle++ ) ].run ( *this );

	lastFastCycle = eventScheduler.getHalfCycle ();
	isStoppedAtRead = false;
}
//-----------------------------------------------------------------------------

void Cpu::eventFast () noexcept
{
	do
	{
		const auto	now = eventScheduler.getHalfCycle ();

		if ( ! isFastWanted && ! isFirstHalf ( now ) )
		{
			leaveFast ();
			return;
		}

		// RDY still takes one cycle away, and that's the whole one if the refresh has the next half
		if ( std::exchange ( isFirstFastCycle, false ) && ! isBusAvailable )
		{
			if ( isRefreshing ( now + 1 ) )
			{
				eventScheduler.scheduleFirst ( fastEvent, 2 );
				return;
			}

			losesNextHalf = true;
		}

		const auto&	entry = fastCycleTable[ size_t ( cycle ) ];

		if ( isDmaActive && ! entry.isWrite )
		{
			// The last byte stays on the bus for the rest of the cycle
			if ( isFirstHalf ( now ) )
				busLog.add ( now, recorder.getLastByte () );

			isWaitingForDma = true;
			stopAtRead ();
			return;
		}

		const auto	hasToWait = isFirstHalf ( now ) && isIoAccess ( entry );

		if ( ! hasToWait )
			runFastCycle ();

		if ( now != hiddenCycle )
			busLog.add ( now, recorder.getLastByte () );

		const auto	isAtInstruction = ( cycle & 7 ) == 0;

		if ( isAtInstruction && ! hasToWait && interruptCycle == noInterrupt )
			runInstructions<true> ();
	}
	while ( goToNextFastCycle () );
}
//-----------------------------------------------------------------------------

/**
* @return false if something else comes first, the event is scheduled then
*/
bool Cpu::goToNextFastCycle () noexcept
{
	const auto	now = eventScheduler.getHalfCycle ();
	const auto	isHalfMissing = isFirstHalf ( now + 1 ) && ( std::exchange ( losesNextHalf, false ) || isRefreshing ( now + 1 ) );
	const auto	halfCycles = isHalfMissing ? 2u : 1u;

	if ( now + halfCycles < eventScheduler.getNextHalfCycle () )
	{
		eventScheduler.skipHalfCycles ( halfCycles );
		return true;
	}

	eventScheduler.scheduleFirst ( fastEvent, halfCycles );
	return false;
}
//-----------------------------------------------------------------------------

// In these cycles the VIC needs the first half for itself
bool Cpu::isRefreshing ( const event_clock_t halfCycle ) noexcept
{
	constexpr auto	refreshLength = 2 * 5;

	while ( halfCycle >= refreshStart + refreshLength )
		refreshStart += refreshPeriod;

	return halfCycle >= refreshStart;
}
//-----------------------------------------------------------------------------

// How many come right after this one, without anything in between
int Cpu::getFreeHalfCycles () noexcept
{
	const auto	now = eventScheduler.getHalfCycle ();

	if ( ! isFastWanted || isDmaActive || losesNextHalf || isRefreshing ( now + 1 ) )
		return 0;

	return int ( std::min ( eventScheduler.getNextHalfCycle (), refreshStart ) - now - 1 );
}
//-----------------------------------------------------------------------------

// When an interrupt comes at the start of a cycle, the CPU has used the first half already. That counts for its delay
int Cpu::getCyclesInThisHalf () const noexcept
{
	const auto	now = eventScheduler.getHalfCycle ();

	return isRunningFast && isFirstHalf ( now ) && lastFastCycle == now ? 1 : 0;
}
//-----------------------------------------------------------------------------

std::optional<uint16_t> Cpu::getAddress ( const Access access ) const noexcept
{
	switch ( access )
	{
		case Access::memory:			return std::nullopt;
		case Access::programCounter:	return programCounter;
		case Access::effectiveAddress:
		case Access::changedAddress:	return effectiveAddress;
		case Access::pointer:			return pointer;
	}

	return std::nullopt;
}
//-----------------------------------------------------------------------------

bool Cpu::isIoAccess ( const TableEntry& entry ) const noexcept
{
	constexpr auto	firstIoAddress = uint16_t ( 0xD000 );

	// An AND with the value can only make it smaller
	if ( entry.access == Access::changedAddress && isPageCrossed && effectiveAddress >= firstIoAddress )
		return cpuMemory.isIo ( firstIoAddress );

	const auto	address = getAddress ( entry.access );

	return address && cpuMemory.isIo ( *address );
}
//-----------------------------------------------------------------------------

void Cpu::setDma ( const bool isActive ) noexcept
{
	isDmaActive = isActive;

	if ( isActive || ! std::exchange ( isWaitingForDma, false ) )
		return;

	isStoppedAtRead = false;

	if ( interruptCycle == cycle )
		interruptCycle--;

	// The transfer's last cycle still has a half for the CPU, but the VIC doesn't see that
	const auto	now = eventScheduler.getHalfCycle ();

	hiddenCycle = now;
	eventScheduler.scheduleFirst ( fastEvent, isRefreshing ( now ) ? 1 : 0 );
}
//-----------------------------------------------------------------------------

uint8_t Cpu::getBusByte () const noexcept
{
	if ( ! isStoppedAtRead )
		return recorder.getLastByte ();

	const auto	address = getAddress ( cycleTable[ size_t ( cycle ) ].access );
	const auto	memory = address && *address >= 2 ? cpuMemory.getReadMap ()[ *address >> CpuMemory::chunkBits ] : nullptr;

	return memory ? memory[ *address & CpuMemory::chunkMask ] : recorder.getLastByte ();
}
//-----------------------------------------------------------------------------

}
