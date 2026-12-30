/*
* This file is part of libUltra64, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2021 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2009-2014 VICE Project
* Copyright 2007-2010 Antti Lankila
* Copyright 2001 Simon White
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

#include "Vic.h"

#include <bit>

#include "../Machine.h"

// The chip: http://www.uni-mainz.de/~bauec002/VIC-Article.gz
// MOS 6572: http://solidstate.com.ar/wp/?p=200
// MOS 6573: http://csdb.dk/forums/?roomid=11&topicid=123713

namespace libUltra64::c64
{

// The cycles the clock functions stop at without sprites
constexpr auto	idlePAL = 0b11'1100'0000'0000'0000'0000'0000'0000'0000'0000'0000'1100'1000'0000'0011ull;
constexpr auto	idleNTSC = idlePAL | 1ull << 58;

// In the order of Model
const Vic::ModelData	Vic::modelData[] =
{
	{	262,	64,	&Vic::clockOldNTSC,	idlePAL		},
	{	263,	65,	&Vic::clockNTSC,	idleNTSC	},
	{	312,	63,	&Vic::clockPAL,		idlePAL		},
	{	312,	65,	&Vic::clockNTSC,	idleNTSC	},
	{	263,	65,	&Vic::clockNTSC,	idleNTSC	},
};
//-----------------------------------------------------------------------------

Vic::Vic ( Machine& _machine, EventScheduler& scheduler ) noexcept
	: eventScheduler ( scheduler )
	, machine ( _machine )
	, sprites ( regs )
	, badLineStateChangeEvent ( *this, &Vic::badLineStateChange )
	, rasterIrqEdgeDetectorEvent ( *this, &Vic::rasterIrqEdgeDetector )
	, lightpenTriggerEvent ( *this, &Vic::lightpenTrigger )
{
	setModel ( Model::mos6569 );
}
//-----------------------------------------------------------------------------

void Vic::setModel ( const Model model ) noexcept
{
	const auto&	newModel = modelData[ size_t ( model ) ];

	numLines = newModel.numLines;
	cyclesPerLine = newModel.cyclesPerLine;
	clock = newModel.clock;
	idleCycles = newModel.idleCycles;
	lastIdleCycle = unsigned ( std::bit_width ( idleCycles ) ) - 1;

	lightpen.setScreenSize ( numLines, cyclesPerLine );

	reset ();
}
//-----------------------------------------------------------------------------

void Vic::reset () noexcept
{
	irqFlags = 0;
	irqMask = 0;
	yScroll = 0;
	rasterY = numLines - 1;
	lineCycle = 0;
	areBadLinesEnabled = false;
	isBadLine = false;
	isForcedBadLine = false;
	isIrqLine = false;
	rasterClock = 0;
	isFrameEnd = false;
	isLightpenLow = false;
	isAsleep = false;

	std::ranges::fill ( regs, 0 );

	lightpen.reset ();
	sprites.reset ();

	eventScheduler.cancel ( *this );
	eventScheduler.schedule ( *this, 0, EVENT_CLOCK_PHI1 );
}
//-----------------------------------------------------------------------------

void Vic::triggerLightpen () noexcept
{
	if ( isLightpenLow )
		return;

	isLightpenLow = true;

	eventScheduler.schedule ( lightpenTriggerEvent, 1 );
}
//-----------------------------------------------------------------------------

void Vic::clearLightpen () noexcept
{
	isLightpenLow = false;
}
//-----------------------------------------------------------------------------

void Vic::setBA ( const bool state ) noexcept
{
	machine.setBusAvailable ( state );
}
//-----------------------------------------------------------------------------

uint8_t Vic::read ( const uint8_t reg ) noexcept
{
	sync ();

	switch ( reg )
	{
		case 0x11:	return ( regs[ reg ] & 0x7F ) | ( ( rasterY & 0x100 ) >> 1 );
		case 0x12:	return rasterY & 0xFF;
		case 0x13:	return lightpen.getX ();
		case 0x14:	return lightpen.getY ();
		case 0x19:	return irqFlags | 0x70;
		case 0x1A:	return irqMask | 0xF0;
	}

	if ( reg < 0x20 )
		return regs[ reg ];

	// The colors only have 4 bits
	if ( reg < 0x2F )
		return regs[ reg ] | 0xF0;

	return 0xFF;
}
//-----------------------------------------------------------------------------

void Vic::write ( const uint8_t reg, const uint8_t value ) noexcept
{
	// What this cycle did before the write still goes by the old values
	if ( isAsleep )
		wakeUp ( now () );

	regs[ reg ] = value;

	sync ();

	switch ( reg )
	{
		case 0x11:
		{
			const auto	oldYScroll = yScroll;
			yScroll = value & 0x7;

			// A tune can make a line a bad one in the middle of it, or stop it from being one
			const auto	wereBadLinesEnabled = areBadLinesEnabled;

			if ( rasterY == firstDmaLine && lineCycle == 0 )
				areBadLinesEnabled = isDisplayEnabled ();

			if ( getPreviousLine () == firstDmaLine && isDisplayEnabled () )
				areBadLinesEnabled = true;

			if ( ( oldYScroll != yScroll || areBadLinesEnabled != wereBadLinesEnabled ) && rasterY >= firstDmaLine && rasterY <= lastDmaLine )
			{
				const auto	hadCondition = wereBadLinesEnabled && oldYScroll == ( rasterY & 7 );
				const auto	hasCondition = areBadLinesEnabled && yScroll == ( rasterY & 7 );

				if ( hasCondition != hadCondition )
				{
					// The fetch of 40 columns starts 3 cycles after BA goes low. A line can become a bad one until the
					// row counter moves on, that's 3 cycles after the fetch
					constexpr auto	lastCycle = fetchCycle + 40 + 6;

					const auto	wasBadLine = isBadLine;

					if ( hadCondition )
					{
						if ( lineCycle < fetchCycle )
							isBadLine = false;
					}
					else if ( lineCycle <= lastCycle )
					{
						isBadLine = true;
						isForcedBadLine = true;
					}

					if ( isBadLine != wasBadLine )
						eventScheduler.schedule ( badLineStateChangeEvent, 0, EVENT_CLOCK_PHI1 );
				}
			}
		}
		[[ fallthrough ]];

		case 0x12:
			eventScheduler.schedule ( rasterIrqEdgeDetectorEvent, 0, EVENT_CLOCK_PHI1 );
			break;

		case 0x17:
			sprites.lineCrunch ( value, lineCycle );
			break;

		case 0x19:
			irqFlags &= ( ~value & 0x0F ) | 0x80;
			handleIrqState ();
			break;

		case 0x1A:
			irqMask = value & 0x0F;
			handleIrqState ();
			break;
	}
}
//-----------------------------------------------------------------------------

// Bit 7 of the flags is the state of the IRQ line
void Vic::handleIrqState () noexcept
{
	if ( ( irqFlags & irqMask & 0x0F ) != 0 )
	{
		if ( ( irqFlags & 0x80 ) == 0 )
		{
			machine.setIrq ( true );
			irqFlags |= 0x80;
		}
	}
	else
	{
		if ( ( irqFlags & 0x80 ) != 0 )
		{
			machine.setIrq ( false );
			irqFlags &= 0x7F;
		}
	}
}
//-----------------------------------------------------------------------------

void Vic::event () noexcept
{
	// This event has yet to do its own part
	if ( isAsleep )
		wakeUp ( now () - 1 );

	auto	delay = step ();

	if ( const auto quiet = quietCycles (); quiet > delay && eventScheduler.canSkip ( quiet ) )
	{
		delay = quiet;
		isAsleep = true;
	}

	scheduleNext ( delay );
}
//-----------------------------------------------------------------------------

unsigned Vic::step () noexcept
{
	const auto	cycles = now () - rasterClock;

	if ( ! cycles )
		return 1;

	rasterClock += cycles;
	lineCycle += unsigned ( cycles );
	lineCycle %= cyclesPerLine;

	return unsigned ( ( this->*clock ) () );
}
//-----------------------------------------------------------------------------

void Vic::wakeUp ( const event_clock_t time ) noexcept
{
	isAsleep = false;

	auto idleUpTo = [ this ] ( const unsigned cycle )	{	return idleCycles & ( ~0ull >> ( 63u - std::min ( cycle, 63u ) ) );	};

	const auto	cycle = lineCycle + unsigned ( time - rasterClock );
	const auto	lines = cycle / cyclesPerLine;
	const auto	passed = idleUpTo ( cycle % cyclesPerLine );

	// The last event left out
	const auto	newCycle = unsigned ( std::bit_width ( passed ) ) - 1;

	if ( ! lines && newCycle <= lineCycle )
		return;

	if ( eventScheduler.isCounting () )
		eventScheduler.countSkipped ( unsigned ( lines * std::popcount ( idleCycles ) + std::popcount ( passed ) - std::popcount ( idleUpTo ( lineCycle ) ) ) );

	rasterClock += event_clock_t ( lines * cyclesPerLine + newCycle ) - event_clock_t ( lineCycle );
	rasterY += lines;
	lineCycle = newCycle;

	// It can sleep from the end of a bad line, but never up to another one
	if ( lines )
		isBadLine = false;
}
//-----------------------------------------------------------------------------

event_clock_t Vic::clockPAL () noexcept
{
	auto	delay = event_clock_t ( 1 );

	switch ( lineCycle )
	{
		case 0:
			checkVblank ();
			endDma<2> ();
			break;

		case 1:
			vblank ();
			startDma<5> ();

			// Without these sprites nothing happens before that
			if ( ! sprites.isDma ( 0xF8 ) )
				delay = 10;
			break;

		case 2:
			endDma<3> ();
			break;

		case 3:
			startDma<6> ();
			break;

		case 4:
			endDma<4> ();
			break;

		case 5:
			startDma<7> ();
			break;

		case 6:
			endDma<5> ();

			delay = sprites.isDma ( 0xC0 ) ? 2 : 5;
			break;

		case 7:
			break;

		case 8:
			endDma<6> ();

			delay = 2;
			break;

		case 9:
			break;

		case 10:
			endDma<7> ();
			break;

		case 11:
			startBadline ();

			delay = 3;
			break;

		case 12:
			delay = 2;
			break;

		case 13:
			break;

		case 14:
			sprites.updateMc ();
			break;

		case 15:
			sprites.updateMcBase ();

			delay = 39;
			break;

		case 54:
			sprites.checkDma ( rasterY, regs );
			startDma<0> ();
			break;

		case 55:
			sprites.checkDma ( rasterY, regs );	// PHI1
			sprites.checkExpansion ();			// PHI2
			startDma<0> ();
			break;

		case 56:
			startDma<1> ();
			break;

		case 57:
			sprites.checkDisplay ();

			// Without these sprites nothing happens before that
			if ( ! sprites.isDma ( 0x1F ) )
				delay = 6;
			break;

		case 58:
			startDma<2> ();
			break;

		case 59:
			endDma<0> ();
			break;

		case 60:
			startDma<3> ();
			break;

		case 61:
			endDma<1> ();
			break;

		case 62:
			startDma<4> ();
			break;

		default:
			delay = 54 - lineCycle;
	}

	return delay;
}
//-----------------------------------------------------------------------------

event_clock_t Vic::clockNTSC () noexcept
{
	auto	delay = event_clock_t ( 1 );

	switch ( lineCycle )
	{
		case 0:
			checkVblank ();
			startDma<5> ();
			break;

		case 1:
			vblank ();
			endDma<3> ();

			// Without these sprites nothing happens before that
			if ( ! sprites.isDma ( 0xF0 ) )
				delay = 10;
			break;

		case 2:
			startDma<6> ();
			break;

		case 3:
			endDma<4> ();
			break;

		case 4:
			startDma<7> ();
			break;

		case 5:
			endDma<5> ();

			delay = sprites.isDma ( 0xC0 ) ? 2 : 6;
			break;

		case 6:
			break;

		case 7:
			endDma<6> ();

			delay = 2;
			break;

		case 8:
			break;

		case 9:
			endDma<7> ();

			delay = 2;
			break;

		case 10:
			break;

		case 11:
			startBadline ();

			delay = 3;
			break;

		case 12:
			delay = 2;
			break;

		case 13:
			break;

		case 14:
			sprites.updateMc ();
			break;

		case 15:
			sprites.updateMcBase ();

			delay = 39;
			break;

		case 54:
			setBA ( true );
			break;

		case 55:
			sprites.checkDma ( rasterY, regs );	// PHI1
			sprites.checkExpansion ();			// PHI2
			startDma<0> ();
			break;

		case 56:
			sprites.checkDma ( rasterY, regs );
			startDma<0> ();
			break;

		case 57:
			startDma<1> ();
			break;

		case 58:
			sprites.checkDisplay ();

			// Without these sprites nothing happens before that
			if ( ! sprites.isDma ( 0x1F ) )
				delay = 7;
			break;

		case 59:
			startDma<2> ();
			break;

		case 60:
			endDma<0> ();
			break;

		case 61:
			startDma<3> ();
			break;

		case 62:
			endDma<1> ();
			break;

		case 63:
			startDma<4> ();
			break;

		case 64:
			endDma<2> ();
			break;

		default:
			delay = 54 - lineCycle;
	}

	return delay;
}
//-----------------------------------------------------------------------------

event_clock_t Vic::clockOldNTSC () noexcept
{
	auto	delay = event_clock_t ( 1 );

	switch ( lineCycle )
	{
		case 0:
			checkVblank ();
			endDma<2> ();
			break;

		case 1:
			vblank ();
			startDma<5> ();

			// Without these sprites nothing happens before that
			if ( ! sprites.isDma ( 0xF8 ) )
				delay = 10;
			break;

		case 2:
			endDma<3> ();
			break;

		case 3:
			startDma<6> ();
			break;

		case 4:
			endDma<4> ();
			break;

		case 5:
			startDma<7> ();
			break;

		case 6:
			endDma<5> ();

			delay = sprites.isDma ( 0xC0 ) ? 2 : 5;
			break;

		case 7:
			break;

		case 8:
			endDma<6> ();

			delay = 2;
			break;

		case 9:
			break;

		case 10:
			endDma<7> ();
			break;

		case 11:
			startBadline ();

			delay = 3;
			break;

		case 12:
			delay = 2;
			break;

		case 13:
			break;

		case 14:
			sprites.updateMc ();
			break;

		case 15:
			sprites.updateMcBase ();

			delay = 39;
			break;

		case 54:
			setBA ( true );
			break;

		case 55:
			sprites.checkDma ( rasterY, regs );	// PHI1
			sprites.checkExpansion ();			// PHI2
			startDma<0> ();
			break;

		case 56:
			sprites.checkDma ( rasterY, regs );
			startDma<0> ();
			break;

		case 57:
			sprites.checkDisplay ();
			startDma<1> ();

			// Without these sprites nothing happens before that
			delay = sprites.isDma ( 0x1F ) ? 2 : 7;
			break;

		case 58:
			break;

		case 59:
			startDma<2> ();
			break;

		case 60:
			endDma<0> ();
			break;

		case 61:
			startDma<3> ();
			break;

		case 62:
			endDma<1> ();
			break;

		case 63:
			startDma<4> ();
			break;

		default:
			delay = 54 - lineCycle;
	}

	return delay;
}
//-----------------------------------------------------------------------------

}
