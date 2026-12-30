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

#include <cmath>
#include <numbers>

namespace libUltraSID::dsp
{

// Takes out everything below 16 Hz: a second order Butterworth high-pass. With a frequency that low
// it has to calculate with doubles
class SubsonicFilter final
{
public:
	SubsonicFilter () noexcept	{	setup ( 44100.0 );	}

	void setup ( const double sampleRate, const double cutoff = 16.0, const double q = 0.70710678118654752 ) noexcept
	{
		const auto	w0 = 2.0 * std::numbers::pi * cutoff / sampleRate;
		const auto	cosW0 = std::cos ( w0 );
		const auto	alpha = std::sin ( w0 ) / ( 2.0 * q );
		const auto	a0 = 1.0 + alpha;

		b0 = ( 1.0 + cosW0 ) * 0.5 / a0;
		b1 = -( 1.0 + cosW0 ) / a0;
		b2 = b0;
		a1 = -2.0 * cosW0 / a0;
		a2 = ( 1.0 - alpha ) / a0;

		reset ();

		// What each input and each state adds to the outputs and to the next states of a block
		for ( auto c = 0; c < numInputs; ++c )
		{
			double	in[ blockSize ] = {};
			( c < blockSize ? in[ c ] : c == blockSize ? z1 : z2 ) = 1.0;

			for ( auto i = 0; i < blockSize; ++i )
				block[ c ][ i ] = tick ( in[ i ] );

			block[ c ][ blockSize ] = z1;
			block[ c ][ blockSize + 1 ] = z2;

			reset ();
		}
	}

	void process ( float* data, int numSamples ) noexcept
	{
		// Several samples at once: one by one, each has to wait for the one before
		for ( ; numSamples >= blockSize; numSamples -= blockSize, data += blockSize )
		{
			const double	in[ numInputs ] = { data[ 0 ], data[ 1 ], data[ 2 ], data[ 3 ], z1, z2 };
			double			out[ numInputs ];

			for ( auto i = 0; i < numInputs; ++i )
				out[ i ] = ( ( in[ 0 ] * block[ 0 ][ i ] + in[ 1 ] * block[ 1 ][ i ] ) + ( in[ 2 ] * block[ 2 ][ i ] + in[ 3 ] * block[ 3 ][ i ] ) )
						 + ( in[ 4 ] * block[ 4 ][ i ] + in[ 5 ] * block[ 5 ][ i ] );

			for ( auto i = 0; i < blockSize; ++i )
				data[ i ] = float ( out[ i ] );

			z1 = out[ blockSize ];
			z2 = out[ blockSize + 1 ];
		}

		for ( auto i = 0; i < numSamples; ++i )
			data[ i ] = float ( tick ( data[ i ] ) );

		// Silence would end in numbers so small that CPUs get slow with them
		if ( std::abs ( z1 ) + std::abs ( z2 ) < 1.0e-30 )
			reset ();
	}

	void reset () noexcept
	{
		z1 = 0.0;
		z2 = 0.0;
	}

private:
	static constexpr auto	blockSize = 4;
	static constexpr auto	numInputs = blockSize + 2;

	double	block[ numInputs ][ numInputs ] = {};

	double	b0 = 0.0;
	double	b1 = 0.0;
	double	b2 = 0.0;
	double	a1 = 0.0;
	double	a2 = 0.0;

	double	z1 = 0.0;
	double	z2 = 0.0;

	[[ nodiscard ]] double tick ( const double in ) noexcept
	{
		const auto	out = b0 * in + z1;
		z1 = b1 * in - a1 * out + z2;
		z2 = b2 * in - a2 * out;
		return out;
	}
};
//-----------------------------------------------------------------------------

}
