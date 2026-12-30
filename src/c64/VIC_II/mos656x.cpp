/*
* This file is part of libsidplayfp, a SID player engine.
*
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

// References below are from:
//     The MOS 6567/6569 video controller (VIC-II)
//     and its application in the Commodore 64
//     http://www.uni-mainz.de/~bauec002/VIC-Article.gz
//
// MOS 6572 info taken from http://solidstate.com.ar/wp/?p=200
// MOS 6573 info taken from http://csdb.dk/forums/?roomid=11&topicid=123713

#include "mos656x.h"

#include <bit>
#include <cstdint>

namespace libsidplayfp
{

const unsigned int VICII_SCREEN_TEXTCOLS = 40;

// The cycles the clock functions stop at without sprites
constexpr auto	idlePAL = 0b11'1100'0000'0000'0000'0000'0000'0000'0000'0000'0000'1100'1000'0000'0011ull;
constexpr auto	idleNTSC = idlePAL | 1ull << 58;

const MOS656X::model_data_t MOS656X::modelData[] =
{
	{262, 64, &MOS656X::clockOldNTSC, idlePAL},	// Old NTSC (MOS6567R56A)
	{263, 65, &MOS656X::clockNTSC, idleNTSC},	// NTSC-M   (MOS6567R8)
	{312, 63, &MOS656X::clockPAL, idlePAL},		// PAL-B    (MOS6569R1, MOS6569R3)
	{312, 65, &MOS656X::clockNTSC, idleNTSC},	// PAL-N    (MOS6572)
	{263, 65, &MOS656X::clockNTSC, idleNTSC},	// PAL-M    (MOS6573)
};

const char* MOS656X::credits ()
{
	return
		"MOS6567/6569/6572/6573 (VIC II) Emulation:\n"
		"\tCopyright (C) 2001 Simon White\n"
		"\tCopyright (C) 2007-2010 Antti Lankila\n"
		"\tCopyright (C) 2009-2014 VICE Project\n"
		"\tCopyright (C) 2011-2021 Leandro Nini\n";
}
//-----------------------------------------------------------------------------

MOS656X::MOS656X ( EventScheduler& scheduler )
	: Event ( "VIC Raster" )
	, eventScheduler ( scheduler )
	, sprites ( regs )
	, badLineStateChangeEvent ( "Update AEC signal", *this, &MOS656X::badLineStateChange )
	, rasterYIRQEdgeDetectorEvent ( "RasterY changed", *this, &MOS656X::rasterYIRQEdgeDetector )
	, lightpenTriggerEvent ( "Trigger lightpen", *this, &MOS656X::lightpenTrigger )
{
	chip ( model_t::MOS6569 );
}
//-----------------------------------------------------------------------------

void MOS656X::reset () noexcept
{
	irqFlags = 0;
	irqMask = 0;
	yscroll = 0;
	rasterY = maxRasters - 1;
	lineCycle = 0;
	areBadLinesEnabled = false;
	isBadLine = false;
	isForcedBadLine = false;
	rasterYIRQCondition = false;
	rasterClk = 0;
	vblanking = false;
	lpAsserted = false;
	isAsleep = false;

	std::fill ( std::begin ( regs ), std::end ( regs ), 0 );

	lp.reset ();
	sprites.reset ();

	eventScheduler.cancel ( *this );
	eventScheduler.schedule ( *this, 0, EVENT_CLOCK_PHI1 );
}
//-----------------------------------------------------------------------------

void MOS656X::chip ( model_t model ) noexcept
{
	const auto	model_idx = static_cast<std::underlying_type_t<model_t>>( model );

	maxRasters = modelData[ model_idx ].rasterLines;
	cyclesPerLine = modelData[ model_idx ].cyclesPerLine;
	clock = modelData[ model_idx ].clock;
	idleCycles = modelData[ model_idx ].idleCycles;
	lastIdleCycle = unsigned ( std::bit_width ( idleCycles ) ) - 1;

	lp.setScreenSize ( maxRasters, cyclesPerLine );

	reset ();
}
//-----------------------------------------------------------------------------

uint8_t MOS656X::read ( uint8_t addr ) noexcept
{
	addr &= 0x3f;

	// Sync up timers
	sync ();

	switch ( addr )
	{
		case 0x11:
			// Control register 1
			return ( regs[ addr ] & 0x7f ) | ( ( rasterY & 0x100 ) >> 1 );
		case 0x12:
			// Raster counter
			return rasterY & 0xff;
		case 0x13:
			return lp.getX ();
		case 0x14:
			return lp.getY ();
		case 0x19:
			// Interrupt Pending Register
			return irqFlags | 0x70;
		case 0x1a:
			// Interrupt Mask Register
			return irqMask | 0xf0;
		default:
			// for addresses < $20 read from register directly
			if ( addr < 0x20 )
				return regs[ addr ];
			// for addresses < $2f set bits of high nibble to 1
			if ( addr < 0x2f )
				return regs[ addr ] | 0xf0;
			// for addresses >= $2f return $ff
			return 0xff;
	}
}
//-----------------------------------------------------------------------------

void MOS656X::write ( uint8_t addr, uint8_t data ) noexcept
{
	addr &= 0x3f;

	// What this cycle did before the write still goes by the old values
	if ( isAsleep )
		wakeUp ( now () );

	regs[ addr ] = data;

	// Sync up timers
	sync ();

	switch ( addr )
	{
		case 0x11: // Control register 1
		{
			const auto	oldYscroll = yscroll;
			yscroll = data & 0x7;

			// This is the funniest part... handle bad line tricks.
			const auto	wasBadLinesEnabled = areBadLinesEnabled;

			if ( rasterY == FIRST_DMA_LINE && lineCycle == 0 )
				areBadLinesEnabled = readDEN ();

			if ( oldRasterY () == FIRST_DMA_LINE && readDEN () )
				areBadLinesEnabled = true;

			if (	( oldYscroll != yscroll || areBadLinesEnabled != wasBadLinesEnabled )
				&&	( rasterY >= FIRST_DMA_LINE )
				&&	( rasterY <= LAST_DMA_LINE ) )
			{
				// Check whether bad line state has changed.
				const bool	wasBadLine = wasBadLinesEnabled && ( oldYscroll == ( rasterY & 7 ) );
				const bool	nowBadLine = areBadLinesEnabled && ( yscroll == ( rasterY & 7 ) );

				if ( nowBadLine != wasBadLine )
				{
					const bool oldBadLine = isBadLine;

					if ( wasBadLine )
					{
						if ( lineCycle < FETCH_CYCLE )
						{
							isBadLine = false;
						}
					}
					else
					{
						// Bad line may be generated during fetch interval
						//   (FETCH_CYCLE <= lineCycle < FETCH_CYCLE + VICII_SCREEN_TEXTCOLS + 3)
						// or outside the fetch interval but before raster ycounter is incremented
						//   (lineCycle <= FETCH_CYCLE + VICII_SCREEN_TEXTCOLS + 6)
						if ( lineCycle <= FETCH_CYCLE + VICII_SCREEN_TEXTCOLS + 6 )
						{
							isBadLine = true;
							isForcedBadLine = true;
						}
					}

					if ( isBadLine != oldBadLine )
						eventScheduler.schedule ( badLineStateChangeEvent, 0, EVENT_CLOCK_PHI1 );
				}
			}
		}
		// fall-through

		case 0x12: // Raster counter
			// check raster Y irq condition changes at the next PHI1
			eventScheduler.schedule ( rasterYIRQEdgeDetectorEvent, 0, EVENT_CLOCK_PHI1 );
			break;

		case 0x17:
			sprites.lineCrunch ( data, lineCycle );
			break;

		case 0x19:
			// VIC Interrupt Flag Register
			irqFlags &= ( ~data & 0x0f ) | 0x80;
			handleIrqState ();
			break;

		case 0x1a:
			// IRQ Mask Register
			irqMask = data & 0x0f;
			handleIrqState ();
			break;
	}
}
//-----------------------------------------------------------------------------

void MOS656X::handleIrqState () noexcept
{
	// signal an IRQ unless we already signaled it
	if ( ( irqFlags & irqMask & 0x0f ) != 0 )
	{
		if ( ( irqFlags & 0x80 ) == 0 )
		{
			interrupt ( true );
			irqFlags |= 0x80;
		}
	}
	else
	{
		if ( ( irqFlags & 0x80 ) != 0 )
		{
			interrupt ( false );
			irqFlags &= 0x7f;
		}
	}
}
//-----------------------------------------------------------------------------

void MOS656X::event () noexcept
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

unsigned int MOS656X::step () noexcept
{
	const auto	cycles = now () - rasterClk;

	if ( ! cycles )
		return 1;

	// Update x raster
	rasterClk += cycles;
	lineCycle += (unsigned int)cycles;
	lineCycle %= cyclesPerLine;

	return (unsigned int)( this->*clock )( );
}
//-----------------------------------------------------------------------------

void MOS656X::wakeUp ( const event_clock_t time ) noexcept
{
	isAsleep = false;

	auto idleUpTo = [ this ] ( const unsigned int cycle )	{	return idleCycles & ( ~0ull >> ( 63u - std::min ( cycle, 63u ) ) );	};

	const auto	cycle = lineCycle + (unsigned int)( time - rasterClk );
	const auto	lines = cycle / cyclesPerLine;
	const auto	passed = idleUpTo ( cycle % cyclesPerLine );

	// The last event left out
	const auto	newCycle = unsigned ( std::bit_width ( passed ) ) - 1;

	if ( ! lines && newCycle <= lineCycle )
		return;

	if ( eventScheduler.isCounting () )
		eventScheduler.countSkipped ( unsigned ( lines * std::popcount ( idleCycles ) + std::popcount ( passed ) - std::popcount ( idleUpTo ( lineCycle ) ) ) );

	rasterClk += event_clock_t ( lines * cyclesPerLine + newCycle ) - event_clock_t ( lineCycle );
	rasterY += lines;
	lineCycle = newCycle;

	// It can sleep from the end of a bad line, but never up to another one
	if ( lines )
		isBadLine = false;
}
//-----------------------------------------------------------------------------

event_clock_t MOS656X::clockPAL () noexcept
{
	event_clock_t delay = 1;

	switch ( lineCycle )
	{
		case 0:
			checkVblank ();
			endDma<2> ();
			break;

		case 1:
			vblank ();
			startDma<5> ();

			// No sprites before next compulsory cycle
			if ( !sprites.isDma ( 0xf8 ) )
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

			delay = sprites.isDma ( 0xc0 ) ? 2 : 5;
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
			sprites.checkDma ( rasterY, regs );    // Phi1
			sprites.checkExp ();                 // Phi2
			startDma<0> ();
			break;

		case 56:
			startDma<1> ();
			break;

		case 57:
			sprites.checkDisplay ();

			// No sprites before next compulsory cycle
			if ( !sprites.isDma ( 0x1f ) )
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

event_clock_t MOS656X::clockNTSC () noexcept
{
	event_clock_t delay = 1;

	switch ( lineCycle )
	{
		case 0:
			checkVblank ();
			startDma<5> ();
			break;

		case 1:
			vblank ();
			endDma<3> ();

			// No sprites before next compulsory cycle
			if ( !sprites.isDma ( 0xf0 ) )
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

			delay = sprites.isDma ( 0xc0 ) ? 2 : 6;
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
			sprites.checkDma ( rasterY, regs );    // Phi1
			sprites.checkExp ();                 // Phi2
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

			// No sprites before next compulsory cycle
			if ( !sprites.isDma ( 0x1f ) )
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

event_clock_t MOS656X::clockOldNTSC () noexcept
{
	event_clock_t delay = 1;

	switch ( lineCycle )
	{
		case 0:
			checkVblank ();
			endDma<2> ();
			break;

		case 1:
			vblank ();
			startDma<5> ();

			// No sprites before next compulsory cycle
			if ( !sprites.isDma ( 0xf8 ) )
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

			delay = sprites.isDma ( 0xc0 ) ? 2 : 5;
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
			sprites.checkDma ( rasterY, regs );    // Phi1
			sprites.checkExp ();                 // Phi2
			startDma<0> ();
			break;

		case 56:
			sprites.checkDma ( rasterY, regs );
			startDma<0> ();
			break;

		case 57:
			sprites.checkDisplay ();
			startDma<1> ();

			// No sprites before next compulsory cycle
			delay = sprites.isDma ( 0x1f ) ? 2 : 7;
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

void MOS656X::triggerLightpen () noexcept
{
	lpAsserted = true;

	eventScheduler.schedule ( lightpenTriggerEvent, 1 );
}
//-----------------------------------------------------------------------------

void MOS656X::clearLightpen () noexcept
{
	lpAsserted = false;
}
//-----------------------------------------------------------------------------

}
