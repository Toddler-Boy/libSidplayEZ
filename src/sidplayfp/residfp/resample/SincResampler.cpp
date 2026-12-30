/*
 * This file is part of libsidplayfp, a SID player engine.
 *
 * Copyright 2023 Michael Hartmann
 * Copyright 2011-2020 Leandro Nini <drfiemost@users.sourceforge.net>
 * Copyright 2007-2010 Antti Lankila
 * Copyright 2004 Dag Lem <resid@nimrod.no>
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

#include "SincResampler.h"

#include <cassert>
#include <cmath>
#include <execution>
#include <algorithm>
#include <numbers>
//-----------------------------------------------------------------------------

namespace reSIDfp
{

void SincResampler::setup ( double clockFrequency, double samplingFrequency, double highestAccurateFrequency, const bool heldInput ) noexcept
{
	reset ();

	cyclesPerSample = int ( std::lround ( clockFrequency / samplingFrequency * positionOne ) );

	// 16 bits -> -96dB stopband attenuation.
	constexpr auto	BITS = 16;
	const auto	A = -20.0 * std::log10 ( 1.0 / ( 1 << BITS ) );

	// A fraction of the bandwidth is allocated to the transition band, which we double because we design the filter to transition halfway at Nyquist
	// The slower side sets the band
	const auto	bandFrequency = std::min ( clockFrequency, samplingFrequency );
	const auto	dw = ( 1.0 - 2.0 * highestAccurateFrequency / bandFrequency ) * std::numbers::pi * 2.0;

	constexpr auto I0 = [] ( double x )
	{
		// Maximum error acceptable in I0 is 1e-6, or ~96 dB
		constexpr auto	I0E = 1e-6;

		/**
		* Compute the 0th order modified Bessel function of the first kind.
		* This function is originally from resample-1.5/filterkit.c by J. O. Smith.
		* It is used to build the Kaiser window for resampling.
		*
		* @param x evaluate I0 at x
		* @return value of I0 at x.
		*/
		auto	sum = 1.0;
		auto	u = 1.0;
		auto	n = 1.0;
		const auto	halfx = x / 2.0;

		do
		{
			const auto	temp = halfx / n;

			u *= temp * temp;
			sum += u;
			n += 1.0;

		} while ( u >= I0E * sum );

		return sum;
	};

	// For calculation of beta and N see the reference for the Kaiser window function in the MATLAB Signal Processing Toolbox:
	// http://www.mathworks.com/help/signal/ref/kaiserord.html
	const auto	beta = 0.1102 * ( A - 8.7 );
	const auto	I0beta = I0 ( beta );
	const auto	cyclesPerSampleD = clockFrequency / bandFrequency;
	const auto	r_cyclesPerSampleD = 1.0 / cyclesPerSampleD;

	{
		// The filter order will maximally be 124 with the current constraints.
		// N >= (96.33 - 7.95)/(2 * pi * 2.285 * (maxfreq - passbandfreq) >= 123
		// The filter order is equal to the number of zero crossings, i.e.
		// it should be an even number (sinc is symmetric with respect to x = 0).
		auto	N = int ( ( A - 7.95 ) / ( 2.285 * dw ) + 0.5 );
		N += N & 1;

		// The filter length is equal to the filter order + 1.
		// The filter length must be an odd number (sinc is symmetric with respect to
		// x = 0).
		firN = int ( ( N * cyclesPerSampleD ) + 1 ) | 1;

		// Room for the neighbors the roll-off mixes in
		if ( heldInput )
			firN += 2;

		// Check whether the sample ring buffer would overflow.
		assert ( firN < RINGSIZE );

		rowLength = ( firN + kernelStep - 1 ) / kernelStep * kernelStep;

		// Error is bounded by err < 1.234 / L^2, so L = sqrt(1.234 / (2^-16)) = sqrt(1.234 * 2^16).
		firRES = int ( std::ceil ( std::sqrt ( 1.234 * ( 1 << BITS ) ) * r_cyclesPerSampleD ) );

		// firN*firRES represent the total resolution of the sinc sampling. JOS
		// recommends a length of 2^BITS, but we don't quite use that good a filter.
		// The filter test program indicates that the filter performs well, though.
	}

	// Allocate memory for FIR table
	firTable.assign ( size_t ( firRES ) * size_t ( rowLength ), 0 );

	// The cutoff frequency is midway through the transition band, in effect the same as Nyquist
	constexpr auto	wc = std::numbers::pi;

	// Calculate the sinc tables
	const auto	scale = 32768.0 * wc * r_cyclesPerSampleD / std::numbers::pi;

	// We're not interested in the fractional part so use int division before converting to double
	const auto	tmp = firN / 2;
	const auto	firN_2 = double ( tmp );

	// A held input rolls off as sin(x)/x. Mixing in both neighbors does the same, set
	// to meet it at the end of the passband
	auto	neighbor = 0.0;
	if ( heldInput )
	{
		const auto	x = std::numbers::pi * highestAccurateFrequency / clockFrequency;
		neighbor = ( 1.0 - std::sin ( x ) / x ) / ( 2.0 * ( 1.0 - std::cos ( 2.0 * x ) ) );
	}

	const auto	halfWindow = heldInput ? firN_2 - 1.0 : firN_2;

	auto windowedSinc = [ & ] ( const double x )
	{
		const auto	xt = x / halfWindow;
		const auto	kaiserXt = std::fabs ( xt ) < 1.0 ? I0 ( beta * std::sqrt ( 1. - xt * xt ) ) / I0beta : 0.0;

		const auto	wt = wc * x * r_cyclesPerSampleD;
		const auto	sincWt = std::fabs ( wt ) >= 1e-8 ? std::sin ( wt ) / wt : 1.0;

		return sincWt * kaiserXt;
	};

	for ( auto i = 0; i < firRES; i++ )
	{
		const auto	row = firTable.data () + i * rowLength;
		const auto	jPhase = double ( i ) / firRES + firN_2;

		for ( auto j = 0; j < firN; j++ )
		{
			const auto	x = j - jPhase;

			const auto	value = ( 1.0 - 2.0 * neighbor ) * windowedSinc ( x ) + neighbor * ( windowedSinc ( x - 1.0 ) + windowedSinc ( x + 1.0 ) );

			row[ j ] = int16_t ( std::lround ( scale * value ) );
		}
	}
}
//-----------------------------------------------------------------------------

void SincResampler::reset ( const int skippedInputs ) noexcept
{
	std::ranges::fill ( sample, 0 );
	sampleOffset = skippedInputs * positionOne;
}
//-----------------------------------------------------------------------------

} // namespace reSIDfp
