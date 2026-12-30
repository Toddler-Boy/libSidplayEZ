#pragma once
/*
* This file is part of libUltraSID
*
* Copyright 2023-2026 Michael Hartmann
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

namespace libUltraSID::sid
{

// Where the digi display gets its samples from, one for each way to play digis on a SID
enum class DigiMode : uint8_t
{
	nibble,			// the volume, the lower 4 bits of $D418
	mahoney,		// all 8 bits of $D418, by the levels Mahoney measured

	freq1,			// the upper byte of a voice's frequency
	freq2,
	freq3,

	pwLo1,			// voice 1's pulse width: a bit stream in the lower byte,
	pwHi1,			// the upper byte,
	pwFull1,		// or 8 bits across both
	filt1,			// voice 1 going in and out of the filter

	voice3Out,		// OSC3 while the oscillator stands still
	voice1Pwm,		// the pulse width of a carrier
	covox,			// voice 1's test bit
	carmina,		// voice 1's frequency and the output of voice 2
	escos,			// the output of voice 3

	output,			// the whole mix, for digis made with all voices at once
	output2x,		// louder for quiet mixes
	output3x,
	output4x,

	speech2,		// the mix, but only while the chip talks. Named after the voice that gives it away
	speech3,
	sync3,			// the mix while voice 3 is hard-synced

	fm,				// the FM chip, the mixer fills it in for the first SID

	rawCtrl3,		// for measurements: the register voice3Out gets written with ($D412)
	rawPw1,			// the same for voice1Pwm ($D403)
	unknown,		// for the scanner: nibble, and it counts the writes to all registers
};
//-----------------------------------------------------------------------------

}
