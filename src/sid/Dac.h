#pragma once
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

#include <vector>

namespace libUltraSID::sid
{

/**
* An R-2R ladder with its nonlinearity, that's how all DACs in the SID are built:
*
*         n  n-1      2   1   0    VGND
*         |   |       |   |   |      |   Termination
*        2R  2R      2R  2R  2R     2R   only for
*         |   |       |   |   |      |   MOS 8580
*     Vo -o-R-o-R-...-o-R-o-R--    --+
*
*
* The 6581 has no termination resistor at bit 0. That causes big errors in the lower 4 to 5 bits (bit 0
* puts out as much as bit 1), so the output jumps between some values. It does for the higher bits, too,
* probably because R and 2R don't match well, or because of the output impedance of the NMOS transistors
* that switch the bits. 2R/R = 2.20 comes close to the real output.
*
* The 8580 has the termination resistor, and its R and 2R match very well (2R/R = 2.00). No jumps there.
*
* On the 6581 the waveform and the envelope DAC are followed by a voltage follower of two NMOS:
*
*             Vdd
*
*              |
*            |-+
* Vin -------|    T1 (enhancement-mode)
*            |-+
*              |
*              o-------- Vout
*              |
*            |-+
*        +---|    T2 (depletion-mode)
*        |   |-+
*        |     |
*
*       GND   GND
*/
class Dac final
{
public:
	// Part of a bit's voltage that gets through while its transistor is off
	// https://en.wikipedia.org/wiki/Subthreshold_conduction
	static constexpr auto	leakage6581 = 0.0075;
	static constexpr auto	leakage8580 = 0.0035;

	explicit Dac ( unsigned bits, double leakage = leakage6581 );

	// Has to be called before getOutput ()
	void build ( bool is6581 ) noexcept;

	// From 0 to 1. hasSaturation = with the voltage follower
	[[ nodiscard ]] double getOutput ( unsigned input, bool hasSaturation = false ) const noexcept;

private:
	const double	leakage;

	// What each bit adds to the output
	std::vector<double>	bitVoltages;
};
//-----------------------------------------------------------------------------

}
