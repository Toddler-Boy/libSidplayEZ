/*
* This file is part of libUltra64, based on libsidplayfp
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

#include "Cia.h"

#include "../../Endian.h"
#include "../Machine.h"

namespace libUltra64::c64
{

Cia::Cia ( Machine& _machine, EventScheduler& scheduler, const bool _isFirst ) noexcept
	: machine ( _machine )
	, eventScheduler ( scheduler )
	, isFirst ( _isFirst )
	, timerA ( scheduler, *this, Timer::Name::a )
	, timerB ( scheduler, *this, Timer::Name::b )
	, interruptSource ( scheduler, *this )
	, tod ( scheduler, *this )
	, serialPort ( scheduler, *this )
	, countTimerBEvent ( *this, &Cia::countTimerB )
{
	reset ();
}
//-----------------------------------------------------------------------------

void Cia::setModel ( const CiaModel model ) noexcept
{
	interruptSource.setModel ( model );
	serialPort.setModel ( model );
}
//-----------------------------------------------------------------------------

void Cia::reset () noexcept
{
	regs.fill ( 0 );
	writtenTimerA = 0;

	serialPort.reset ();
	timerA.reset ();
	timerB.reset ();
	interruptSource.reset ();
	tod.reset ();

	eventScheduler.cancel ( countTimerBEvent );
}
//-----------------------------------------------------------------------------

void Cia::poke ( const uint16_t address, const uint8_t value ) noexcept
{
	write ( address & 0x0F, value );

	if ( const auto reg = lowByte ( address ); ( reg == TAL || reg == TAH ) && timerA.getValue () )
		writtenTimerA = timerA.getValue ();
}
//-----------------------------------------------------------------------------

uint8_t Cia::peek ( const uint16_t address ) noexcept
{
	return read ( address & 0x0F );
}
//-----------------------------------------------------------------------------

// The timers can show up on the port
uint8_t Cia::getPortB () const noexcept
{
	auto	value = uint8_t ( regs[ PRB ] | ~regs[ DDRB ] );

	auto show = [ &value ] ( const Timer& timer, const uint8_t control, const int bit )
	{
		if ( control & 0x02 )
			value = uint8_t ( ( value & ~bit ) | ( timer.getPortBit ( control ) ? bit : 0 ) );
	};

	show ( timerA, regs[ CRA ], 0x40 );
	show ( timerB, regs[ CRB ], 0x80 );

	return value;
}
//-----------------------------------------------------------------------------

Controls::Ports Cia::readControls () const noexcept
{
	return machine.getControls ().apply ( { getPortA (), getPortB () } );
}
//-----------------------------------------------------------------------------

void Cia::controlsChanged () noexcept
{
	hasControls = machine.getControls ().areUsed ();
	updateLightpen ();
}
//-----------------------------------------------------------------------------

// It's connected to bit 4 of port B, the fire button of joystick 1
void Cia::updateLightpen () noexcept
{
	machine.setLightpen ( ( ( hasControls ? readControls ().b : getPortB () ) & 0x10 ) != 0 );
}
//-----------------------------------------------------------------------------

uint8_t Cia::read ( const uint8_t reg ) noexcept
{
	for ( auto timer : { &timerA, &timerB } )
	{
		timer->syncWithCpu ();
		timer->wakeUpAfterSyncWithCpu ();
	}

	switch ( reg )
	{
		case PRA:		return hasControls ? readControls ().a : getPortA ();
		case PRB:		return hasControls ? readControls ().b : getPortB ();
		case TAL:		return lowByte ( timerA.getValue () );
		case TAH:		return highByte ( timerA.getValue () );
		case TBL:		return lowByte ( timerB.getValue () );
		case TBH:		return highByte ( timerB.getValue () );

		case TOD_TEN:
		case TOD_SEC:
		case TOD_MIN:
		case TOD_HR:	return tod.read ( reg - TOD_TEN );

		case ICR:		return interruptSource.clear ();
		case CRA:		return uint8_t ( ( regs[ CRA ] & 0xEE ) | ( timerA.getState () & 1 ) );
		case CRB:		return uint8_t ( ( regs[ CRB ] & 0xEE ) | ( timerB.getState () & 1 ) );

		default:		return regs[ reg ];
	}
}
//-----------------------------------------------------------------------------

void Cia::write ( const uint8_t reg, const uint8_t value ) noexcept
{
	timerA.syncWithCpu ();
	timerB.syncWithCpu ();

	const auto	oldValue = regs[ reg ];
	regs[ reg ] = value;

	// Starting a timer resets its flip-flop for the port
	const auto	isStarted = ( value & 1 ) && ! ( oldValue & 1 );

	switch ( reg )
	{
		case PRA:
		case DDRA:
			// The two lines for the video chip's memory are inverted. Port A only gets through to the light pen
			// with a pressed key
			if ( ! isFirst )
				machine.setVideoBank ( uint16_t ( ( ~getPortA () & 3 ) << 14 ) );
			else if ( hasControls )
				updateLightpen ();
			break;

		case PRB:
		case DDRB:
			if ( isFirst )
				updateLightpen ();
			break;

		case TAL:		timerA.latchLow ( value );		break;
		case TAH:		timerA.latchHigh ( value );		break;
		case TBL:		timerB.latchLow ( value );		break;
		case TBH:		timerB.latchHigh ( value );		break;

		case TOD_TEN:
		case TOD_SEC:
		case TOD_MIN:
		case TOD_HR:	tod.write ( reg - TOD_TEN, value );		break;

		case SDR:		serialPort.startSdr ();					break;
		case ICR:		interruptSource.setMask ( value );		break;

		case CRA:
			if ( ( value ^ oldValue ) & 0x40 )
				serialPort.switchDirection ( ( value & 0x40 ) == 0 );

			if ( isStarted )
				timerA.setPortFlipFlop ();

			timerA.setControl ( value );
			break;

		case CRB:
			if ( isStarted )
				timerB.setPortFlipFlop ();

			timerB.setControl ( uint8_t ( value | ( value & 0x40 ) >> 1 ) );
			break;

		default:
			break;
	}

	timerA.wakeUpAfterSyncWithCpu ();
	timerB.wakeUpAfterSyncWithCpu ();
}
//-----------------------------------------------------------------------------

void Cia::interrupt ( const bool state ) noexcept
{
	if ( isFirst )
		machine.setIrq ( state );
	else if ( state )
		machine.triggerNmi ();
}
//-----------------------------------------------------------------------------

void Cia::timerUnderflow ( const Timer::Name timer ) noexcept
{
	if ( timer == Timer::Name::b )
	{
		interruptSource.trigger ( InterruptSource::underflowB );
		return;
	}

	if ( regs[ CRA ] & 0x40 )
		serialPort.handle ();

	interruptSource.trigger ( InterruptSource::underflowA );

	if ( ( regs[ CRB ] & 0x41 ) == 0x41 && timerB.isStarted () )
		eventScheduler.schedule ( countTimerBEvent, 0, EVENT_CLOCK_PHI2 );
}
//-----------------------------------------------------------------------------

void Cia::todAlarm () noexcept
{
	interruptSource.trigger ( InterruptSource::alarm );
}
//-----------------------------------------------------------------------------

void Cia::serialPortDone () noexcept
{
	interruptSource.trigger ( InterruptSource::serialPort );
}
//-----------------------------------------------------------------------------

}
