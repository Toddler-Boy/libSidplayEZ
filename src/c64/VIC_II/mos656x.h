#pragma once
/*
* This file is part of libsidplayfp, a SID player engine.
*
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

#include "lightpen.h"
#include "sprites.h"
#include "../../Event.h"
#include "../../EventCallback.h"
#include "../../EventScheduler.h"

namespace libsidplayfp
{

/**
* MOS 6567/6569/6572/6573 emulation.
* Not cycle exact but good enough for SID playback.
*/
class MOS656X : private Event
{
public:
	enum class model_t
	{
		MOS6567R56A = 0,  ///< OLD NTSC CHIP
		MOS6567R8,       ///< NTSC-M
		MOS6569,         ///< PAL-B
		MOS6572,         ///< PAL-N
		MOS6573,         ///< PAL-M
	};

private:
	using ClockFunc = event_clock_t ( MOS656X::* )( );

	using model_data_t = struct
	{
		unsigned int rasterLines;
		unsigned int cyclesPerLine;
		ClockFunc clock;
		uint64_t idleCycles;
	};

	static const model_data_t modelData[];

	/// raster IRQ flag
	static const int IRQ_RASTER = 1 << 0;

	/// Light-Pen IRQ flag
	static const int IRQ_LIGHTPEN = 1 << 3;

	/// First line when we check for bad lines
	static constexpr unsigned int FIRST_DMA_LINE = 0x30;

	/// Last line when we check for bad lines
	static constexpr unsigned int LAST_DMA_LINE = 0xf7;

	/// Cycle # at which the VIC takes the bus in a bad line (BA goes low).
	static constexpr unsigned int FETCH_CYCLE = 11;

	/// Current model clock function.
	ClockFunc clock;

	/// Current raster clock.
	event_clock_t rasterClk;

	/// System's event scheduler.
	EventScheduler& eventScheduler;

	/// Number of cycles per line.
	unsigned int cyclesPerLine;

	/// One bit for each cycle of a line that has an event even when no sprite is active
	uint64_t idleCycles;
	unsigned int lastIdleCycle;

	/// Number of raster lines.
	unsigned int maxRasters;

	/// Current visible line
	unsigned int lineCycle;

	/// current raster line
	unsigned int rasterY;

	/// vertical scrolling value
	unsigned int yscroll;

	/// are bad lines enabled for this frame?
	bool areBadLinesEnabled;

	/// is the current line a bad line
	bool isBadLine;

	/// made one by a register write, it can hold the bus past the usual cycle then
	bool isForcedBadLine;

	/// Is rasterYIRQ condition true?
	bool rasterYIRQCondition;

	/// Set when new frame starts.
	bool vblanking;

	/// Is CIA asserting lightpen?
	bool lpAsserted;

	/// internal IRQ flags
	uint8_t irqFlags;

	/// masks for the IRQ flags
	uint8_t irqMask;

	/// Sleeping, because nothing happens before the next event but line changes
	bool isAsleep = false;

	/// Light pen
	Lightpen lp;

	/// the 8 sprites data
	Sprites sprites;

	/// memory for chip registers
	uint8_t regs[ 0x40 ];

	EventCallback<MOS656X> badLineStateChangeEvent;

	EventCallback<MOS656X> rasterYIRQEdgeDetectorEvent;

	EventCallback<MOS656X> lightpenTriggerEvent;

	/**
	* Clock up to the current cycle
	*
	* @return the cycles to the next event
	*/
	unsigned int step () noexcept;

	event_clock_t clockPAL () noexcept;
	event_clock_t clockNTSC () noexcept;
	event_clock_t clockOldNTSC () noexcept;

	/**
	* Signal CPU interrupt if requested by VIC.
	*/
	void handleIrqState () noexcept;

	/**
	* AEC state was updated.
	*/
	void badLineStateChange () noexcept { setBA ( !isBadLine ); }

	/**
	* RasterY IRQ edge detector.
	*/
	void rasterYIRQEdgeDetector () noexcept
	{
		const auto	oldRasterYIRQCondition = rasterYIRQCondition;
		rasterYIRQCondition = rasterY == readRasterLineIRQ ();
		if ( ! oldRasterYIRQCondition && rasterYIRQCondition )
			activateIRQFlag ( IRQ_RASTER );
	}

	sidinline event_clock_t now () const noexcept	{	return eventScheduler.getTime ( eventScheduler.phase () );	}

	void lightpenTrigger () noexcept
	{
		// Synchronise simulation
		sync ();

		if ( lp.trigger ( lineCycle, rasterY ) )
			activateIRQFlag ( IRQ_LIGHTPEN );
	}

	/**
	* Set an IRQ flag and trigger an IRQ if the corresponding IRQ mask is set.
	* The IRQ only gets activated, i.e. flag 0x80 gets set, if it was not active before.
	*/
	void activateIRQFlag ( int flag ) noexcept
	{
		irqFlags |= flag;
		handleIrqState ();
	}

	/**
	* Read the value of the raster line IRQ
	*
	* @return raster line when to trigger an IRQ
	*/
	unsigned int readRasterLineIRQ () const noexcept {	return regs[ 0x12 ] + ( ( regs[ 0x11 ] & 0x80 ) << 1 );	}

	/**
	* Read the DEN flag which tells whether the display is enabled
	*
	* @return true if DEN is set, otherwise false
	*/
	sidinline bool readDEN () const noexcept { return ( regs[ 0x11 ] & 0x10 ) != 0; }

	sidinline bool evaluateIsBadLine () const noexcept
	{
		return		areBadLinesEnabled
				&&	rasterY >= FIRST_DMA_LINE
				&&	rasterY <= LAST_DMA_LINE
				&&	( rasterY & 7 ) == yscroll;
	}

	/**
	* Get previous value of Y raster
	*/
	sidinline unsigned int oldRasterY () const noexcept {	return ( rasterY > 0 ? rasterY : maxRasters ) - 1;	}

	/**
	* The next line that has to do more at its start than to raise the line counter
	*/
	[[ nodiscard ]] sidinline unsigned int nextBusyLine () const noexcept
	{
		const auto	next = rasterY + 1;
		const auto	irqLine = readRasterLineIRQ ();

		auto	busy = maxRasters;

		// The one after it has to end the condition
		if ( irqLine >= rasterY )
			busy = std::min ( busy, std::max ( irqLine, next ) );

		// The display enable bit is checked in the first line and at its end
		if ( rasterY <= FIRST_DMA_LINE )
			busy = std::min ( busy, std::max ( FIRST_DMA_LINE, next ) );
		else if ( areBadLinesEnabled )
			busy = std::min ( { busy, next + ( ( yscroll - next ) & 7 ), LAST_DMA_LINE + 1 } );

		return busy;
	}

	/**
	* @return the cycles until something happens again, 0 = it could be right in the next one
	*/
	[[ nodiscard ]] sidinline unsigned int quietCycles () const noexcept
	{
		// The CPU gets the bus back here
		constexpr auto	fetchEnd = 54u;

		if ( vblanking || isForcedBadLine || ( lineCycle > 1 && lineCycle < FETCH_CYCLE ) || lineCycle > lastIdleCycle || ! sprites.areIdle () )
			return 0;

		if ( isBadLine && lineCycle < fetchEnd )
			return ( lineCycle < FETCH_CYCLE ? FETCH_CYCLE : fetchEnd ) - lineCycle;

		return ( nextBusyLine () - rasterY ) * cyclesPerLine - lineCycle;
	}

	/**
	* Do what the events up to a given time would have done, had they not been left out
	*/
	void wakeUp ( event_clock_t time ) noexcept;

	sidinline void sync () noexcept
	{
		if ( isAsleep )
			wakeUp ( now () );

		eventScheduler.cancel ( *this );
		scheduleNext ( step () );
	}

	sidinline void scheduleNext ( const unsigned int delay ) noexcept	{	eventScheduler.schedule ( *this, delay - eventScheduler.phase (), EVENT_CLOCK_PHI1 );	}

	/**
	* Check for vertical blanking.
	*/
	sidinline void checkVblank () noexcept
	{
		// IRQ occurred (xraster != 0)
		if ( rasterY == ( maxRasters - 1 ) )
			vblanking = true;

		// Check DEN bit on first cycle of the line following the first DMA line
		if ( rasterY == FIRST_DMA_LINE && ! areBadLinesEnabled && readDEN () )
			areBadLinesEnabled = true;

		// Disallow bad lines after the last possible one has passed
		if ( rasterY == LAST_DMA_LINE )
			areBadLinesEnabled = false;

		isBadLine = false;
		isForcedBadLine = false;

		if ( ! vblanking )
		{
			rasterY++;
			rasterYIRQEdgeDetector ();
			if ( rasterY == FIRST_DMA_LINE && ! areBadLinesEnabled )
				areBadLinesEnabled = readDEN ();
		}

		if ( evaluateIsBadLine () )
			isBadLine = true;
	}

	/**
	* Vertical blank (line 0).
	*/
	sidinline void vblank () noexcept
	{
		if ( vblanking )
		{
			vblanking = false;
			rasterY = 0;
			rasterYIRQEdgeDetector ();
			lp.untrigger ();

			if ( lpAsserted && lp.retrigger () )
				activateIRQFlag ( IRQ_LIGHTPEN );
		}
	}

	/**
	* Start DMA for sprite n.
	*/
	template<int n>
	sidinline void startDma () noexcept
	{
		if ( sprites.isDma ( 0x01 << n ) )
			setBA ( false );
	}

	/**
	* End DMA for sprite n.
	*/
	template<int n>
	sidinline void endDma () noexcept
	{
		if ( ! sprites.isDma ( 0x06 << n ) )
			setBA ( true );
	}

	/**
	* Start bad line.
	*/
	sidinline void startBadline () noexcept
	{
		if ( isBadLine )
			setBA ( false );
	}

protected:
	MOS656X ( EventScheduler& scheduler );
	~MOS656X () {}

	// Environment Interface
	virtual void interrupt ( bool state ) noexcept = 0;
	virtual void setBA ( bool state ) noexcept = 0;

	/**
	* Read VIC register.
	*
	* @param addr
	*            Register to read.
	*/
	uint8_t read ( uint8_t addr ) noexcept;

	/**
	* Write to VIC register.
	*
	* @param addr
	*            Register to write to.
	* @param data
	*            Data byte to write.
	*/
	void write ( uint8_t addr, uint8_t data ) noexcept;

public:
	void event () noexcept override;

	/**
	* Set chip model.
	*/
	void chip ( model_t model ) noexcept;

	/**
	* Trigger the lightpen. Sets the lightpen usage flag.
	*/
	void triggerLightpen () noexcept;

	/**
	* Clears the lightpen usage flag.
	*/
	void clearLightpen () noexcept;

	/**
	* Reset VIC II.
	*/
	void reset () noexcept;

	static const char* credits ();
};

// Template specializations

/**
* Start DMA for sprite 0.
*/
template<>
sidinline void MOS656X::startDma<0> () noexcept
{
	setBA ( ! sprites.isDma ( 0x01 ) );
}

/**
* End DMA for sprite 7.
*/
template<>
sidinline void MOS656X::endDma<7> () noexcept
{
	setBA ( true );
}

}
