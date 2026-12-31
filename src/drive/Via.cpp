/*
* This file is part of libUltra64, based on VICE
*
* Copyright 2026 Michael Hartmann
* Copyright Andre Fachat, VICE Project
* Copyright Andreas Boose, VICE Project
* Copyright Olaf Seibert, VICE Project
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

#include "Via.h"

#include "../Endian.h"

namespace libUltra64::drive
{

// ACR
constexpr auto	timer1OnPin = 0x80;
constexpr auto	timer1Repeats = 0x40;
constexpr auto	timer2CountsPulses = 0x20;

// The shift register's modes
enum ShiftMode
{
	shiftOff,
	shiftInTimer2,
	shiftInCycles,
	shiftInExternal,
	shiftOutForever,
	shiftOutTimer2,
	shiftOutCycles,
	shiftOutExternal,
};

// From zero to the latch's value again
constexpr auto	reloadCycles = 2;

//-----------------------------------------------------------------------------

[[ nodiscard ]] static bool isShiftedByTimer2 ( const int mode ) noexcept
{
	return mode == shiftInTimer2 || mode == shiftOutTimer2 || mode == shiftOutForever;
}
//-----------------------------------------------------------------------------

Via::Via ( EventScheduler& scheduler, Connection& _connection ) noexcept
	: eventScheduler ( scheduler )
	, connection ( _connection )
	, zero1Event ( *this, &Via::onZero1 )
	, zero2Event ( *this, &Via::onZero2 )
	, underflow2Event ( *this, &Via::onUnderflow2 )
	, shift2Event ( *this, &Via::shift )
	, shiftEvent ( *this, &Via::onShift )
{
}
//-----------------------------------------------------------------------------

// Everything but the timers' latches and the shift register
void Via::reset () noexcept
{
	for ( const auto event : { &zero1Event, &zero2Event, &underflow2Event, &shift2Event, &shiftEvent } )
		eventScheduler.cancel ( *event );

	outputA = outputB = 0;
	ddrA = ddrB = 0;
	acr = pcr = 0;
	flags = enabled = 0;

	latch1 = 0xFFFF;
	counter2Low = counter2High = 0xFF;
	reload1 = zero2 = getClock ();
	zero1 = 0;
	timer1Pin = true;
	isHighSeparate = false;
	canTimer2Interrupt = false;
	shiftStep = shiftDone;

	if ( isIrqActive )
	{
		isIrqActive = false;
		connection.setIrq ( false, 0 );
	}

	setCa2 ( true );
	setCb2 ( true );

	connection.writePortA ( 0xFF );
	connection.writePortB ( 0xFF );
}
//-----------------------------------------------------------------------------

// The cycle of the CPU's access, and in an event the cycle before: events come after everything in their cycle
event_clock_t Via::getClock () const noexcept
{
	const auto	now = eventScheduler.getTime ( EVENT_CLOCK_PHI2 );

	return eventScheduler.phase () == EVENT_CLOCK_PHI2 ? now : now - 1;
}
//-----------------------------------------------------------------------------

void Via::scheduleAt ( Event& event, const event_clock_t time ) noexcept
{
	eventScheduler.cancel ( event );
	eventScheduler.schedule ( event, unsigned ( time - getClock () ), EVENT_CLOCK_PHI1 );
}
//-----------------------------------------------------------------------------

void Via::updateIrq ( const event_clock_t time ) noexcept
{
	const auto	isActive = ( flags & enabled ) != 0;

	if ( isActive == isIrqActive )
		return;

	isIrqActive = isActive;
	connection.setIrq ( isActive, int ( getClock () + 1 - time ) );
}
//-----------------------------------------------------------------------------

void Via::setFlags ( const int mask, const event_clock_t time ) noexcept
{
	flags |= uint8_t ( mask );
	updateIrq ( time );
}
//-----------------------------------------------------------------------------

void Via::clearFlags ( const int mask ) noexcept
{
	flags &= uint8_t ( ~mask );
	updateIrq ( getClock () );
}
//-----------------------------------------------------------------------------

void Via::setCa2 ( const bool isHigh ) noexcept
{
	ca2 = isHigh;
	connection.setCa2 ( isHigh );
}
//-----------------------------------------------------------------------------

void Via::setCb2 ( const bool isHigh ) noexcept
{
	cb2 = isHigh;
	connection.setCb2 ( isHigh );
}
//-----------------------------------------------------------------------------

void Via::setCa1 ( const bool isHigh ) noexcept
{
	const auto	activeLevel = ( pcr & 0x01 ) != 0;

	if ( isHigh != activeLevel )
		return;

	// The other side has got the byte
	if ( ( pcr & 0x0E ) == 0x08 && ! ca2 )
		setCa2 ( true );

	setFlags ( irqCa1, getClock () + 1 );
}
//-----------------------------------------------------------------------------

uint16_t Via::getTimer1 ( const event_clock_t time ) const noexcept
{
	if ( time < reload1 )
		return uint16_t ( reload1 - time - reloadCycles );

	return uint16_t ( latch1 - ( time - reload1 ) % ( latch1 + reloadCycles ) );
}
//-----------------------------------------------------------------------------

// The timer only gets the new value with the next reload
void Via::setLatch1 ( const uint16_t value ) noexcept
{
	const auto	time = getClock ();

	if ( time >= reload1 )
	{
		const auto	period = latch1 + reloadCycles;

		reload1 += ( 1 + ( time - reload1 ) / period ) * period;
	}

	latch1 = value;
}
//-----------------------------------------------------------------------------

void Via::onZero1 () noexcept
{
	const auto	time = getClock ();

	if ( acr & timer1Repeats )
	{
		zero1 += latch1 + reloadCycles;
		scheduleAt ( zero1Event, zero1 );
	}

	timer1Pin = ! timer1Pin;

	// The interrupt takes a cycle longer than the flag
	setFlags ( irqTimer1, time + 1 );
}
//-----------------------------------------------------------------------------

uint16_t Via::getTimer2 ( const event_clock_t time ) const noexcept
{
	if ( acr & timer2CountsPulses )
		return makeWord ( counter2High, counter2Low );

	const auto	value = uint16_t ( zero2 - time );

	return isHighSeparate ? makeWord ( counter2High, lowByte ( value ) ) : value;
}
//-----------------------------------------------------------------------------

// The low byte counts down from there
void Via::startLow2 ( const event_clock_t time ) noexcept
{
	zero2 = time + counter2Low;
	isHighSeparate = true;

	eventScheduler.cancel ( underflow2Event );
	scheduleAt ( zero2Event, zero2 );
}
//-----------------------------------------------------------------------------

// The low byte is zero, the high byte counts that
void Via::onZero2 () noexcept
{
	const auto	time = getClock ();

	--counter2High;

	// Only once after every write to the high byte
	if ( counter2High == 0xFF && canTimer2Interrupt )
	{
		canTimer2Interrupt = false;
		setFlags ( irqTimer2, time );
	}

	scheduleAt ( underflow2Event, time + 1 );
}
//-----------------------------------------------------------------------------

void Via::onUnderflow2 () noexcept
{
	const auto	time = getClock ();

	auto	next = 0;

	// When it clocks the shift register, the low byte goes back to the latch
	if ( isShiftedByTimer2 ( getShiftMode () ) )
	{
		counter2Low = latch2;
		next = latch2 + reloadCycles;
		scheduleAt ( shift2Event, time + 1 );
	}
	else
	{
		counter2Low = 0xFF;
		next = counter2High != 0xFF ? 0x100 : 0;
	}

	isHighSeparate = next != 0;

	if ( next )
	{
		zero2 += next;
		scheduleAt ( zero2Event, zero2 );
	}
}
//-----------------------------------------------------------------------------

// The CPU has read or written it
void Via::startShifting () noexcept
{
	switch ( getShiftMode () )
	{
		case shiftOff:
			break;

		case shiftOutForever:
			shiftStep &= 15;
			break;

		case shiftInCycles:
		case shiftOutCycles:
			if ( shiftStep == shiftDone )
			{
				shiftStep = 0;
				scheduleAt ( shiftEvent, getClock () + 1 );
			}
			break;

		default:
			if ( shiftStep == shiftDone )
				shiftStep = 0;
			break;
	}
}
//-----------------------------------------------------------------------------

void Via::shift () noexcept
{
	if ( shiftStep >= shiftDone )
		return;

	const auto	isOut = getShiftMode () >= shiftOutForever;
	const auto	isFirstHalf = ( shiftStep & 1 ) == 0;

	if ( isOut && isFirstHalf )
	{
		const auto	bit = shiftRegister >> 7;

		shiftRegister = uint8_t ( shiftRegister << 1 | bit );
		setCb2 ( bit != 0 );
	}
	else if ( ! isOut && ! isFirstHalf )
	{
		// Nothing is connected to CB2 as an input
		shiftRegister = uint8_t ( shiftRegister << 1 | 1 );
	}

	if ( ++shiftStep < shiftDone )
		return;

	if ( getShiftMode () == shiftOutForever )
		shiftStep = 0;
	else
		setFlags ( irqShifter, getClock () );
}
//-----------------------------------------------------------------------------

void Via::onShift () noexcept
{
	shift ();

	if ( shiftStep < shiftDone )
		scheduleAt ( shiftEvent, getClock () + 1 );
}
//-----------------------------------------------------------------------------

// A read or a write
void Via::accessPortA () noexcept
{
	const auto	isCa2Independent = ( pcr & 0x0A ) == 0x02;

	clearFlags ( isCa2Independent ? irqCa1 : irqCa1 | irqCa2 );

	if ( ( pcr & 0x0C ) == 0x08 )
	{
		const auto	isPulse = ( pcr & 0x02 ) != 0;

		setCa2 ( false );

		if ( isPulse )
			setCa2 ( true );
	}
}
//-----------------------------------------------------------------------------

void Via::updatePortB () noexcept
{
	auto	pins = uint8_t ( outputB | ~ddrB );

	if ( acr & timer1OnPin )
		pins = uint8_t ( ( pins & 0x7F ) | ( timer1Pin ? 0x80 : 0 ) );

	connection.writePortB ( pins );
}
//-----------------------------------------------------------------------------

// The shift register goes first
void Via::setCb2FromControl () noexcept
{
	if ( getShiftMode () == shiftOff )
		setCb2 ( ( pcr & 0xE0 ) != 0xC0 );
}
//-----------------------------------------------------------------------------

void Via::writeAuxControl ( const uint8_t value ) noexcept
{
	const auto	time = getClock ();
	const auto	changes = acr ^ value;
	const auto	oldShiftMode = getShiftMode ();
	const auto	newShiftMode = value >> 2 & 7;

	if ( changes & value & timer1OnPin )
		timer1Pin = true;

	auto	mustStart = false;
	auto	startDelay = 0;

	if ( changes & timer2CountsPulses )
	{
		if ( value & timer2CountsPulses )
		{
			// It stops a cycle later. Nothing is connected that has pulses
			const auto	last = uint16_t ( getTimer2 ( time ) - 1 );

			counter2Low = lowByte ( last );
			counter2High = highByte ( last );

			eventScheduler.cancel ( zero2Event );
			isHighSeparate = false;
		}
		else
		{
			mustStart = true;
			startDelay = 1;
		}
	}

	switch ( newShiftMode )
	{
		case shiftOff:
			eventScheduler.cancel ( shiftEvent );
			clearFlags ( irqShifter );
			break;

		case shiftInCycles:
		case shiftOutCycles:
			if ( ! eventScheduler.isPending ( shiftEvent ) )
				scheduleAt ( shiftEvent, time + 3 );
			break;

		default:
			eventScheduler.cancel ( shiftEvent );

			if ( isShiftedByTimer2 ( newShiftMode ) && ! isShiftedByTimer2 ( oldShiftMode ) && ( value & timer2CountsPulses ) == 0 )
				mustStart = true;
			break;
	}

	if ( mustStart && ! eventScheduler.isPending ( zero2Event ) && ! eventScheduler.isPending ( underflow2Event ) )
	{
		const auto	current = getTimer2 ( time );

		counter2Low = lowByte ( current );
		counter2High = highByte ( current );
		startLow2 ( time + startDelay );
	}

	acr = value;
	setCb2FromControl ();
}
//-----------------------------------------------------------------------------

void Via::write ( const uint16_t address, const uint8_t value ) noexcept
{
	const auto	time = getClock ();

	switch ( address & 0x0F )
	{
		case portA:
			accessPortA ();
			[[ fallthrough ]];

		case portAWithoutHandshake:
			outputA = value;
			connection.writePortA ( uint8_t ( outputA | ~ddrA ) );
			break;

		case directionA:
			ddrA = value;
			connection.writePortA ( uint8_t ( outputA | ~ddrA ) );
			break;

		case portB:
			clearFlags ( ( pcr & 0xA0 ) == 0x20 ? irqCb1 : irqCb1 | irqCb2 );

			if ( ( pcr & 0xC0 ) == 0x80 )
			{
				const auto	isPulse = ( pcr & 0x20 ) != 0;

				setCb2 ( false );

				if ( isPulse )
					setCb2 ( true );
			}

			outputB = value;
			updatePortB ();
			break;

		case directionB:
			ddrB = value;
			updatePortB ();
			break;

		case timer1Low:
		case timer1LatchLow:
			setLatch1 ( makeWord ( highByte ( latch1 ), value ) );
			break;

		// The counter shows the new value in the next cycle
		case timer1High:
			setLatch1 ( makeWord ( value, lowByte ( latch1 ) ) );

			zero1 = time + 1 + latch1;
			reload1 = zero1 + reloadCycles;
			scheduleAt ( zero1Event, zero1 );

			timer1Pin = false;
			clearFlags ( irqTimer1 );
			break;

		case timer1LatchHigh:
			setLatch1 ( makeWord ( value, lowByte ( latch1 ) ) );
			clearFlags ( irqTimer1 );
			break;

		case timer2Low:
			latch2 = value;
			break;

		case timer2High:
			counter2Low = latch2;
			counter2High = value;

			if ( ( acr & timer2CountsPulses ) == 0 )
				startLow2 ( time + 1 );

			clearFlags ( irqTimer2 );
			canTimer2Interrupt = true;
			break;

		case shifter:
			shiftRegister = value;
			startShifting ();
			clearFlags ( irqShifter );
			break;

		case auxControl:
			writeAuxControl ( value );
			break;

		case peripheralControl:
			pcr = value;
			setCa2 ( ( pcr & 0x0E ) != 0x0C );
			setCb2FromControl ();
			break;

		case interruptFlags:
			clearFlags ( value );
			break;

		case interruptEnable:
			enabled = uint8_t ( value & 0x80 ? enabled | ( value & 0x7F ) : enabled & ~value );
			updateIrq ( time );
			break;
	}
}
//-----------------------------------------------------------------------------

uint8_t Via::read ( const uint16_t address ) noexcept
{
	const auto	time = getClock ();

	switch ( address & 0x0F )
	{
		case portA:
			accessPortA ();
			[[ fallthrough ]];

		case portAWithoutHandshake:
			return uint8_t ( ( connection.readPortA () & ~ddrA ) | ( outputA & ddrA ) );

		case portB:
		{
			clearFlags ( ( pcr & 0xA0 ) == 0x20 ? irqCb1 : irqCb1 | irqCb2 );

			const auto	value = uint8_t ( ( connection.readPortB () & ~ddrB ) | ( outputB & ddrB ) );

			return acr & timer1OnPin ? uint8_t ( ( value & 0x7F ) | ( timer1Pin ? 0x80 : 0 ) ) : value;
		}

		case directionB:		return ddrB;
		case directionA:		return ddrA;

		case timer1Low:
			clearFlags ( irqTimer1 );
			return lowByte ( getTimer1 ( time ) );

		case timer1High:		return highByte ( getTimer1 ( time ) );
		case timer1LatchLow:	return lowByte ( latch1 );
		case timer1LatchHigh:	return highByte ( latch1 );

		case timer2Low:
			clearFlags ( irqTimer2 );
			return lowByte ( getTimer2 ( time ) );

		case timer2High:		return highByte ( getTimer2 ( time ) );

		case shifter:
			startShifting ();
			clearFlags ( irqShifter );
			return shiftRegister;

		case auxControl:		return acr;
		case peripheralControl:	return pcr;
		case interruptFlags:	return uint8_t ( flags | ( flags & enabled ? 0x80 : 0 ) );
		default:				return uint8_t ( enabled | 0x80 );
	}
}
//-----------------------------------------------------------------------------

}
