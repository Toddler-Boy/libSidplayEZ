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

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "Settings.h"

namespace libUltraSID::sid
{

// What the voices of a chip look up, chips with the same settings share it
struct VoiceTables final
{
	// The levels are integers, so adding them up gives the same result everywhere and in any order
	static constexpr auto	levelOne = 1 << 21;

	// By the output of the waveform generator
	std::array<int, 4096>	oscDac;

	// Level * envelope = analog output of the voice
	std::array<float, 256>	envDac;

	// oscDac again, but by the top bits of the oscillator, for all waveforms with a triangle or a
	// sawtooth. While their pulse is low it's the other one
	std::array<std::array<int, 4096>, 8>	waveLevels;
	std::array<int, 8>						lowLevels;

	// For the digital output of combined waveforms
	std::shared_ptr<const std::vector<int16_t>>	pulldown;

	// dacLeakage: 0 = ideal DACs, 1 = like in a real chip
	[[ nodiscard ]] static std::shared_ptr<const VoiceTables> get ( bool is6581, CombinedWaveforms strength, double dacLeakage );
};
//-----------------------------------------------------------------------------

}
