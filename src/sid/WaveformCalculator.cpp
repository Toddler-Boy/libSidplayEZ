/*
* This file is part of libUltra64, based on libsidplayfp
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

#include "WaveformCalculator.h"

#include <cmath>
#include <utility>

#include "TableCache.h"

namespace libUltra64::sid
{

// Table values can sit exactly on the threshold, fast-math would decide those differently per platform
#pragma float_control ( precise, on, push )

// How much a bit still pulls down another one that's so many bits away
using DistanceFunction = float ( * ) ( float, int );

// Not std::pow, its inline wrapper keeps the fast-math of the header
static float exponentialDistance ( const float distance, const int i ) noexcept	{	return ::powf ( distance, float ( -i ) );	}
static float linearDistance ( const float distance, const int i ) noexcept		{	return 1.0f / ( 1.0f + i * distance );	}
static float quadraticDistance ( const float distance, const int i ) noexcept	{	return 1.0f / ( 1.0f + ( i * i ) * distance );	}
//-----------------------------------------------------------------------------

static constexpr auto	numCombinations = 5;
static constexpr auto	noisePulse = 4;

struct CombinedWaveformConfig final
{
	DistanceFunction	distanceFunction;
	float				threshold;
	float				topBit;
	float				pulseStrength;
	float				distance1;		// to the bits above
	float				distance2;		// to the bits below
};

/**
* Found with the Monte Carlo method, from samplings of real machines:
* https://github.com/libsidplayfp/combined-waveforms, sampled with Dag Lem's
* https://github.com/daglem/reDIP-SID/blob/master/research/combsample.d64
*
* T = triangle, S = sawtooth, P = pulse, N = noise. The error is the acoustic one, the estimated values
* XORed with the sampled ones, then the number of wrong bits out of 32768. With a sawtooth on the 6581
* only the first half of the wave counts
*/
static constexpr CombinedWaveformConfig	configs[ 3 ][ 2 ][ numCombinations ] =
{
	{	// Weak
		{	// 6581 R2 4383 sampled by ltx128
			// TS  error   169,  843 bits, RMS -14.61 dB
			{ exponentialDistance, 0.946056068f, 26.9527836f, 0.0f, 6.38644743f, 3.61852479f },
			// PT  error   612,  102 bits, RMS -15.35 dB
			{ linearDistance, 1.01262534f, 1.0f, 2.46070528f, 0.0537485816f, 0.0986242667f },
			// PS  error     5, 1535 bits, RMS -15.71 dB
			{ linearDistance, 0.760607481f, 0.0588437207f, 0.407531887f, 0.0994859114f, 0.000200334835f },
			// PTS error     0,  138 bits, RMS -25.46 dB
			{ linearDistance, 1.10582423f, 0.578988612f, 1.94850934f, 0.0783150643f, 0.300926387f },
			// NP  guessed
			{ exponentialDistance, 0.96f, 1.0f, 2.5f, 1.1f, 1.2f },
		},
		{	// 8580 R5 4887 sampled by Toddler-Boy
			// TS  error   741,   76 bits, RMS -13.56 dB
			{ exponentialDistance, 0.812351167f, 1.1727736f, 0.0f, 1.87459648f, 2.31578159f },
			// PT  error  7199,  192 bits, RMS -9.23 dB
			{ exponentialDistance, 0.917997837f, 1.0f, 1.01248944f, 1.05761552f, 1.37529826f },
			// PS  error  9849,  333 bits, RMS -9.45 dB
			{ quadraticDistance, 0.969898582f, 1.00785899f, 1.30233467f, 0.00962228701f, 0.146903187f },
			// PTS error  4809,   60 bits, RMS -15.03 dB
			{ exponentialDistance, 0.941834152f, 1.06401193f, 0.991132736f, 0.995310068f, 1.41105855f },
		},
	},
	{	// Average
		{	// 6581 R3 0486S sampled by Trurl
			// TS  error   406,  764 bits, RMS -13.55 dB
			{ exponentialDistance, 0.79111582f, 1.06053483f, 0.0f, 1.97922957f, 2.67848182f },
			// PT  error  4590,  124 bits, RMS -11.40 dB
			{ linearDistance, 0.941692829f, 1.0f, 1.80072665f, 0.033124879f, 0.232303441f },
			// PS  error   211, 1030 bits, RMS -10.31 dB
			{ linearDistance, 1.09394681f, 1.42332006f, 3.44251633f, 0.0797301158f, 0.102444135f },
			// PTS error    57,  278 bits, RMS -18.51 dB
			{ linearDistance, 1.53609717f, 0.0391017497f, 1.67601228f, 1.44580793f, 1.42448807f },
			// NP  guessed
			{ exponentialDistance, 0.96f, 1.0f, 2.5f, 1.1f, 1.2f },
		},
		{	// 8580 R5 1088 sampled by Toddler-Boy
			// TS  error 10660,  353 bits, RMS -12.85 dB
			{ exponentialDistance, 0.853578329f, 1.09615636f, 0.0f, 1.8819375f, 6.80794907f },
			// PT  error 10635,  289 bits, RMS -7.43 dB
			{ exponentialDistance, 0.929835618f, 1.0f, 1.12836814f, 1.10453653f, 1.48065746f },
			// PS  error 12255,  554 bits, RMS -7.97 dB
			{ quadraticDistance, 0.911938608f, 0.996440411f, 1.2278074f, 0.000117214302f, 0.18948476f },
			// PTS error  6913,  127 bits, RMS -13.23 dB
			{ exponentialDistance, 0.938004673f, 1.04827631f, 1.21178246f, 0.915959001f, 1.42698038f },
		},
	},
	{	// Strong
		{	// 6581 R2 0384 sampled by Trurl
			// TS  error   754, 2056 bits, RMS -18.87 dB
			{ exponentialDistance, 0.714277208f, 0.00729158986f, 0.0f, 2.12244034f, 1.66707671f },
			// PT  error  5190,  238 bits, RMS -9.73 dB
			{ linearDistance, 0.924780309f, 1.0f, 1.96809769f, 0.0888123438f, 0.234606609f },
			// PS  error   860, 1288 bits, RMS -8.28 dB
			{ linearDistance, 1.02248156f, 1.36571658f, 3.66920304f, 0.00203792308f, 0.0826661736f },
			// PTS error    60,  411 bits, RMS -17.97 dB
			{ linearDistance, 0.891591191f, 1.88450027f, 1.33901846f, 0.134212971f, 0.293466389f },
			// NP  guessed
			{ exponentialDistance, 0.96f, 1.0f, 2.5f, 1.1f, 1.2f },
		},
		{	// 8580 R5 1489 sampled by Toddler-Boy
			// TS  error  4837,  388 bits, RMS -10.54 dB
			{ exponentialDistance, 0.89762634f, 56.7594185f, 0.0f, 7.68995237f, 12.0754194f },
			// PT  error  9242,  504 bits, RMS -6.03 dB
			{ exponentialDistance, 0.871706188f, 1.0f, 1.44852948f, 1.05926013f, 1.43830109f },
			// PS  error 13146,  713 bits, RMS -6.34 dB
			{ quadraticDistance, 0.892224431f, 1.22416508f, 1.74952936f, 0.0251259189f, 0.13089405f },
			// PTS error  6702,  300 bits, RMS -11.14 dB
			{ linearDistance, 0.91124934f, 0.963609755f, 0.909965038f, 1.07445884f, 1.82399702f },
		},
	}
};
//-----------------------------------------------------------------------------

static std::vector<int16_t> buildWaveTable ()
{
	std::vector<int16_t>	table ( 4 * 4096 );

	for ( auto i = 0; i < 4096; ++i )
	{
		const auto	triangle = ( ( i & 0x800 ) == 0 ? i : i ^ 0xFFF ) << 1;

		table[ ( 0 << 12 ) + i ] = 0xFFF;
		table[ ( 1 << 12 ) + i ] = int16_t ( triangle );
		table[ ( 2 << 12 ) + i ] = int16_t ( i );
		table[ ( 3 << 12 ) + i ] = int16_t ( i & ( i << 1 ) );
	}

	return table;
}
//-----------------------------------------------------------------------------

// weights: by distance, from 12 bits above to 12 bits below, the bit itself in the middle
static int16_t calculatePulldown ( const float* const weights, const float topBit, const float pulseStrength, const float threshold, const unsigned output ) noexcept
{
	float	bits[ 12 ];

	for ( auto i = 0u; i < 12; ++i )
		bits[ i ] = ( output & ( 1 << i ) ) ? 1.0f : 0.0f;

	bits[ 11 ] *= topBit;

	float	pulldown[ 12 ];

	for ( auto i = 0; i < 12; ++i )
	{
		auto	sum = 0.0f;
		auto	sumOfWeights = 0.0f;

		for ( auto other = 0; other < 12; ++other )
		{
			if ( other == i )
				continue;

			const auto	weight = weights[ i - other + 12 ];
			sum += ( 1.0f - bits[ other ] ) * weight;
			sumOfWeights += weight;
		}

		sum -= pulseStrength;

		pulldown[ i ] = sum / sumOfWeights;
	}

	int16_t	result = 0;

	for ( auto i = 0; i < 12; ++i )
	{
		const auto	level = bits[ i ] > 0.0f ? 1.0f - pulldown[ i ] : 0.0f;

		if ( level > threshold )
			result |= 1u << i;
	}

	return result;
}
//-----------------------------------------------------------------------------

// Noise and pulse in an 8580, this fits what VICE's noise_writeback tests have read from real ones
[[ nodiscard ]] static int16_t getNoisePulse8580 ( const unsigned output ) noexcept
{
	return int16_t ( output < 0xFC0 ? output & output << 1 : 0xFC0 );
}
//-----------------------------------------------------------------------------

static std::shared_ptr<const std::vector<int16_t>> buildPulldownTable ( const bool is6581, const CombinedWaveforms strength )
{
	auto	table = std::make_shared<std::vector<int16_t>> ( numCombinations * 4096 );

	for ( auto i = 0; i < numCombinations; ++i )
	{
		if ( i == noisePulse && ! is6581 )
		{
			for ( auto output = 0u; output < 4096; ++output )
				( *table )[ i * 4096 + output ] = getNoisePulse8580 ( output );

			continue;
		}

		const auto&	config = configs[ size_t ( strength ) ][ is6581 ? 0 : 1 ][ i ];

		float	weights[ 12 * 2 + 1 ];
		weights[ 12 ] = 1.0f;

		for ( auto distance = 12; distance > 0; --distance )
		{
			weights[ 12 - distance ] = config.distanceFunction ( config.distance1, distance );
			weights[ 12 + distance ] = config.distanceFunction ( config.distance2, distance );
		}

		for ( auto output = 0u; output < 4096; ++output )
			( *table )[ i * 4096 + output ] = calculatePulldown ( weights, config.topBit, config.pulseStrength, config.threshold, output );
	}

	return table;
}
//-----------------------------------------------------------------------------

const std::vector<int16_t>& WaveformCalculator::getWaveTable ()
{
	static const auto	table = buildWaveTable ();
	return table;
}
//-----------------------------------------------------------------------------

std::shared_ptr<const std::vector<int16_t>> WaveformCalculator::getPulldownTable ( const bool is6581, const CombinedWaveforms strength )
{
	static TableCache<std::pair<bool, CombinedWaveforms>, std::vector<int16_t>>	cache;

	return cache.get ( { is6581, strength }, [ & ] { return buildPulldownTable ( is6581, strength ); } );
}
//-----------------------------------------------------------------------------

#pragma float_control ( pop )

}
