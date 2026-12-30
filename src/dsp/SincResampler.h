#pragma once
/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2013 Leandro Nini <drfiemost@users.sourceforge.net>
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

#include <algorithm>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "../config.h"

#if SID_X86
	#include <immintrin.h>
	// Everything else gets compiled for SSE4.2, only this one function needs more
	#if defined(__clang__) || defined(__GNUC__)
		#define SIDR_TARGET_AVX2 __attribute__(( target( "avx2" ) ))
	#else
		#define SIDR_TARGET_AVX2
	#endif
#elif SID_NEON
	#include <arm_neon.h>
#endif

namespace libUltraSID::dsp
{

/**
* Resamples with a windowed sinc, after "A Flexible Sampling-Rate Conversion Method" by J. O. Smith
* and P. Gossett, see http://www-ccrma.stanford.edu/~jos/resample/
*
* An output can lie anywhere between two inputs. There's a table with the shifted filter for each of
* these places, so all that's left to do is one convolution per output
*/
class SincResampler final
{
public:
	// The ratio of two rates, rounded to the fraction the resampler really uses: inputs, outputs
	[[ nodiscard ]] static std::pair<int, int> getRatio ( double inputRate, double outputRate ) noexcept;

	/**
	* The highs roll off as if every input was held until the next one, like a DAC does
	*
	* @param inputRate the faster one, by up to a factor of about 14
	* @param passband the highest frequency that comes through unharmed
	*/
	void setup ( double inputRate, double outputRate, double passband ) noexcept;

	/**
	* @param input a 16 bit sample, louder ones get clipped
	* @return true if there is a new output sample
	*/
	[[ nodiscard ]] sidinline bool input ( const int input ) noexcept
	{
		samples[ sampleIndex ] = samples[ sampleIndex + ringSize ] = int16_t ( std::clamp<int> ( input, INT16_MIN, INT16_MAX ) );
		sampleIndex = ( sampleIndex + 1 ) & ( ringSize - 1 );

		if ( --untilOutput )
			return false;

		nextOutput ( sampleIndex );
		return true;
	}

	/**
	* Several inputs, less than the ring buffer has room for next to one filter length
	*
	* @param newOutput gets called whenever there is a new output sample
	*/
	template <typename Fn>
	sidinline void inputBlock ( const int* const inputs, const int count, Fn&& newOutput ) noexcept
	{
		auto store = [ this ] ( const int* const from, const int index, const int number ) sidinline_lambda
		{
			for ( auto i = 0; i < number; ++i )
				samples[ index + i ] = samples[ index + ringSize + i ] = int16_t ( std::clamp<int> ( from[ i ], INT16_MIN, INT16_MAX ) );
		};

		// All of them first, an output doesn't see the ones after it
		const auto	untilEnd = std::min ( count, ringSize - sampleIndex );
		store ( inputs, sampleIndex, untilEnd );
		store ( inputs + untilEnd, 0, count - untilEnd );

		auto	taken = 0;

		while ( untilOutput <= count - taken )
		{
			taken += untilOutput;

			nextOutput ( ( sampleIndex + taken ) & ( ringSize - 1 ) );
			newOutput ();
		}

		untilOutput -= count - taken;
		sampleIndex = ( sampleIndex + count ) & ( ringSize - 1 );
	}

	[[ nodiscard ]] sidinline int output () const noexcept			{	return outputValue;	}

	// Inputs up to and including the one with the next output
	[[ nodiscard ]] sidinline int inputsToOutput () const noexcept	{	return untilOutput;	}

	// After that many inputs it's back at the same phase, with more than one filter length of new samples
	[[ nodiscard ]] unsigned roundInputs () const noexcept			{	return round;	}

	void reset () noexcept;

private:
	// Has to be a power of 2
	static constexpr auto	ringSize = 1024;

	// The kernels take that many values at once, the unused end of a table row is 0
	static constexpr auto	kernelStep = 16;

	/**
	* What's the same for every resampler with these rates: a row of filter coefficients per
	* phase. The ratio of the rates gets rounded to a fraction, by 0.03 cents at most, and there's
	* a phase for each step of its denominator: every output hits one exactly
	*/
	struct Fir final
	{
		int		taps = 0;
		int		rowLength = 0;		// the taps with the unused end
		int		phases = 0;
		int		fractionBits = 0;	// of the coefficients

		std::vector<int16_t>	rows;	// in the order the outputs take them
		std::vector<int>		gaps;	// inputs from each output to the next
	};

	std::shared_ptr<const Fir>	fir;

	unsigned	round = 0;
	int			phase = 0;
	int			untilOutput = 1;
	int			sampleIndex = 0;
	int			outputValue = 0;

	// Everything is in there twice, so the last ones are always in one piece
	int16_t		samples[ ringSize * 2 + kernelStep ] = {};

	[[ nodiscard ]] static std::shared_ptr<const Fir> buildFir ( double inputRate, double outputRate, double passband );

	// The kernels: n is a multiple of kernelStep. The partial sums fit into 32 bits, all of them
	// together don't. They're all integers, so the result is the same with each of them
#if SID_X86
	[[ nodiscard ]] static int64_t convolveSSE4 ( const int16_t* a, const int16_t* b, const int n ) noexcept
	{
		auto load = [] ( const int16_t* const from ) sidinline_lambda	{	return _mm_loadu_si128 ( (const __m128i*)from );	};

		auto	acc1 = _mm_setzero_si128 ();
		auto	acc2 = _mm_setzero_si128 ();

		for ( auto i = 0; i < n; i += 16 )
		{
			acc1 = _mm_add_epi32 ( acc1, _mm_madd_epi16 ( load ( a + i ), load ( b + i ) ) );
			acc2 = _mm_add_epi32 ( acc2, _mm_madd_epi16 ( load ( a + i + 8 ), load ( b + i + 8 ) ) );
		}

		return sum ( acc1, acc2 );
	}

	[[ nodiscard ]] SIDR_TARGET_AVX2 static int64_t convolveAVX2 ( const int16_t* a, const int16_t* b, const int n ) noexcept
	{
		auto	acc = _mm256_setzero_si256 ();

		for ( auto i = 0; i < n; i += 16 )
			acc = _mm256_add_epi32 ( acc, _mm256_madd_epi16 ( _mm256_loadu_si256 ( (const __m256i*)( a + i ) ), _mm256_loadu_si256 ( (const __m256i*)( b + i ) ) ) );

		return sum ( _mm256_castsi256_si128 ( acc ), _mm256_extracti128_si256 ( acc, 1 ) );
	}

	[[ nodiscard ]] static sidinline int64_t sum ( const __m128i a, const __m128i b ) noexcept
	{
		auto widen = [] ( const __m128i x ) sidinline_lambda	{	return _mm_add_epi64 ( _mm_cvtepi32_epi64 ( x ), _mm_cvtepi32_epi64 ( _mm_srli_si128 ( x, 8 ) ) );	};

		const auto	pairs = _mm_add_epi64 ( widen ( a ), widen ( b ) );

		return _mm_cvtsi128_si64 ( pairs ) + _mm_extract_epi64 ( pairs, 1 );
	}
#elif SID_NEON
	[[ nodiscard ]] static int64_t convolveNEON ( const int16_t* a, const int16_t* b, const int n ) noexcept
	{
		// Four sums, the CPU can work on them at the same time
		int32x4_t	acc[ 4 ] = { vdupq_n_s32 ( 0 ), vdupq_n_s32 ( 0 ), vdupq_n_s32 ( 0 ), vdupq_n_s32 ( 0 ) };

		for ( auto i = 0; i < n; i += 16 )
		{
			const auto	a1 = vld1q_s16 ( a + i ), a2 = vld1q_s16 ( a + i + 8 );
			const auto	b1 = vld1q_s16 ( b + i ), b2 = vld1q_s16 ( b + i + 8 );

			acc[ 0 ] = vmlal_s16 ( acc[ 0 ], vget_low_s16 ( a1 ), vget_low_s16 ( b1 ) );
			acc[ 1 ] = vmlal_high_s16 ( acc[ 1 ], a1, b1 );
			acc[ 2 ] = vmlal_s16 ( acc[ 2 ], vget_low_s16 ( a2 ), vget_low_s16 ( b2 ) );
			acc[ 3 ] = vmlal_high_s16 ( acc[ 3 ], a2, b2 );
		}

		return vaddlvq_s32 ( acc[ 0 ] ) + vaddlvq_s32 ( acc[ 1 ] ) + vaddlvq_s32 ( acc[ 2 ] ) + vaddlvq_s32 ( acc[ 3 ] );
	}
#else
	[[ nodiscard ]] static int64_t convolveScalar ( const int16_t* a, const int16_t* b, const int n ) noexcept
	{
		auto	acc = int64_t ( 0 );

		for ( auto i = 0; i < n; ++i )
			acc += a[ i ] * b[ i ];

		return acc;
	}
#endif

	using ConvolveFn = int64_t (*) ( const int16_t*, const int16_t*, int );

	[[ nodiscard ]] static ConvolveFn selectConvolve () noexcept
	{
	#if SID_X86
		return simdLevel () >= SIMD_AVX2 ? &convolveAVX2 : &convolveSSE4;
	#elif SID_NEON
		return &convolveNEON;
	#else
		return &convolveScalar;
	#endif
	}

	static inline const ConvolveFn	convolve = selectConvolve ();

	// index = the one after the input it comes with
	sidinline void nextOutput ( const int index ) noexcept
	{
		// The most recent samples, plus one extra for the phases in between
		const auto	start = samples + index - fir->taps + ringSize - 1;

		const auto	bits = fir->fractionBits;

		outputValue = int ( ( convolve ( start, fir->rows.data () + phase * fir->rowLength, fir->rowLength ) + ( 1 << ( bits - 1 ) ) ) >> bits );

		untilOutput = fir->gaps[ size_t ( phase ) ];

		if ( ++phase == fir->phases )
			phase = 0;
	}
};
//-----------------------------------------------------------------------------

}
