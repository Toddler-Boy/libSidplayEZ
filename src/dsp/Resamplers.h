#pragma once
/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2015 Leandro Nini <drfiemost@users.sourceforge.net>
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

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>

#include "SincResampler.h"

namespace libUltraSID::dsp
{

// What the SID and the FM chip have in common
struct ResamplerOutput final
{
	// A bit below half the sample rate: the closer it gets, the longer the filter, and it has to fit into
	// the ring buffer. Nobody needs more than 20 kHz
	[[ nodiscard ]] static constexpr double passband ( const double sampleRate ) noexcept
	{
		return sampleRate > 44000.0 ? 20000.0 : sampleRate * 0.45;
	}

	/**
	* The output can be louder than 16 bits. Measured:
	* 6581: -24262 to 25080 (Kawasaki_Synthesizer_Demo)
	* 8580: -21514 to 35232 (64_Forever, Drum_Fool)
	*/
	[[ nodiscard ]] static sidinline int16_t softClip ( const int x ) noexcept
	{
		constexpr auto	max16 = float ( std::numeric_limits<int16_t>::max () );
		constexpr auto	threshold = int ( max16 * 0.85454f );

		const auto	magnitude = std::abs ( x );
		if ( magnitude < threshold ) [[ likely ]]
			return int16_t ( x );

		// The part above the threshold never gets to full scale
		constexpr auto	knee = threshold / max16;
		constexpr auto	headroom = 1.0f - knee;
		constexpr auto	steepness = 1.0f / headroom;

		const auto	excess = float ( magnitude - threshold ) / max16;
		const auto	clipped = knee + headroom * std::tanh ( steepness * excess );

		return int16_t ( clipped * ( x < 0 ? -max16 : max16 ) );
	}
};
//-----------------------------------------------------------------------------

// Resamples a signal that can change with every cycle. It's averaged over steps of stepCycles first,
// that's a rate low enough for a single sinc
template <int scaleFactor>
class StepResampler final
{
public:
	static constexpr unsigned	stepCycles = 8;

	void setup ( const double clockFrequency, const double sampleRate ) noexcept
	{
		sinc.setup ( clockFrequency / stepCycles, sampleRate, ResamplerOutput::passband ( sampleRate ) );
	}

	// Cycles until the grid's next step is complete, the most input () takes at once
	[[ nodiscard ]] sidinline unsigned missingCycles () const noexcept	{	return missing;	}

	// With the same level all the time, everything repeats after that many cycles
	[[ nodiscard ]] unsigned roundCycles () const noexcept				{	return sinc.roundInputs () * stepCycles;	}

	/**
	* @param sample the level during these cycles
	* @return true if there is a new output sample
	*/
	[[ nodiscard ]] sidinline bool input ( const int sample, const unsigned cycles ) noexcept
	{
		sum += sample * int ( cycles );

		if ( missing -= cycles; missing > 0 ) [[ unlikely ]]
			return false;

		const auto	step = sum / int ( stepCycles );

		sum = 0;
		missing = stepCycles;

		return sinc.input ( step );
	}

	/**
	* The same for a block of whole steps, when none is unfinished
	*
	* @param newOutput gets called whenever there is a new output sample
	*/
	template <typename Fn>
	sidinline void inputSteps ( const int* const samples, const unsigned count, Fn&& newOutput ) noexcept	{	sinc.inputBlock ( samples, int ( count ), newOutput );	}

	// Steps up to and including the one with the next output sample
	[[ nodiscard ]] sidinline unsigned stepsToOutput () const noexcept	{	return unsigned ( sinc.inputsToOutput () );	}

	[[ nodiscard ]] sidinline int16_t output () const noexcept			{	return ResamplerOutput::softClip ( ( scaleFactor * sinc.output () ) >> 1 );	}

	void reset () noexcept
	{
		sinc.reset ();
		sum = 0;
		missing = stepCycles;
	}

private:
	SincResampler	sinc;

	// The unfinished step
	int			sum = 0;
	unsigned	missing = stepCycles;
};
//-----------------------------------------------------------------------------

}
