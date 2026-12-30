#pragma once
/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2025 Leandro Nini <drfiemost@users.sourceforge.net>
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

#include <cmath>
#include <cstdint>

#include "../config.h"

namespace libUltraSID::sid
{

/*
* The C64's audio output: a low-pass at 16 kHz, a voltage follower (the transistor K, a 2SC1815) and a
* DC blocker. The DC blocker is a high-pass, its cutoff depends on the impedance of what's connected
*
*                                 9/12V
* -----+
* audio|       10k                  |
*      +---o----R---o--------o-----(K)          +-----
*  out |   |        |        |      |           |audio
* -----+   R 1k     C 1000   |      |    10 uF  |
*          |        |  pF    +-C----o-----C-----+ 10k
*                             470   |           |
*         GND      GND         pF   R 1K        | amp
*          *                   **   |           +-----
*
*                                  GND
*
* *  The 6581 needs this pull-down resistor to work properly, the 8580 doesn't
* ** Only on the C64C's board, a bootstrap capacitor for a higher input impedance of the transistor
*/
class ExternalFilter final
{
public:
	// The most a step can cover
	static constexpr auto	maxCycles = 8u;

	void reset () noexcept	{	Vlp = Vhp = 0;	}

	void setClockFrequency ( const double frequency ) noexcept
	{
		const auto	dt = 1.0 / frequency;

		// 10 kOhm and 1000 pF = 15.9 kHz
		constexpr auto	lowPassRC = 10e3 * 1000e-12;
		const auto		lowPass = std::floor ( ( dt / ( dt + lowPassRC ) ) * ( 1 << 7 ) + 0.5 ) / ( 1 << 7 );

		// 10 uF into 1 kOhm = 15.9 Hz, a line-in with its 10 kOhm would be 1.6 Hz
		constexpr auto	highPassRC = 1e3 * 10e-6;
		const auto		highPass = std::floor ( ( dt / ( dt + highPassRC ) ) * ( 1 << 17 ) + 0.5 ) / ( 1 << 17 );

		// One step over n cycles lands where n single steps with the same input do
		for ( auto n = 1u; n <= maxCycles; ++n )
		{
			w0lp[ n ] = int ( ( 1.0 - std::pow ( 1.0 - lowPass, n ) ) * ( 1 << 17 ) + 0.5 );
			w0hp[ n ] = int ( ( 1.0 - std::pow ( 1.0 - highPass, n ) ) * ( 1 << 17 ) + 0.5 );
		}

		reset ();
	}

	[[ nodiscard ]] sidinline int clock ( const int input, const unsigned cycles ) noexcept
	{
		const auto	Vi = input << 11;
		const auto	dVlp = int64_t ( w0lp[ cycles ] ) * ( Vi - Vlp ) >> 17;
		const auto	dVhp = int64_t ( w0hp[ cycles ] ) * ( Vlp - Vhp ) >> 17;

		Vlp += int ( dVlp );
		Vhp += int ( dVhp );

		return ( Vlp - Vhp ) >> 11;
	}

	// As if the input had been at that level forever. A jump of its DC pops otherwise, and the high-pass
	// takes hundreds of ms to get over it
	void settle ( const int input ) noexcept	{	Vlp = Vhp = input << 11;	}

	// A number of steps with the same input
	void hold ( const int input, const unsigned steps, const unsigned cycles ) noexcept
	{
		for ( auto i = 0u; i < steps; ++i )
		{
			const auto	oldVlp = Vlp;
			const auto	oldVhp = Vhp;

			(void)clock ( input, cycles );

			if ( Vlp == oldVlp && Vhp == oldVhp )
				return;
		}
	}

private:
	// Voltages of the low-pass and the high-pass
	int	Vlp = 0;
	int	Vhp = 0;

	// Their coefficients * 2^17, by the cycles a step covers
	int	w0lp[ maxCycles + 1 ] = {};
	int	w0hp[ maxCycles + 1 ] = {};
};
//-----------------------------------------------------------------------------

}
