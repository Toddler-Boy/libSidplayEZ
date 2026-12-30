#pragma once

#include <cmath>
#include <cstdlib>
#include <numbers>

namespace libsidplayEZ::dsp
{

// 2nd-order Butterworth high-pass, in-place block processing.
// float I/O, double coefficients/state (mandatory at fc/fs this small).
class SubsonicFilter
{
public:
	SubsonicFilter ()
	{
		setup ( 44100.0 );
	}

	void setup ( double fs, double fc = 16.0, double q = 0.70710678118654752 )
	{
		const auto  w0 = 2.0 * std::numbers::pi * fc / fs;
		const auto  cw = std::cos ( w0 );
		const auto  alpha = std::sin ( w0 ) / ( 2.0 * q );
		const auto  a0 = 1.0 + alpha;

		b0 = ( 1.0 + cw ) * 0.5 / a0;
		b1 = -( 1.0 + cw ) / a0;
		b2 = b0;
		a1 = -2.0 * cw / a0;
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

	void process ( float* data, int numSamples )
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
				data[ i ] = static_cast<float> ( out[ i ] );

			z1 = out[ blockSize ];
			z2 = out[ blockSize + 1 ];
		}

		for ( auto i = 0; i < numSamples; ++i )
			data[ i ] = static_cast<float> ( tick ( data[ i ] ) );

		// Silence would end in numbers so small that CPUs get slow with them
		if ( std::abs ( z1 ) + std::abs ( z2 ) < 1.0e-30 )
			reset ();
	}

	void reset ()
	{
		z1 = 0.0;
		z2 = 0.0;
	}

private:
	static constexpr auto	blockSize = 4;
	static constexpr auto	numInputs = blockSize + 2;

	double tick ( const double in )
	{
		const auto	out = b0 * in + z1;
		z1 = b1 * in - a1 * out + z2;
		z2 = b2 * in - a2 * out;
		return out;
	}

	double block[ numInputs ][ numInputs ] = {};
	double b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
	double z1 = 0, z2 = 0;
};

}