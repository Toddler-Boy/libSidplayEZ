#pragma once
/*
* This file is part of libUltra64
*
* Copyright 2026 Michael Hartmann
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

#include "../Event.h"

namespace libUltra64::c64
{

/**
* What's on the other end of the serial cable. It only has to keep up when somebody looks at the lines or changes them,
* the C64 says when that is
*/
class SerialDevice
{
public:
	// true = high, that's what a line is when nobody pulls it down
	struct Lines final
	{
		bool	attention = true;
		bool	clock = true;
		bool	data = true;

		bool operator== ( const Lines& ) const = default;
	};

	/**
	* @param clockFrequency of the C64, it's what all times are in
	*/
	virtual void setClockFrequency ( double clockFrequency ) noexcept = 0;

	// The C64 has a reset line in the cable, and time starts at zero again
	virtual void reset () noexcept = 0;

	virtual void runUntil ( event_clock_t time ) noexcept = 0;

	// What the C64 does to the lines, and what's left of them after the device
	virtual void setLines ( event_clock_t time, const Lines& lines ) noexcept = 0;
	[[ nodiscard ]] virtual Lines getLines ( event_clock_t time ) noexcept = 0;

protected:
	~SerialDevice () = default;
};
//-----------------------------------------------------------------------------

}
