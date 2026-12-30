#pragma once
/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2014 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2009-2014 VICE Project
* Copyright 2007-2010 Antti Lankila
* Copyright 2000 Simon White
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

#include <array>
#include <cstdint>

#include "../../EventScheduler.h"

namespace libUltraSID::c64
{

class Cia;

// The time of day clock, based on VICE
class Tod final : private Event
{
public:
	Tod ( EventScheduler& scheduler, Cia& parent ) noexcept;

	void reset () noexcept;

	[[ nodiscard ]] uint8_t read ( int reg ) noexcept;
	void write ( int reg, uint8_t value ) noexcept;

	// Cycles from one tick of the power line to the next
	void setPeriod ( const event_clock_t cycles ) noexcept	{	period = cycles << fractionBits;	}

	/**
	* Not zero: every reset () sets the clock to a time made from it and lets it run, like on a machine
	* that has been on for a while. Zero: it stands still, and every render is the same
	*/
	void setPowerOnSeed ( const uint32_t seed ) noexcept	{	powerOnSeed = seed;	}

private:
	enum	{	tenths, seconds, minutes, hours	};

	using Time = std::array<uint8_t, 4>;	// BCD, the top bit of the hours is PM

	static constexpr auto	fractionBits = 7;

	EventScheduler&	eventScheduler;
	Cia&			parent;

	// Until the next tick, with the fraction
	event_clock_t	cycles = 0;
	event_clock_t	period = 0;

	unsigned	ringCounter = 0;

	bool	isLatched = false;
	bool	isStopped = true;

	Time	time = {};
	Time	latched = {};
	Time	alarm = {};

	uint32_t	powerOnSeed = 0;

	void event () noexcept override;
	void advance () noexcept;
	void checkAlarm () noexcept;
};
//-----------------------------------------------------------------------------

}
