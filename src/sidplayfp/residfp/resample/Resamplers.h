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
* What the resamplers for the SID and the FM chip share: both leave their first step
* with one value per stepCycles, so they always return the same number of samples
*/
struct ResamplerSteps final
{
	static constexpr unsigned	stepCycles = 8;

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
	static constexpr auto	stepCycles = ResamplerSteps::stepCycles;

	void setup ( double clockFrequency, double samplingFrequency ) noexcept
	{
		sinc.setup ( clockFrequency / stepCycles, samplingFrequency, ResamplerSteps::passband ( samplingFrequency ), true );
	}

	/**
	* Cycles until the grid's next step is complete, the most input () takes at once
	*/
	[[ nodiscard ]] sidinline unsigned missingCycles () const noexcept	{	return missing;	}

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

	[[ nodiscard ]] sidinline int16_t output () const noexcept	{	return ResamplerSteps::softClip ( ( scaleFactor * sinc.output () ) >> 1 );	}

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

/**
* Resamples a signal with a value for every cycle. The first SINC brings it down to the
* grid of the StepResampler, for sources an average would leave audible aliases in
*/
template <int scaleFactor>
class TwoPassSincResampler final
{
public:
	void setup ( double clockFrequency, double samplingFrequency ) noexcept
	{
		const auto	stepFrequency = clockFrequency / ResamplerSteps::stepCycles;
		const auto	passband = ResamplerSteps::passband ( samplingFrequency );

		s1.setup ( clockFrequency, stepFrequency, passband );
		s2.setup ( stepFrequency, samplingFrequency, passband );

		reset ();
	}

	/**
	* @param cycles how long the sample lasts
	* @param newOutput gets called whenever there is a new output sample
	*/
	template <typename Fn>
	sidinline void input ( const int sample, const unsigned cycles, Fn&& newOutput ) noexcept
	{
		s1.inputHeld ( sample, cycles, [ & ] () sidinline_lambda
		{
			if ( s2.input ( s1.output () ) )
				newOutput ();
		} );
	}

	[[ nodiscard ]] sidinline int16_t output () const noexcept	{	return ResamplerSteps::softClip ( ( scaleFactor * s2.output () ) >> 1 );	}

	void reset () noexcept
	{
		// The StepResampler returns its samples with the last cycle of a step, so this one does
		s1.reset ( ResamplerSteps::stepCycles - 1 );
		s2.reset ();
	}

private:
	SincResampler	s1;
	SincResampler	s2;
};

} // namespace reSIDfp
