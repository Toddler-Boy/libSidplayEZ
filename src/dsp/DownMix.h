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

/**
* Narrows the stereo image in place
*
* @param width 1 = leaves it as it is, 0 = mono
*/
inline void downMix ( float* __restrict__ left, float* __restrict__ right, const int numSamples, const float width ) noexcept
{
	// This close to mono the difference between the sides is about 60 dB down
	constexpr auto	epsilon = 1e-3f;

	if ( width >= ( 1.0f - epsilon ) )
		return;

	constexpr auto	invSqrt2 = std::numbers::sqrt2_v<float> * 0.5f;

	if ( width < epsilon )
	{
		for ( auto i = 0; i < numSamples; ++i )
		{
			const auto	mid = ( left[ i ] + right[ i ] ) * invSqrt2;

			left[ i ] = mid;
			right[ i ] = mid;
		}
		return;
	}

	const auto	midGain = std::cos ( 0.25f * std::numbers::pi_v<float> * width ) * invSqrt2;
	const auto	sideGain = std::sin ( 0.25f * std::numbers::pi_v<float> * width ) * invSqrt2;

	for ( auto i = 0; i < numSamples; ++i )
	{
		const auto	l = left[ i ];
		const auto	r = right[ i ];

		const auto	mid = ( l + r ) * midGain;
		const auto	side = ( l - r ) * sideGain;

		left[ i ] = mid + side;
		right[ i ] = mid - side;
	}
}
//-----------------------------------------------------------------------------

}
