#pragma once
/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2022 Leandro Nini <drfiemost@users.sourceforge.net>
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
#include "FilterModelConfig6581.h"

namespace libUltraSID::sid
{

/*
* The output voltage of the 6581's inverting integrators, with a single step of a fixpoint iteration
*
*                   +---C---+
*                   |       |
*     vi --o--Rw--o-o--[A>--o-- vo
*          |      | vx
*          +--Rs--+
*
* Kirchhoff's current law:
*
*     IRw + IRs + ICr = 0
*
* With the current through a capacitor, i = C*dv/dt:
*
*     IRw + IRs + C*(vc - vc0)/dt = 0
*     dt/C*(IRw + IRs) + vc - vc0 = 0
*     vc = vc0 - n*(IRw(vi,vx) + IRs(vi,vx))
*
* As a fixpoint function:
*
*     vc = vc0 - n*(IRw(vi,g(vc)) + IRs(vi,g(vc)))
*
* The currents through Rs and Rw need transistor models. Rs has a gate voltage of Vdd = 12V and is always in
* triode mode. Rw can be in subthreshold, triode and saturation mode.
*
* The quadratic model (Shichman-Hodges) from the textbooks:
*
*     Ids = 0                          , Vgst < 0               (subthreshold mode)
*     Ids = K*W/L*(2*Vgst - Vds)*Vds   , Vgst >= 0, Vds < Vgst  (triode mode)
*     Ids = K*W/L*Vgst^2               , Vgst >= 0, Vds >= Vgst (saturation mode)
*
* where
*     K   = u*Cox/2 (transconductance coefficient)
*     W/L = ratio between substrate width and length
*     Vgst = Vg - Vs - Vt (overdrive voltage)
*
* The equation for the triode mode can be split into one term for Vgs and one for Vgd:
*
*     Vds = Vgst - (Vgst - Vds) = Vgst - Vgdt
*
*     Ids = K*W/L*(2*Vgst - Vds)*Vds
*         = K*W/L*(2*Vgst - (Vgst - Vgdt))*(Vgst - Vgdt)
*         = K*W/L*(Vgst + Vgdt)*(Vgst - Vgdt)
*         = K*W/L*(Vgst^2 - Vgdt^2)
*
* That covers the saturation mode as well, the second term is 0 there. It's also symmetrical: the terms for
* drain and source only differ in their sign, so negative currents need nothing special.
*
* Below the threshold the current isn't really 0:
*
*     Ids = I0*W/L*e^(Vgst/(Ut/k))   , Vgst < 0               (subthreshold mode)
*
* where
*     I0 = (2 * uCox * Ut^2) / k
*
* The model isn't continuous between the subthreshold mode and the other two. But as all modes consist of
* two equal terms, for Vgs and Vgd, these can be blended into one continuous function for a lookup table. That's
* what the EKV model (Enz, Krummenacher and Vittoz) does:
*
*     Ids = Is * (if - ir)
*     Is = ((2 * u*Cox * Ut^2)/k) * W/L
*     if = ln^2(1 + e^((k*(Vg - Vt) - Vs)/(2*Ut)))
*     ir = ln^2(1 + e^((k*(Vg - Vt) - Vd)/(2*Ut)))
*
* Both terms can use the same table, and as it's still symmetrical there's no need for a branch. k is 1 here: a
* slope factor 1/k that follows the gate voltage has been tried, the results were worse.
*
* Rw is a VCR (voltage controlled resistor):
*
*                        Vdd
*                           |
*              Vdd         _|_
*                 |    +---+ +---- Vw
*                _|_   |
*             +--+ +---o Vg
*             |      __|__
*             |      -----  Rw
*             |      |   |
*     vi -----o------+   +-------- vo
*
* Its gate voltage, assuming triode mode and with Kirchhoff's current law again:
*
*     u*Cox/2*W/L*((nVddt - Vg)^2 - (nVddt - vi)^2 + (nVddt - Vg)^2 - (nVddt - Vw)^2) = 0
*     2*(nVddt - Vg)^2 - (nVddt - vi)^2 - (nVddt - Vw)^2 = 0
*     (nVddt - Vg) = sqrt(((nVddt - vi)^2 + (nVddt - Vw)^2)/2)
*
*     Vg = nVddt - sqrt(((nVddt - vi)^2 + (nVddt - Vw)^2)/2)
*/
class Integrator6581 final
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

	explicit Integrator6581 ( const FilterModelConfig6581& _config ) noexcept
		: nSnake ( _config.getNormalizedCurrentFactor<13> ( FilterModelConfig6581::wlSnake ) )
		, nVddt ( _config.getNormalizedValue ( _config.getVddt () ) )
		, nVt_nVmin ( uint16_t ( _config.getNormalizedValue ( _config.getVth () ) + _config.getNVmin () ) )
		, config ( _config )
		, opAmpRevBiased ( _config.getOpAmpRev () + ( 1 << 15 ) )
		, vcr_nVg ( _config.getVcr_nVg () )
		, vcr_n_Ids_biased ( _config.getVcr_n_Ids_term () + ( 1 << 15 ) - nVt_nVmin )
	{
		state.vx = getRestingPoint ();
	}

	// After a change in the model configuration
	void refresh () noexcept
	{
		nSnake = config.getNormalizedCurrentFactor<13> ( FilterModelConfig6581::wlSnake );
		vcr_n_Ids_biased = config.getVcr_n_Ids_term () + ( 1 << 15 ) - nVt_nVmin;
	}

	// The voltage from the cutoff DAC
	sidinline void setVw ( const uint16_t Vw ) noexcept	{	nVddt_Vw_2 = ( ( nVddt - Vw ) * ( nVddt - Vw ) ) >> 1;	}

	// Output with no charge on the capacitor, where input = output and no current flows
	[[ nodiscard ]] int getRestingPoint () const noexcept	{	return opAmpRevBiased[ 0 ];	}

	// The VCR opens with the voltage, no matter how low the cutoff is. Close to the resting point it's as slow
	// as it should be, but with loud inputs everything happens within a few cycles
	[[ nodiscard ]] static sidinline bool isQuiet ( const int64_t vi ) noexcept	{	return vi > 17'000 && vi < 27'000;	}
	[[ nodiscard ]] static sidinline bool isLoud ( const int64_t vi ) noexcept	{	return vi > 34'000;	}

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

	// One step over a number of cycles, returns vo. 64 bit from the lookups on, so nothing on the way to the
	// result needs a conversion
	[[ nodiscard ]] sidinline int64_t solve ( State& st, const int64_t vi, const int64_t cycles ) const noexcept
	{
		const auto	vx = st.vx;
		const auto	vc = st.vc;

		// Not in subthreshold mode (Vgst > 0), and really in triode mode (Vds < Vgs - Vth)
		assert ( vx < nVddt );
		assert ( vi < nVddt );

		// "Snake" voltages for the triode mode
		const auto	Vgst = unsigned ( nVddt - vx );
		const auto	Vgdt = unsigned ( nVddt - vi );

		const auto	Vgst_2 = Vgst * Vgst;
		const auto	Vgdt_2 = Vgdt * Vgdt;

		// "Snake" current, scaled by (1/m)*2^13*m*2^16*m*2^16*2^-15 = m*2^30
		const auto	n_I_snake = int64_t ( nSnake ) * int ( Vgst_2 - Vgdt_2 ) >> 15;

		// VCR gate voltage, scaled by m*2^16
		// Vg = Vddt - sqrt(((Vddt - Vw)^2 + Vgdt^2)/2)
		const auto	nVg = int64_t ( vcr_nVg[ ( 2 * uint64_t ( nVddt_Vw_2 ) + Vgdt_2 ) >> 17 ] );

		// VCR voltages for the EKV model's table
		const auto	nVg_Vs = nVg - vx;
		assert ( ( nVg_Vs - nVt_nVmin >= -( 1 << 15 ) ) && ( nVg_Vs - nVt_nVmin < ( 1 << 15 ) ) );
		const auto	nVg_Vd = nVg - vi;
		assert ( ( nVg_Vd - nVt_nVmin >= -( 1 << 15 ) ) && ( nVg_Vd - nVt_nVmin < ( 1 << 15 ) ) );

		// VCR current, scaled by m*2^15. The step below makes it m*2^30 like the other one
		const auto	n_I_vcr = int64_t ( vcr_n_Ids_biased[ nVg_Vs ] ) - int64_t ( vcr_n_Ids_biased[ nVg_Vd ] );

		// Change in capacitor charge. The VCR current comes last, everything else can be ready by then
		const auto	newVc = ( vc + cycles * n_I_snake ) + n_I_vcr * ( cycles << 15 );

		// vx = g(vc)
		const auto	index = newVc >> 15;
		assert ( index >= -( 1 << 15 ) && index < ( 1 << 15 ) );
		const auto	newVx = int64_t ( opAmpRevBiased[ index ] );

		st.vc = int ( newVc );
		st.vx = int ( newVx );

		return newVx - ( newVc >> 14 );
	}

private:
	uint16_t		nSnake;
	unsigned		nVddt_Vw_2 = 0;		// (Vddt - Vw)^2 / 2

	const uint16_t	nVddt;
	const uint16_t	nVt_nVmin;

	const FilterModelConfig6581&	config;

	// Their constant offsets are in the pointers already
	const uint16_t* const	opAmpRevBiased;		// by vc >> 15
	const uint16_t* const	vcr_nVg;
	const uint16_t*			vcr_n_Ids_biased;	// by nVg - Vx, instead of kVgt - Vx

	State	state;
};
//-----------------------------------------------------------------------------

}
