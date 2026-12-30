/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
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

namespace libUltraSID::dsp
{

// The fraction with the smallest denominator that's close enough
std::pair<int, int> SincResampler::getRatio ( const double inputRate, const double outputRate ) noexcept
{
	constexpr auto	tolerance = 2e-5;

	const auto	ratio = inputRate / outputRate;

	for ( auto denominator = 1; ; ++denominator )
		if ( const auto numerator = std::round ( ratio * denominator ); std::fabs ( numerator / denominator - ratio ) <= tolerance * ratio )
			return { int ( numerator ), denominator };
}
//-----------------------------------------------------------------------------

void SincResampler::setup ( const double inputRate, const double outputRate, const double passband ) noexcept
{
	assert ( inputRate >= outputRate );

	// All chips and players use the same few rates
	using Key = std::tuple<double, double, double>;

	static std::mutex	lock;
	static std::vector<std::pair<Key, std::shared_ptr<const Fir>>>	cache;

	const auto	key = Key ( inputRate, outputRate, passband );

	const std::lock_guard	guard ( lock );

	auto	it = std::ranges::find ( cache, key, &std::pair<Key, std::shared_ptr<const Fir>>::first );
	if ( it == cache.end () )
		it = cache.insert ( cache.end (), { key, buildFir ( inputRate, outputRate, passband ) } );

	fir = it->second;

	// Never less than the filter needs to forget what came before
	const auto	inputs = std::accumulate ( fir->gaps.begin (), fir->gaps.end (), 0 );
	round = unsigned ( inputs * ( fir->taps / inputs + 1 ) );

	reset ();
}
//-----------------------------------------------------------------------------

// The modified Bessel function of order 0, the Kaiser window is made of it. After resample-1.5 by J. O. Smith
[[ nodiscard ]] static double besselI0 ( const double x ) noexcept
{
	// About 96 dB
	constexpr auto	maxError = 1e-6;

	const auto	half = x / 2.0;

	auto	sum = 1.0;
	auto	term = 1.0;
	auto	n = 1.0;

	do
	{
		const auto	factor = half / n;

		term *= factor * factor;
		sum += term;
		n += 1.0;

	} while ( term >= maxError * sum );

	return sum;
}
//-----------------------------------------------------------------------------

std::shared_ptr<const SincResampler::Fir> SincResampler::buildFir ( const double inputRate, const double outputRate, const double passband )
{
	const auto	[ inputs, phases ] = getRatio ( inputRate, outputRate );

	const auto	inputsPerOutput = double ( inputs ) / phases;
	const auto	outputsPerInput = 1.0 / inputsPerOutput;

	// 16 bits are 96 dB
	constexpr auto	bits = 16;
	const auto		attenuation = -20.0 * std::log10 ( 1.0 / ( 1 << bits ) );

	// The filter gets to half its level at Nyquist, so the transition band goes on for as long above it
	const auto	transition = ( 1.0 - 2.0 * passband / outputRate ) * std::numbers::pi * 2.0;

	// The Kaiser window for these two, see http://www.mathworks.com/help/signal/ref/kaiserord.html
	const auto	beta = 0.1102 * ( attenuation - 8.7 );
	const auto	besselBeta = besselI0 ( beta );

	// The number of zero crossings. It has to be even because the sinc is symmetric, the most we get is 68
	auto	order = int ( ( attenuation - 7.95 ) / ( 2.285 * transition ) + 0.5 );
	order += order & 1;

	auto	result = std::make_shared<Fir> ();

	// Has to be odd for the same reason. The held input needs two more
	result->taps = ( int ( ( order * inputsPerOutput ) + 1 ) | 1 ) + 2;
	assert ( result->taps < ringSize );

	const auto	taps = result->taps;
	result->rowLength = ( taps + kernelStep - 1 ) / kernelStep * kernelStep;
	result->phases = phases;
	result->rows.assign ( size_t ( phases ) * size_t ( result->rowLength ), 0 );

	// As fine as the largest coefficient allows
	result->fractionBits = inputsPerOutput > 2.0 ? 16 : 15;

	// In the middle of the transition band, that's Nyquist
	constexpr auto	cutoff = std::numbers::pi;

	const auto	scale = double ( 1 << result->fractionBits ) * cutoff * outputsPerInput / std::numbers::pi;

	const auto	center = double ( taps / 2 );
	const auto	halfWindow = center - 1.0;

	auto windowedSinc = [ & ] ( const double x )
	{
		const auto	windowPos = x / halfWindow;
		const auto	window = std::fabs ( windowPos ) < 1.0 ? besselI0 ( beta * std::sqrt ( 1.0 - windowPos * windowPos ) ) / besselBeta : 0.0;

		const auto	angle = cutoff * x * outputsPerInput;
		const auto	sinc = std::fabs ( angle ) >= 1e-8 ? std::sin ( angle ) / angle : 1.0;

		return sinc * window;
	};

	// The average over the time an input is held, by Gauss with three points
	const auto	distance = std::sqrt ( 0.6 ) / 2.0;

	auto overOneInput = [ & ] ( const double x )
	{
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

		for ( auto i = 0; i < taps; ++i )
			row[ i ] = int16_t ( std::lround ( scale * overOneInput ( i - middle ) ) );
	}

	return result;
}
//-----------------------------------------------------------------------------

void SincResampler::reset () noexcept
{
	std::ranges::fill ( samples, 0 );
	sampleIndex = 0;
	phase = 0;
	untilOutput = 1;
}
//-----------------------------------------------------------------------------

}
