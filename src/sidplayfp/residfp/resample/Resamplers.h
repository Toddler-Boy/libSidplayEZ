#pragma once
/*
* This file is part of libsidplayfp, a SID player engine.
*
* Copyright 2023 Michael Hartmann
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

#include "SincResampler.h"

namespace reSIDfp
{
/**
* What the SID and the FM chip have in common
*/
struct ResamplerOutput final
{
	// Set the passband frequency slightly below half sampling frequency
	//   pass_freq <= 0.9*sample_freq/2
	//
	// This constraint ensures that the FIR table is not overfilled.
	// For higher sampling frequencies we're fine with 20KHz
	[[ nodiscard ]] static constexpr double passband ( const double samplingFrequency ) noexcept
	{
		return samplingFrequency > 44000.0 ? 20000.0 : samplingFrequency * 0.45;
	}

	/*
	* Clip the output as it may overflow the 16 bit range.
	*
	* Approximate measured input ranges:
	* 6581: [-24262,+25080]  (Kawasaki_Synthesizer_Demo)
	* 8580: [-21514,+35232]  (64_Forever, Drum_Fool)
	*/
	[[ nodiscard ]] static sidinline int16_t softClip ( const int x ) noexcept
	{
		constexpr auto	max16 = float ( std::numeric_limits<int16_t>::max () );
		constexpr auto	threshold = int ( max16 * 0.85454f );
		const auto	abs_x = std::abs ( x );
		if ( abs_x < threshold ) [[ likely ]]
			return int16_t ( x );

		constexpr auto	t = threshold / max16;
		constexpr auto	a = 1.0f - t;
		constexpr auto	b = 1.0f / a;

		auto	value = float ( abs_x - threshold ) / max16;
		value = t + a * std::tanh ( b * value );

		return int16_t ( value * ( x < 0 ? -max16 : max16 ) );
	}
};
//-----------------------------------------------------------------------------

/**
* Resamples a signal that comes in steps of up to stepCycles. Averages them over a
* regular grid, a rate low enough for a single SINC
*/
template <int scaleFactor>
class StepResampler final
{
public:
	static constexpr unsigned	stepCycles = 8;

	void setup ( double clockFrequency, double samplingFrequency ) noexcept
	{
		sinc.setup ( clockFrequency / stepCycles, samplingFrequency, ResamplerOutput::passband ( samplingFrequency ), true );
	}

	/**
	* Cycles until the grid's next step is complete, the most input () takes at once
	*/
	[[ nodiscard ]] sidinline unsigned missingCycles () const noexcept	{	return missing;	}

	/**
	* With the same level all the time, everything repeats after that many cycles
	*/
	[[ nodiscard ]] unsigned roundCycles () const noexcept	{	return sinc.roundInputs () * stepCycles;	}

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

	/**
	* Steps up to and including the one with the next output sample
	*/
	[[ nodiscard ]] sidinline unsigned stepsToOutput () const noexcept	{	return unsigned ( sinc.inputsToOutput () );	}

	[[ nodiscard ]] sidinline int16_t output () const noexcept	{	return ResamplerOutput::softClip ( ( scaleFactor * sinc.output () ) >> 1 );	}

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

} // namespace reSIDfp
