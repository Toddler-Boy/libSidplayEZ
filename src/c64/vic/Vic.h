#pragma once
/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2020 Leandro Nini <drfiemost@users.sourceforge.net>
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

#include <algorithm>
#include <cstdint>

#include "../../EventCallback.h"
#include "../../EventScheduler.h"
#include "../Bank.h"
#include "Lightpen.h"
#include "Sprites.h"

namespace libUltraSID::c64
{

class Machine;

/**
* The video chip without its picture: the raster counter, the interrupts, and the cycles in which it takes
* the bus from the CPU
*/
class Vic final : private Event, public Bank
{
public:
	enum class Model : uint8_t
	{
		mos6567R56A,	// old NTSC
		mos6567R8,		// NTSC-M
		mos6569,		// PAL-B
		mos6572,		// PAL-N
		mos6573,		// PAL-M
	};

	Vic ( Machine& machine, EventScheduler& scheduler ) noexcept;

	void setModel ( Model model ) noexcept;
	void reset () noexcept;

	void poke ( const uint16_t address, const uint8_t value ) noexcept override	{	write ( address & 0x3F, value );	}
	[[ nodiscard ]] uint8_t peek ( const uint16_t address ) noexcept override	{	return read ( address & 0x3F );		}

	// The light pen's line goes low and high
	void triggerLightpen () noexcept;
	void clearLightpen () noexcept;

private:
	// Does what's due in this cycle, returns how many there are until the next one with work
	using ClockFunction = event_clock_t ( Vic::* ) ();

	struct ModelData
	{
		unsigned		numLines;
		unsigned		cyclesPerLine;
		ClockFunction	clock;
		uint64_t		idleCycles;
	};

	static const ModelData	modelData[];

	// Bits of the interrupt register
	static constexpr auto	irqRaster = 0x01;
	static constexpr auto	irqLightpen = 0x08;

	// Bad lines are only possible in between
	static constexpr auto	firstDmaLine = 0x30u;
	static constexpr auto	lastDmaLine = 0xF7u;

	// The VIC takes the bus here in a bad line
	static constexpr auto	fetchCycle = 11u;

	ClockFunction	clock;

	// The time of the last step
	event_clock_t	rasterClock;

	EventScheduler&	eventScheduler;
	Machine&		machine;

	unsigned	cyclesPerLine;

	// One bit for each cycle of a line that has an event even when no sprite is active
	uint64_t	idleCycles;
	unsigned	lastIdleCycle;

	unsigned	numLines;

	// Where the beam is
	unsigned	lineCycle;
	unsigned	rasterY;

	unsigned	yScroll;

	// For this frame
	bool	areBadLinesEnabled;
	bool	isBadLine;

	// Made one by a register write, it can hold the bus past the usual cycle then
	bool	isForcedBadLine;

	// The raster interrupt comes when this becomes true
	bool	isIrqLine;

	// The next cycle starts a new frame
	bool	isFrameEnd;

	bool	isLightpenLow;

	uint8_t	irqFlags;
	uint8_t	irqMask;

	// Nothing happens before the next event but line changes
	bool	isAsleep = false;

	Lightpen	lightpen;
	Sprites		sprites;

	uint8_t	regs[ 0x40 ];

	EventCallback<Vic>	badLineStateChangeEvent;
	EventCallback<Vic>	rasterIrqEdgeDetectorEvent;
	EventCallback<Vic>	lightpenTriggerEvent;

	void event () noexcept override;

	// Up to the current cycle, returns how many there are to the next event
	unsigned step () noexcept;

	event_clock_t clockPAL () noexcept;
	event_clock_t clockNTSC () noexcept;
	event_clock_t clockOldNTSC () noexcept;

	[[ nodiscard ]] uint8_t read ( uint8_t reg ) noexcept;
	void write ( uint8_t reg, uint8_t value ) noexcept;

	void setBA ( bool state ) noexcept;
	void handleIrqState () noexcept;

	void badLineStateChange () noexcept	{	setBA ( ! isBadLine );	}

	void rasterIrqEdgeDetector () noexcept
	{
		const auto	wasIrqLine = isIrqLine;

		isIrqLine = rasterY == getIrqLine ();

		if ( ! wasIrqLine && isIrqLine )
			activateIrqFlag ( irqRaster );
	}

	void lightpenTrigger () noexcept
	{
		sync ();

		if ( lightpen.trigger ( lineCycle, rasterY ) )
			activateIrqFlag ( irqLightpen );
	}

	void activateIrqFlag ( const int flag ) noexcept
	{
		irqFlags |= flag;
		handleIrqState ();
	}

	[[ nodiscard ]] sidinline event_clock_t now () const noexcept		{	return eventScheduler.getTime ( eventScheduler.phase () );	}

	[[ nodiscard ]] unsigned getIrqLine () const noexcept				{	return regs[ 0x12 ] + ( ( regs[ 0x11 ] & 0x80 ) << 1 );		}
	[[ nodiscard ]] sidinline unsigned getPreviousLine () const noexcept	{	return ( rasterY > 0 ? rasterY : numLines ) - 1;		}

	// The DEN bit
	[[ nodiscard ]] sidinline bool isDisplayEnabled () const noexcept	{	return ( regs[ 0x11 ] & 0x10 ) != 0;						}

	[[ nodiscard ]] sidinline bool hasBadLineCondition () const noexcept
	{
		return areBadLinesEnabled && rasterY >= firstDmaLine && rasterY <= lastDmaLine && ( rasterY & 7 ) == yScroll;
	}

	// The next line that has to do more at its start than to raise the line counter
	[[ nodiscard ]] sidinline unsigned nextBusyLine () const noexcept
	{
		const auto	next = rasterY + 1;
		const auto	irqLine = getIrqLine ();

		auto	busy = numLines;

		// The one after it has to end the condition
		if ( irqLine >= rasterY )
			busy = std::min ( busy, std::max ( irqLine, next ) );

		// The display enable bit is checked in the first line and at its end
		if ( rasterY <= firstDmaLine )
			busy = std::min ( busy, std::max ( firstDmaLine, next ) );
		else if ( areBadLinesEnabled )
			busy = std::min ( { busy, next + ( ( yScroll - next ) & 7 ), lastDmaLine + 1 } );

		return busy;
	}

	// How long nothing happens, 0 = it could be right in the next cycle
	[[ nodiscard ]] sidinline unsigned quietCycles () const noexcept
	{
		// The CPU gets the bus back here
		constexpr auto	fetchEnd = 54u;

		if ( isFrameEnd || isForcedBadLine || ( lineCycle > 1 && lineCycle < fetchCycle ) || lineCycle > lastIdleCycle || ! sprites.areIdle () )
			return 0;

		if ( isBadLine && lineCycle < fetchEnd )
			return ( lineCycle < fetchCycle ? fetchCycle : fetchEnd ) - lineCycle;

		return ( nextBusyLine () - rasterY ) * cyclesPerLine - lineCycle;
	}

	// Does what the events up to that time would have done, had they not been left out
	void wakeUp ( event_clock_t time ) noexcept;

	sidinline void sync () noexcept
	{
		if ( isAsleep )
			wakeUp ( now () );

		eventScheduler.cancel ( *this );
		scheduleNext ( step () );
	}

	sidinline void scheduleNext ( const unsigned delay ) noexcept	{	eventScheduler.schedule ( *this, delay - eventScheduler.phase (), EVENT_CLOCK_PHI1 );	}

	// The first cycle of a line. The last one of the frame goes on for another cycle, vblank () ends it
	sidinline void checkVblank () noexcept
	{
		if ( rasterY == numLines - 1 )
			isFrameEnd = true;

		// The display can be enabled anywhere in the first line, this is the last chance
		if ( rasterY == firstDmaLine && ! areBadLinesEnabled && isDisplayEnabled () )
			areBadLinesEnabled = true;

		if ( rasterY == lastDmaLine )
			areBadLinesEnabled = false;

		isBadLine = false;
		isForcedBadLine = false;

		if ( ! isFrameEnd )
		{
			rasterY++;
			rasterIrqEdgeDetector ();

			if ( rasterY == firstDmaLine && ! areBadLinesEnabled )
				areBadLinesEnabled = isDisplayEnabled ();
		}

		if ( hasBadLineCondition () )
			isBadLine = true;
	}

	sidinline void vblank () noexcept
	{
		if ( isFrameEnd )
		{
			isFrameEnd = false;
			rasterY = 0;
			rasterIrqEdgeDetector ();
			lightpen.untrigger ();

			if ( isLightpenLow && lightpen.retrigger () )
				activateIrqFlag ( irqLightpen );
		}
	}

	template <int sprite>
	sidinline void startDma () noexcept
	{
		if ( sprites.isDma ( 0x01 << sprite ) )
			setBA ( false );
	}

	// The next two sprites could already need the bus
	template <int sprite>
	sidinline void endDma () noexcept
	{
		if ( ! sprites.isDma ( 0x06 << sprite ) )
			setBA ( true );
	}

	sidinline void startBadline () noexcept
	{
		if ( isBadLine )
			setBA ( false );
	}
};
//-----------------------------------------------------------------------------

// This one also ends a bad line
template <>
sidinline void Vic::startDma<0> () noexcept
{
	setBA ( ! sprites.isDma ( 0x01 ) );
}
//-----------------------------------------------------------------------------

template <>
sidinline void Vic::endDma<7> () noexcept
{
	setBA ( true );
}
//-----------------------------------------------------------------------------

}
