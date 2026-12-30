#pragma once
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

#include <cstdint>

#include "../../EventCallback.h"
#include "../../EventScheduler.h"

namespace libUltraSID::c64
{

class Cia;

// The state machine is VICE's, taken over as it is
class Timer final : private Event
{
public:
	enum class Name : uint8_t { a, b };

	Timer ( EventScheduler& scheduler, Cia& parent, Name name ) noexcept;

	void reset () noexcept;

	/**
	* Brings the timer to the present and stops its events, before the CPU looks at it.
	* wakeUpAfterSyncWithCpu () starts them again, without clocking anything
	*/
	void syncWithCpu () noexcept;
	void wakeUpAfterSyncWithCpu () noexcept;

	void setControl ( uint8_t value ) noexcept;
	void latchLow ( uint8_t value ) noexcept;
	void latchHigh ( uint8_t value ) noexcept;

	// Count one underflow of the other timer
	void count () noexcept;

	[[ nodiscard ]] uint16_t getValue () const noexcept		{	return value;	}
	[[ nodiscard ]] int32_t getState () const noexcept		{	return state;	}
	[[ nodiscard ]] bool isStarted () const noexcept		{	return ( state & start ) != 0;	}

	// PB6 or PB7: toggles with every underflow or shows it for a cycle
	void setPortFlipFlop () noexcept						{	portFlipFlop = true;	}
	[[ nodiscard ]] bool getPortBit ( const uint8_t control ) const noexcept	{	return control & 0x04 ? portFlipFlop : ( state & out ) != 0;	}

private:
	// The control register's bits, and what they become in the cycles after
	static constexpr int32_t	start		= 0x01;
	static constexpr int32_t	step		= 0x04;
	static constexpr int32_t	oneShotBit	= 0x08;
	static constexpr int32_t	forceLoad	= 0x10;
	static constexpr int32_t	phi2In		= 0x20;
	static constexpr int32_t	controlMask	= start | oneShotBit | forceLoad | phi2In;

	static constexpr int32_t	count2		= 0x100;
	static constexpr int32_t	count3		= 0x200;

	static constexpr int32_t	oneShot0	= oneShotBit << 8;
	static constexpr int32_t	oneShot		= oneShotBit << 16;
	static constexpr int32_t	load1		= forceLoad << 8;
	static constexpr int32_t	load		= forceLoad << 16;

	static constexpr int32_t	out			= int32_t ( 0x80000000 );

	EventScheduler&	eventScheduler;
	Cia&			parent;
	const Name		name;

	// Runs just before the next underflow, there's nothing to do until then
	EventCallback<Timer>	skipEvent;

	// -1 = stopped, 0 = an event every cycle, otherwise the first cycle that gets skipped
	event_clock_t	pausedAt;

	uint16_t	value = 0;
	uint16_t	latch = 0;
	int32_t		state = 0;
	uint8_t		control = 0;
	bool		portFlipFlop = false;

	void event () noexcept override;
	void skip () noexcept;
	void clock () noexcept;
	void reschedule () noexcept;
};
//-----------------------------------------------------------------------------

}
