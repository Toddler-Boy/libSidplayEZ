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

enum class CombinedWaveforms : uint8_t	{	weak, average, strong	};

// No two 6581s sound alike, this is what makes the difference. An 8580 ignores it
struct Settings final
{
	// The filter's capacitors, 2200 pF on old boards and 470 pF on all others
	bool	hasOldCapacitors = false;

	double	filterCurve = 0.4;			// 0 = bright, 1 = dark
	double	filterGain = 0.92;
	double	filterSaturation = 1.0;		// 0 = no distortion
	double	filterResonance = 1.0;		// 0 = no peak at all, some chips hardly have one

	// These three set how loud digis on the volume register are
	double	waveDc = 0.5;		// offset of the waveform DAC, 1 = a real chip's
	double	extInDc = 1.0;		// offset from the audio input, 0 = the pin is grounded
	double	voiceBias = 0.0;	// -1 to 1, the spread of the voices' 5 V, about 5 dB both ways

	// How fast charges leak away: 1 = R4 or warm, about 10 = R3 or warm, less = colder
	double	leakageRate = 1.0;

	CombinedWaveforms	combinedWaveforms = CombinedWaveforms::average;
	bool				hasUltraSawPulse = false;

	bool operator== ( const Settings& ) const = default;
};
//-----------------------------------------------------------------------------

}
