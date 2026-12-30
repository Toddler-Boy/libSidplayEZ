#pragma once
/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2023 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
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
#include <memory>
#include <vector>

#include "Settings.h"

namespace libUltraSID::sid
{

/**
* Combined waveforms. Their bits are short-circuited, so a zero in one of them makes a zero in the
* output. That's why they're said to be ANDed, but a zero can pull down its neighbors as well:
*
*                 1 1
*     Bit #       1 0 9 8 7 6 5 4 3 2 1 0
*                 -----------------------
*     Sawtooth    0 0 0 1 1 1 1 1 1 0 0 0
*
*     Triangle    0 0 1 1 1 1 1 1 0 0 0 0
*
*     AND         0 0 0 1 1 1 1 1 0 0 0 0
*
*     Output      0 0 0 0 1 1 1 0 0 0 0 0
*
*
* Re-vectorized die photographs show why. Each waveform bit of the control register is a switch that
* connects these outputs directly to the inputs of the waveform DAC:
*
* - Noise: the bits of the shift register. Each one is also the input of the next bit when the register
*   shifts. The lower four bits are grounded
*
* - Pulse: a single line to all inputs, it gets its 5 V or 0 V at bit 11 and ends at bit 0
*
* - Triangle: the upper 11 bits of the accumulator, EORed with its top bit. DAC bit 0 = 0, DAC bit n =
*   accumulator bit n - 1
*
* - Sawtooth: the upper 12 bits of the accumulator, DAC bit n = accumulator bit n. It keeps the top bit
*   away from the EOR for the triangle
*
* So combined waveforms can write into the shift register, the pulse line connects all bits with each
* other, and triangle with sawtooth connects neighboring bits of the sawtooth.
*
* In the 6581 the top bit of the oscillator goes directly to the waveform switches, and to the EOR of the
* triangle and the last bit of the pulse adder. If the sawtooth's top bit is pulled down, that can drive
* the one of the oscillator low. The 8580 latches it at sid_clk2 before it gets to the switches
*/
namespace WaveformCalculator
{
	// The digital waveforms by the upper 12 bits of the oscillator, 4096 values for each combination of
	// triangle (1) and sawtooth (2). The same for all chips
	[[ nodiscard ]] const std::vector<int16_t>& getWaveTable ();

	// What's left of an output, 4096 values for each getPulldownIndex (). Chips with the same settings
	// share it
	[[ nodiscard ]] std::shared_ptr<const std::vector<int16_t>> getPulldownTable ( bool is6581, CombinedWaveforms strength );

	// -1 = the waveform doesn't need one. We assume that noise doesn't change what the others do together
	[[ nodiscard ]] constexpr int getPulldownIndex ( const unsigned waveform ) noexcept
	{
		constexpr int	indices[ 16 ] = { -1, -1, -1, 0, -1, 1, 2, 3, -1, -1, -1, 0, 4, 1, 2, 3 };
		return indices[ waveform ];
	}
}
//-----------------------------------------------------------------------------

}
