#pragma once
/*
* This file is part of libUltraSID, based on libsidplayfp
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

#include <cstdint>

#include "../../config.h"

namespace libUltraSID::c64
{

// The light pen's registers. It latches the beam's position once per frame
class Lightpen final
{
public:
	void setScreenSize ( const unsigned numLines, const unsigned _cyclesPerLine ) noexcept
	{
		lastLine = numLines - 1;
		cyclesPerLine = _cyclesPerLine;
	}

	void reset () noexcept
	{
		x = 0;
		y = 0;
		isTriggered = false;
	}

	[[ nodiscard ]] sidinline uint8_t getX () const noexcept	{	return uint8_t ( x );	}
	[[ nodiscard ]] sidinline uint8_t getY () const noexcept	{	return uint8_t ( y );	}

	// Both return true for an IRQ
	[[ nodiscard ]] bool trigger ( const unsigned lineCycle, const unsigned rasterY ) noexcept
	{
		if ( isTriggered )
			return false;

		isTriggered = true;

		// The last line only latches in its first cycle
		if ( rasterY == lastLine && lineCycle > 0 )
			return false;

		x = getXPosition ( lineCycle ) + 2;		// the 85xx chips add 1
		y = rasterY;

		// The 6569R1 and 6567R56A don't make an IRQ here, only when the line is low in the frame's first cycle
		return true;
	}

	// For a line that's still low when a new frame starts
	[[ nodiscard ]] bool retrigger () noexcept
	{
		if ( isTriggered )
			return false;

		isTriggered = true;

		x = cyclesPerLine == 65 ? 0xD5 : 0xD1;
		y = 0;

		return true;
	}

	void untrigger () noexcept	{	isTriggered = false;	}

private:
	unsigned	lastLine;
	unsigned	cyclesPerLine;

	unsigned	x;
	unsigned	y;
	bool		isTriggered;

	// X starts at cycle 13 and moves by 8 pixels per cycle, the register has half of it
	[[ nodiscard ]] uint8_t getXPosition ( unsigned lineCycle ) const noexcept
	{
		if ( lineCycle < 13 )
			lineCycle += cyclesPerLine;

		lineCycle -= 13;

		// NTSC stands still in cycle 61
		if ( cyclesPerLine == 65 && lineCycle > 61 - 13 )
			lineCycle--;

		return uint8_t ( lineCycle << 2 );
	}
};
//-----------------------------------------------------------------------------

}
