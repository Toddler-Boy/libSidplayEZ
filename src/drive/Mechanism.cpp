/*
* This file is part of libUltra64, based on VICE's simulation of the 1541's circuits
*
* Copyright 2026 Michael Hartmann
* Copyright Istvan Fabian, VICE Project
* Copyright Benjamin Rosseaux, VICE Project
* Copyright Andreas Boose, VICE Project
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

#include "Mechanism.h"

#include <algorithm>

#include "../c64/cpu/Cpu.h"

namespace libUltra64::drive
{

// 300 revolutions per minute at 16 MHz
constexpr auto	ticksPerRevolution = 3'200'000u;

// How late in its cycle the CPU takes over a byte
constexpr auto	busDelay = 14;

// Microseconds for changing a disk
constexpr auto	removalTime = 600'000;
constexpr auto	emptyTime = 1'200'000;
constexpr auto	insertionTime = 1'800'000;

//-----------------------------------------------------------------------------

Mechanism::Mechanism ( EventScheduler& scheduler, c64::Cpu& _cpu ) noexcept
	: eventScheduler ( scheduler )
	, cpu ( _cpu )
	, byteReadyEvent ( *this, &Mechanism::onByteReady )
{
}
//-----------------------------------------------------------------------------

// The head stays where it is
void Mechanism::reset () noexcept
{
	eventScheduler.cancel ( byteReadyEvent );

	const auto	position = state.position;

	state = {};
	state.position = position;
	state.random = 0x1234ABCD;
	ticksPerCycle = ticksPerMicrosecond;
	firstCycle = getCycle ();
	firstTick = 0;
	state.time = firstTick;

	side = 0;
	control = 0;
	writeByte = 0;
	isByteReadyEnabled = true;
	isWriting = false;
	hasNewByte = false;
	isChanging = false;
}
//-----------------------------------------------------------------------------

void Mechanism::setDisk ( GcrDisk* const newDisk, const bool isAtOnce ) noexcept
{
	catchUp ( toTicks ( getCycle () ) );

	disk = newDisk;

	if ( disk )
		state.position %= uint32_t ( getTrack ().bytes.size () * 8 );

	isChanging = ! isAtOnce;
	changeStart = getCycle ();

	lookAhead ();
}
//-----------------------------------------------------------------------------

Mechanism::Slot Mechanism::getSlot () noexcept
{
	if ( ! isChanging )
		return disk ? Slot::ready : Slot::empty;

	const auto	time = ( getCycle () - changeStart ) * ticksPerCycle / ticksPerMicrosecond;

	if ( time < removalTime )
		return Slot::passing;

	if ( time < removalTime + emptyTime )
		return Slot::empty;

	if ( disk && time < removalTime + emptyTime + insertionTime )
		return Slot::passing;

	isChanging = false;
	return getSlot ();
}
//-----------------------------------------------------------------------------

bool Mechanism::readBit ( State& s ) const noexcept
{
	if ( ! disk )
		return false;

	const auto&	bytes = getTrack ().bytes;
	const auto	bit = bytes[ s.position >> 3 ] >> ( ~s.position & 7 ) & 1;

	if ( ++s.position >= bytes.size () * 8 )
		s.position = 0;

	return bit != 0;
}
//-----------------------------------------------------------------------------

void Mechanism::writeBit ( State& s, const bool bit ) noexcept
{
	if ( ! disk )
		return;

	auto&	track = getTrack ();

	// The switch at the disk's notch turns off the current
	if ( ! disk->isWriteProtected )
	{
		auto&		byte = track.bytes[ s.position >> 3 ];
		const auto	mask = 0x80 >> ( s.position & 7 );

		byte = uint8_t ( bit ? byte | mask : byte & ~mask );
		track.hasChanged = true;
	}

	if ( ++s.position >= track.bytes.size () * 8 )
		s.position = 0;
}
//-----------------------------------------------------------------------------

template <bool isLookingAhead>
bool Mechanism::run ( State& s, const event_clock_t until ) noexcept
{
	constexpr auto	bitClockEnd = 16;
	constexpr auto	filterTime = 40;		// shorter changes don't count
	constexpr auto	bitsPerByte = 8;
	constexpr auto	syncBits = 0x3FFu;

	const auto	zone = control >> 5 & 3;
	const auto	trackBits = uint32_t ( ( disk ? getTrack ().bytes.size () : size_t ( 6250 ) ) * 8 );

	auto nextRandom = [ &s ]
	{
		s.random ^= s.random << 13;
		s.random ^= s.random >> 17;
		return ( s.random ^= s.random << 5 ) >> 16;
	};

	auto completeByte = [ this, &s ] ( const event_clock_t now )
	{
		if ( ! isByteReadyEnabled )
			return;

		s.ticksToSignal = ticksPerMicrosecond - int ( now & ( ticksPerMicrosecond - 1 ) );

		if ( s.ticksToSignal < 10 )
			s.ticksToSignal += ticksPerMicrosecond;
	};

	while ( s.time < until )
	{
		// As many ticks at once as nothing happens in
		auto	ticks = int ( std::min ( until - s.time, event_clock_t ( bitClockEnd - s.bitClock ) ) );

		const auto	bitLeft = int ( ( ticksPerRevolution - s.bitProgress ) / trackBits );
		ticks = std::min ( ticks, std::max ( bitLeft, 1 ) );

		if ( ! isWriting )
		{
			if ( s.ticksSinceChange < filterTime )
				ticks = std::min ( ticks, filterTime - s.ticksSinceChange );

			if ( s.ticksToNoise > 0 )
				ticks = std::min ( ticks, s.ticksToNoise );
		}

		if ( s.ticksToSignal > 0 )
			ticks = std::min ( ticks, s.ticksToSignal );

		const auto	lastTick = s.time + ticks - 1;
		auto		hasSignal = false;

		if ( s.ticksToSignal > 0 )
		{
			s.ticksToSignal -= ticks;
			hasSignal = s.ticksToSignal == 0;
		}

		if ( ! isWriting )
		{
			s.ticksSinceChange += ticks;

			// Every change starts the clock for the bits again, that's how it follows the disk's speed
			if ( s.ticksSinceChange >= filterTime && s.lastField != s.field )
			{
				s.lastField = s.field;
				s.bitClock = zone;
				s.cellClock = 0;
				s.ticksToNoise = int ( nextRandom () % 31 ) + 289;
			}
			else
			{
				s.ticksToNoise -= ticks;

				if ( s.ticksToNoise == 0 )
				{
					s.bitClock = zone;
					s.cellClock = 0;
					s.ticksToNoise = int ( nextRandom () % 367 ) + 33;
				}
			}
		}
		else
		{
			s.bitProgress += trackBits * uint32_t ( ticks );

			if ( s.bitProgress >= ticksPerRevolution )
				s.bitProgress -= ticksPerRevolution;
		}

		s.bitClock += ticks;

		if ( s.bitClock >= bitClockEnd )
		{
			s.bitClock = zone;
			s.cellClock = ( s.cellClock + 1 ) & 15;

			if ( ( s.cellClock & 3 ) == 2 )
			{
				s.readBits = ( s.readBits << 1 & 0x3FE ) | ( s.cellClock == 2 ? 1 : 0 );

				if ( isWriting )
				{
					if constexpr ( ! isLookingAhead )
						writeBit ( s, ( s.writeBits & 0x80 ) != 0 );

					s.writeBits = uint8_t ( s.writeBits << 1 );
					s.bitProgress = trackBits * 2;

					if ( ++s.numBits == bitsPerByte )
					{
						s.numBits = 0;
						s.writeBits = writeByte;
						completeByte ( lastTick );
					}
				}
				else
				{
					s.writeBits = uint8_t ( s.writeBits << 1 );

					// It starts to count behind a sync
					if ( s.readBits == syncBits )
					{
						s.numBits = 0;
					}
					else if ( ++s.numBits == bitsPerByte )
					{
						s.numBits = 0;
						s.byte = uint8_t ( s.readBits );
						s.writeBits = s.byte;
						completeByte ( lastTick );
					}
				}
			}
		}

		if ( ! isWriting )
		{
			s.bitProgress += trackBits * uint32_t ( ticks );

			if ( s.bitProgress >= ticksPerRevolution )
			{
				s.bitProgress -= ticksPerRevolution;

				if ( readBit ( s ) )
				{
					s.ticksSinceChange = filterTime - 1;
					s.field = ! s.field;
				}
			}
		}

		s.time += ticks;

		if ( hasSignal )
		{
			if constexpr ( isLookingAhead )
				return true;

			hasNewByte = true;
			cpu.triggerOverflow ( toCycle ( s.time ) );
		}
	}

	return false;
}
//-----------------------------------------------------------------------------

void Mechanism::catchUp ( const event_clock_t ticks ) noexcept
{
	if ( ! isMotorOn () || ticks <= state.time )
		return;

	// Nobody can tell the difference after a whole turn
	if ( const auto turns = ( ticks - state.time ) / ticksPerRevolution; turns > 1 && ! isWriting )
		state.time += ( turns - 1 ) * ticksPerRevolution;

	run<false> ( state, ticks );
}
//-----------------------------------------------------------------------------

void Mechanism::lookAhead () noexcept
{
	// Without a signal it looks again after that
	constexpr auto	maxTicks = 64 * ticksPerMicrosecond;

	eventScheduler.cancel ( byteReadyEvent );

	if ( ! isMotorOn () || ( ! isByteReadyEnabled && ! state.ticksToSignal ) )
		return;

	nextState = state;
	run<true> ( nextState, state.time + maxTicks );

	eventScheduler.schedule ( byteReadyEvent, unsigned ( toCycle ( nextState.time ) - eventScheduler.getTime ( EVENT_CLOCK_PHI1 ) ), EVENT_CLOCK_PHI1 );
}
//-----------------------------------------------------------------------------

void Mechanism::onByteReady () noexcept
{
	catchUp ( toTicks ( getCycle () ) );
	lookAhead ();
}
//-----------------------------------------------------------------------------

// The head's motor has four coils, it only follows to the next one
int Mechanism::step ( const int coils ) noexcept
{
	const auto	distance = ( coils - halfTrack ) & 3;

	if ( distance != 1 && distance != 3 )
		return 0;

	const auto	direction = distance == 1 ? 1 : -1;
	moveTo ( side, std::clamp ( halfTrack + direction, 0, GcrDisk::numHalfTracks - 1 ) );

	return direction;
}
//-----------------------------------------------------------------------------

// The head stays at the same angle
void Mechanism::moveTo ( const int newSide, const int newHalfTrack ) noexcept
{
	const auto	oldSize = disk ? getTrack ().bytes.size () : size_t ( 1 );

	side = newSide;
	halfTrack = newHalfTrack;

	const auto	newSize = disk ? getTrack ().bytes.size () : size_t ( 1 );

	if ( disk )
		state.position = uint32_t ( std::min ( state.position * newSize / oldSize, newSize * 8 - 1 ) );
}
//-----------------------------------------------------------------------------

int Mechanism::setControl ( const uint8_t value ) noexcept
{
	const auto	now = toTicks ( getCycle () + 1 );

	catchUp ( now );

	const auto	wasMotorOn = isMotorOn ();
	const auto	hasNewZone = ( ( control ^ value ) & 0x60 ) != 0;
	const auto	oldHalfTrack = halfTrack;

	control = value;
	hasNewByte = false;

	const auto	direction = isMotorOn () ? step ( value & 3 ) : 0;

	if ( isMotorOn () && ! wasMotorOn )
		state.time = now;

	if ( isMotorOn () != wasMotorOn || hasNewZone || halfTrack != oldHalfTrack )
		lookAhead ();

	return direction;
}
//-----------------------------------------------------------------------------

void Mechanism::setWriteByte ( const uint8_t value ) noexcept
{
	catchUp ( toTicks ( getCycle () + 1 ) );
	writeByte = value;
	hasNewByte = false;
}
//-----------------------------------------------------------------------------

void Mechanism::setByteReadyEnabled ( const bool isEnabled ) noexcept
{
	if ( isEnabled == isByteReadyEnabled )
		return;

	catchUp ( toTicks ( getCycle () + 1 ) );
	isByteReadyEnabled = isEnabled;
	lookAhead ();
}
//-----------------------------------------------------------------------------

void Mechanism::setWriting ( const bool newIsWriting ) noexcept
{
	if ( newIsWriting == isWriting )
		return;

	catchUp ( toTicks ( getCycle () + 1 ) );
	isWriting = newIsWriting;
	lookAhead ();
}
//-----------------------------------------------------------------------------

void Mechanism::setSide ( const int newSide ) noexcept
{
	if ( newSide == side )
		return;

	catchUp ( toTicks ( getCycle () + 1 ) );
	moveTo ( newSide, halfTrack );
	lookAhead ();
}
//-----------------------------------------------------------------------------

void Mechanism::setSpeed ( const int megahertz ) noexcept
{
	if ( ticksPerCycle == ticksPerMicrosecond / megahertz )
		return;

	const auto	cycle = getCycle () + 1;
	const auto	ticks = toTicks ( cycle );

	catchUp ( ticks );

	firstCycle = cycle;
	firstTick = ticks;
	ticksPerCycle = ticksPerMicrosecond / megahertz;

	lookAhead ();
}
//-----------------------------------------------------------------------------

bool Mechanism::isByteReady () noexcept
{
	catchUp ( toTicks ( getCycle () ) );

	return hasNewByte;
}
//-----------------------------------------------------------------------------

uint8_t Mechanism::readByte () noexcept
{
	if ( getSlot () == Slot::passing )
		state.byte = 0;
	else
		catchUp ( toTicks ( getCycle () ) + busDelay );

	hasNewByte = false;
	return state.byte;
}
//-----------------------------------------------------------------------------

bool Mechanism::isSync () noexcept
{
	catchUp ( toTicks ( getCycle () ) + busDelay );
	hasNewByte = false;

	return ! isWriting && getSlot () != Slot::passing && state.readBits == 0x3FF;
}
//-----------------------------------------------------------------------------

// The light goes through the notch, or there's nothing in its way
bool Mechanism::isWriteProtected () noexcept
{
	switch ( getSlot () )
	{
		case Slot::passing:		return true;
		case Slot::empty:		return false;
		case Slot::ready:		return disk->isWriteProtected;
	}

	return false;
}
//-----------------------------------------------------------------------------

}
