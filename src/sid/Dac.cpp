/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2016 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2004, 2010 Dag Lem <resid@nimrod.no>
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

#include "Dac.h"

namespace libUltraSID::sid
{

Dac::Dac ( const unsigned bits, const double _leakage )
	: leakage ( _leakage )
	, bitVoltages ( bits )
{
}
//-----------------------------------------------------------------------------

double Dac::getOutput ( const unsigned input, const bool hasSaturation ) const noexcept
{
	auto	output = 0.0;

	for ( auto i = 0; i < int ( bitVoltages.size () ); ++i )
	{
		const auto	isOn = ( input & ( 1 << i ) ) != 0;
		output += isOn ? bitVoltages[ i ] : bitVoltages[ i ] * leakage;
	}

	if ( hasSaturation )
	{
		constexpr auto	gain = 1.1;
		constexpr auto	saturation = 1.1;

		output = gain * output + ( 1.0 - gain ) * saturation * output * output * output;
	}

	return output;
}
//-----------------------------------------------------------------------------

void Dac::build ( const bool is6581 ) noexcept
{
	const auto	numBits = unsigned ( bitVoltages.size () );

	constexpr auto	infinity = 1e6;

	const auto	ratio = is6581 ? 2.20 : 2.00;		// 2R/R
	const auto	isTerminated = ! is6581;

	auto	Vsum = 0.0;

	// The voltage each bit contributes, all others are at ground
	for ( auto setBit = 0u; setBit < numBits; ++setBit )
	{
		const auto	R = 1.0;
		const auto	R2 = ratio * R;		// 2R
		auto		Rn = isTerminated ? R2 : infinity;
		auto		Vn = 1.0;

		auto	bit = 0u;

		// The resistance of the "tail" by repeated parallel substitution: R + 2R || Rn
		for ( ; bit < setBit; ++bit )
			Rn = ( Rn == infinity ) ? R + R2 : R + ( R2 * Rn ) / ( R2 + Rn );

		// Source transformation for the bit's voltage: 2R || Rn
		if ( Rn == infinity )
		{
			Rn = R2;
		}
		else
		{
			Rn = ( R2 * Rn ) / ( R2 + Rn );
			Vn = Vn * Rn / R2;
		}

		// The output voltage by repeated source transformation from the "tail" up
		for ( ++bit; bit < numBits; ++bit )
		{
			Rn += R;
			const auto	I = Vn / Rn;
			Rn = ( R2 * Rn ) / ( R2 + Rn );
			Vn = Rn * I;
		}

		bitVoltages[ setBit ] = Vn;
		Vsum += Vn;
	}

	for ( auto i = 0u; i < numBits; ++i )
		bitVoltages[ i ] /= Vsum;
}
//-----------------------------------------------------------------------------

}
