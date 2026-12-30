#pragma once
/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2023 Leandro Nini <drfiemost@users.sourceforge.net>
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

#include <cassert>
#include <cstdint>
#include <cstdlib>

#include "../config.h"
#include "FilterModelConfig8580.h"

namespace libUltraSID::sid
{

/*
* The output voltage of the 8580's integrators
*
*                   +---C---+
*                   |       |
*     vi -----Rfc---o--[A>--o-- vo
*                   vx
*
*     IRfc + ICr = 0
*     IRfc + C*(vc - vc0)/dt = 0
*     dt/C*(IRfc) + vc - vc0 = 0
*     vc = vc0 - n*(IRfc(vi,vx))
*     vc = vc0 - n*(IRfc(vi,g(vc)))
*
* IRfc = K*W/L*(Vgst^2 - Vgdt^2) = n*((Vddt - vx)^2 - (Vddt - vi)^2)
*
* An op-amp makes the gate voltage of Rfc, it depends on the chip's temperature. Integrator6581.h has more about
* the transistor model
*/
class Integrator8580 final
{
public:
	// A copy of it can stay in registers during a loop
	struct State final
	{
		int	vx = 0;
		int	vc = 0;

		// No current flows with this input, however long and for any cutoff
		[[ nodiscard ]] sidinline bool isAtRest ( const int64_t vi ) const noexcept	{	return vi == vx;	}
	};

	explicit Integrator8580 ( const FilterModelConfig8580& _config ) noexcept
		: nVgt ( _config.getNormalizedValue ( FilterModelConfig8580::Vref * gateVoltageRatio - _config.getVth () ) )
		, config ( _config )
		, opAmpRevBiased ( _config.getOpAmpRev () + ( 1 << 15 ) )
	{
		state.vx = getRestingPoint ();
	}

	// W/L of the cutoff DAC, for 1 cycle at 1 MHz
	sidinline void setFc ( const double wl ) noexcept	{	n_dac = config.getNormalizedCurrentFactor<17> ( wl );	}

	// Output with no charge on the capacitor, where input = output and no current flows
	[[ nodiscard ]] int getRestingPoint () const noexcept	{	return opAmpRevBiased[ 0 ];	}

	// The input doesn't change the cutoff much
	[[ nodiscard ]] static sidinline bool isQuiet ( const int64_t ) noexcept	{	return true;	}
	[[ nodiscard ]] static sidinline bool isLoud ( const int64_t ) noexcept		{	return false;	}

	// Is the cutoff so low that a step of that many cycles is still a small one?
	[[ nodiscard ]] bool isSlow ( const int cycles ) const noexcept
	{
		// The part of an input change that arrives at the output with one step
		constexpr auto	probe = 1024;
		constexpr auto	limit = int ( 0.2 * probe );

		State	rest { getRestingPoint (), 0 };

		return std::abs ( solve ( rest, rest.vx + probe, cycles ) - getRestingPoint () ) <= limit;
	}

	[[ nodiscard ]] sidinline State getState () const noexcept	{	return state;	}
	sidinline void setState ( const State& newState ) noexcept	{	state = newState;	}

	// One step over a number of cycles, returns vo. 64 bit throughout, so nothing on the way to the result
	// needs a conversion
	[[ nodiscard ]] sidinline int64_t solve ( State& st, const int64_t vi, const int64_t cycles ) const noexcept
	{
		const auto	vx = st.vx;
		const auto	vc = st.vc;

		// Not in subthreshold mode
		assert ( vx < nVgt );

		// DAC voltages, triode or saturation mode
		const auto	Vgst = int64_t ( nVgt ) - vx;
		const auto	Vgdt = vi < nVgt ? nVgt - vi : 0;

		// DAC current, scaled by (1/m)*2^13*m*2^16*m*2^16*2^-15 = m*2^30
		const auto	n_I_dac = cycles * n_dac * ( Vgst * Vgst - Vgdt * Vgdt ) >> 19;

		// Change in capacitor charge
		const auto	newVc = vc + n_I_dac;

		// vx = g(vc)
		const auto	index = newVc >> 15;
		assert ( index >= -( 1 << 15 ) && index < ( 1 << 15 ) );
		const auto	newVx = int64_t ( opAmpRevBiased[ index ] );

		st.vc = int ( newVc );
		st.vx = int ( newVx );

		return newVx - ( newVc >> 14 );
	}

private:
	// Gate voltage of the cutoff DAC / Vref, from the switched capacitor voltage divider. It goes from 1.2 to 1.8
	static constexpr auto	gateVoltageRatio = 1.5;

	// Vg - Vth, normalized so that normalized voltages can be subtracted: Vgt - x = (Vgt - t) - (x - t)
	const uint16_t	nVgt;
	uint16_t		n_dac = 0;

	const FilterModelConfig8580&	config;

	const uint16_t* const	opAmpRevBiased;		// by vc >> 15, the constant offset is in the pointer already

	State	state;
};
//-----------------------------------------------------------------------------

}
