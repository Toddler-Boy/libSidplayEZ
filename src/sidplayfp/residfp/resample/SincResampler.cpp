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

#include <algorithm>
#include <cassert>
#include <cmath>
#include <mutex>
#include <numbers>
#include <numeric>
#include <tuple>
#include <utility>
//-----------------------------------------------------------------------------

namespace reSIDfp
{

// The fraction with the smallest denominator that's close enough
std::pair<int, int> SincResampler::getRatio ( const double clockFrequency, const double samplingFrequency ) noexcept
{
	constexpr auto	tolerance = 2e-5;

	const auto	ratio = clockFrequency / samplingFrequency;

	for ( auto denominator = 1; ; ++denominator )
		if ( const auto numerator = std::round ( ratio * denominator ); std::fabs ( numerator / denominator - ratio ) <= tolerance * ratio )
			return { int ( numerator ), denominator };
}
//-----------------------------------------------------------------------------

void SincResampler::setup ( const double clockFrequency, const double samplingFrequency, const double highestAccurateFrequency, const bool heldInput ) noexcept
{
	assert ( clockFrequency >= samplingFrequency );

	// All chips and players use the same few rates
	using Key = std::tuple<double, double, double, bool>;

	static std::mutex	lock;
	static std::vector<std::pair<Key, std::shared_ptr<const Fir>>>	cache;

	const auto	key = Key ( clockFrequency, samplingFrequency, highestAccurateFrequency, heldInput );

	const std::lock_guard	guard ( lock );

	auto	it = std::ranges::find ( cache, key, &std::pair<Key, std::shared_ptr<const Fir>>::first );
	if ( it == cache.end () )
		it = cache.insert ( cache.end (), { key, buildFir ( clockFrequency, samplingFrequency, highestAccurateFrequency, heldInput ) } );

	fir = it->second;

	// Never less than the filter needs to forget what came before
	const auto	inputs = std::accumulate ( fir->gaps.begin (), fir->gaps.end (), 0 );
	round = unsigned ( inputs * ( fir->taps / inputs + 1 ) );

	reset ();
}
//-----------------------------------------------------------------------------

std::shared_ptr<const SincResampler::Fir> SincResampler::buildFir ( const double clockFrequency, const double samplingFrequency, const double highestAccurateFrequency, const bool heldInput )
{
	const auto	[ inputs, phases ] = getRatio ( clockFrequency, samplingFrequency );

	auto	result = std::make_shared<Fir> ();
	auto&	taps = result->taps;

	// 16 bits -> -96dB stopband attenuation.
	constexpr auto	BITS = 16;
	const auto	A = -20.0 * std::log10 ( 1.0 / ( 1 << BITS ) );

	// A fraction of the bandwidth is allocated to the transition band, which we double because we design the filter to transition halfway at Nyquist
	const auto	dw = ( 1.0 - 2.0 * highestAccurateFrequency / samplingFrequency ) * std::numbers::pi * 2.0;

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
	const auto	cyclesPerSampleD = double ( inputs ) / phases;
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
		taps = int ( ( N * cyclesPerSampleD ) + 1 ) | 1;

		// Room for the input to last a while
		if ( heldInput )
			taps += 2;

		// Check whether the sample ring buffer would overflow.
		assert ( taps < RINGSIZE );
	}

	result->rowLength = ( taps + kernelStep - 1 ) / kernelStep * kernelStep;
	result->phases = phases;
	result->rows.assign ( size_t ( phases ) * size_t ( result->rowLength ), 0 );

	// The cutoff frequency is midway through the transition band, in effect the same as Nyquist
	constexpr auto	wc = std::numbers::pi;

	// Calculate the sinc tables
	// As fine as the largest coefficient allows
	result->fractionBits = cyclesPerSampleD > 2.0 ? 16 : 15;

	const auto	scale = double ( 1 << result->fractionBits ) * wc * r_cyclesPerSampleD / std::numbers::pi;

	// We're not interested in the fractional part so use int division before converting to double
	const auto	center = double ( taps / 2 );

	const auto	halfWindow = heldInput ? center - 1.0 : center;

	auto windowedSinc = [ & ] ( const double x )
	{
		const auto	xt = x / halfWindow;
		const auto	kaiserXt = std::fabs ( xt ) < 1.0 ? I0 ( beta * std::sqrt ( 1. - xt * xt ) ) / I0beta : 0.0;

		const auto	wt = wc * x * r_cyclesPerSampleD;
		const auto	sincWt = std::fabs ( wt ) >= 1e-8 ? std::sin ( wt ) / wt : 1.0;

		return sincWt * kaiserXt;
	};

	// An input that's held until the next one goes in with the average over that time, by Gauss with
	// three points
	auto overOneInput = [ & ] ( const double x )
	{
		static const auto	distance = std::sqrt ( 0.6 ) / 2.0;

		return ( 8.0 * windowedSinc ( x ) + 5.0 * ( windowedSinc ( x - distance ) + windowedSinc ( x + distance ) ) ) / 18.0;
	};

	for ( auto output = 0; output < phases; ++output )
	{
		// Where this output lies, in inputs
		const auto	position = int64_t ( output ) * inputs;
		const auto	next = position + inputs;

		result->gaps.push_back ( int ( next / phases - position / phases ) );

		const auto	row = result->rows.data () + output * result->rowLength;
		const auto	middle = double ( position % phases ) / phases + center;

		for ( auto j = 0; j < taps; j++ )
		{
			const auto	x = j - middle;

			const auto	value = heldInput ? overOneInput ( x ) : windowedSinc ( x );

			row[ j ] = int16_t ( std::lround ( scale * value ) );
		}
	}

	return result;
}
//-----------------------------------------------------------------------------

void SincResampler::reset () noexcept
{
	std::ranges::fill ( sample, 0 );
	sampleIndex = 0;
	phase = 0;
	untilOutput = 1;
}
//-----------------------------------------------------------------------------

} // namespace reSIDfp
