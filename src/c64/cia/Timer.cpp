/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2021 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2009-2014 VICE Project
* Copyright 2007-2010 Antti Lankila
* Copyright 2001-2004 Simon White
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

#include "Timer.h"

#include "../../Endian.h"
#include "Cia.h"

namespace libUltraSID::c64
{

Timer::Timer ( EventScheduler& scheduler, Cia& _parent, const Name _name ) noexcept
	: eventScheduler ( scheduler )
	, parent ( _parent )
	, name ( _name )
	, skipEvent ( *this, &Timer::skip )
{
}
//-----------------------------------------------------------------------------

void Timer::reset () noexcept
{
	eventScheduler.cancel ( *this );

	value = latch = 0xFFFF;
	portFlipFlop = false;
	state = 0;
	control = 0;
	pausedAt = 0;

	eventScheduler.schedule ( *this, 1, EVENT_CLOCK_PHI1 );
}
//-----------------------------------------------------------------------------

void Timer::setControl ( const uint8_t newControl ) noexcept
{
	state = ( state & ~controlMask ) | ( ( newControl & controlMask ) ^ phi2In );
	control = newControl;
}
//-----------------------------------------------------------------------------

void Timer::latchLow ( const uint8_t newValue ) noexcept
{
	setLowByte ( latch, newValue );

	if ( state & load )
		value = latch;
}
//-----------------------------------------------------------------------------

void Timer::latchHigh ( const uint8_t newValue ) noexcept
{
	setHighByte ( latch, newValue );

	if ( state & load )
		value = latch;
	else if ( ! ( state & start ) )
		state |= load1;
}
//-----------------------------------------------------------------------------

void Timer::count () noexcept
{
	// As if the CPU wrote to the control register
	syncWithCpu ();
	state |= step;
	wakeUpAfterSyncWithCpu ();
}
//-----------------------------------------------------------------------------

void Timer::syncWithCpu () noexcept
{
	if ( pausedAt > 0 )
	{
		eventScheduler.cancel ( skipEvent );

		// The first skipped cycle can still be ahead, then nothing has happened yet
		if ( const auto elapsed = eventScheduler.getTime ( EVENT_CLOCK_PHI2 ) - pausedAt; elapsed >= 0 )
		{
			value = uint16_t ( value - elapsed );
			clock ();
		}
	}

	if ( pausedAt == 0 )
		eventScheduler.cancel ( *this );

	pausedAt = -1;
}
//-----------------------------------------------------------------------------

void Timer::wakeUpAfterSyncWithCpu () noexcept
{
	pausedAt = 0;
	eventScheduler.schedule ( *this, 0, EVENT_CLOCK_PHI1 );
}
//-----------------------------------------------------------------------------

void Timer::event () noexcept
{
	clock ();
	reschedule ();
}
//-----------------------------------------------------------------------------

void Timer::skip () noexcept
{
	value = uint16_t ( value - ( eventScheduler.getTime ( EVENT_CLOCK_PHI1 ) - pausedAt ) );
	pausedAt = 0;

	event ();
}
//-----------------------------------------------------------------------------

// One cycle of the state machine
void Timer::clock () noexcept
{
	if ( state & count3 )
		--value;

	auto	next = state & ( start | oneShotBit | phi2In );

	if ( ( state & ( start | phi2In ) ) == ( start | phi2In ) )
		next |= count2;

	if ( ( state & count2 ) || ( state & ( step | start ) ) == ( step | start ) )
		next |= count3;

	// forceLoad -> load1 -> load, oneShotBit -> oneShot0 -> oneShot
	next |= ( state & ( forceLoad | oneShotBit | load1 | oneShot0 ) ) << 8;
	state = next;

	if ( value == 0 && ( state & count3 ) )
	{
		state |= load | out;

		if ( state & ( oneShot | oneShot0 ) )
			state &= ~( start | count2 );

		portFlipFlop = ( control & 0x06 ) == 0x06 && ! portFlipFlop;

		parent.timerUnderflow ( name );
	}

	if ( state & load )
	{
		value = latch;
		state &= ~count3;
	}
}
//-----------------------------------------------------------------------------

/**
* The next event when something interesting happens. While it only counts down that's just before
* the underflow, a stopped timer has none. Bits that pass through the state machine have to be
* clocked until they're out
*/
void Timer::reschedule () noexcept
{
	auto has = [ this ] ( const int32_t bits )	{	return ( state & bits ) == bits;	};

	if ( state & ( out | forceLoad | load1 | load ) )
	{
		eventScheduler.schedule ( *this, 1 );
	}
	else if ( state & count3 )
	{
		if ( value > 2 && has ( start | phi2In | count2 | count3 ) )
		{
			// This cycle has been counted already
			pausedAt = eventScheduler.getTime ( EVENT_CLOCK_PHI1 ) + 1;
			eventScheduler.schedule ( skipEvent, unsigned ( value - 1 ) );
		}
		else
		{
			eventScheduler.schedule ( *this, 1 );
		}
	}
	else if ( has ( start | phi2In ) || has ( start | step ) )
	{
		eventScheduler.schedule ( *this, 1 );
	}
	else
	{
		pausedAt = -1;
	}
}
//-----------------------------------------------------------------------------

}
