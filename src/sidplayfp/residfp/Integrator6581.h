#pragma once
/*
* This file is part of libsidplayfp, a SID player engine.
*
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

#include "FilterModelConfig6581.h"

// uncomment to enable use of the slope factor
// in the EKV model
// actually produces worse results, needs investigation
//#define SLOPE_FACTOR

#ifdef SLOPE_FACTOR
	#include <cmath>
#endif

namespace reSIDfp
{

/**
* Find output voltage in inverting integrator SID op-amp circuits, using a
* single fixpoint iteration step.
*
* A circuit diagram of a MOS 6581 integrator is shown below.
*
*                   +---C---+
*                   |       |
*     vi --o--Rw--o-o--[A>--o-- vo
*          |      | vx
*          +--Rs--+
*
* From Kirchoff's current law it follows that
*
*     IRw + IRs + ICr = 0
*
* Using the formula for current through a capacitor, i = C*dv/dt, we get
*
*     IRw + IRs + C*(vc - vc0)/dt = 0
*     dt/C*(IRw + IRs) + vc - vc0 = 0
*     vc = vc0 - n*(IRw(vi,vx) + IRs(vi,vx))
*
* which may be rewritten as the following iterative fixpoint function:
*
*     vc = vc0 - n*(IRw(vi,g(vc)) + IRs(vi,g(vc)))
*
* To accurately calculate the currents through Rs and Rw, we need to use
* transistor models. Rs has a gate voltage of Vdd = 12V, and can be
* assumed to always be in triode mode. For Rw, the situation is rather
* more complex, as it turns out that this transistor will operate in
* both subthreshold, triode, and saturation modes.
*
* The Shichman-Hodges transistor model routinely used in textbooks may
* be written as follows:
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
* This transistor model is also called the quadratic model.
*
* Note that the equation for the triode mode can be reformulated as
* independent terms depending on Vgs and Vgd, respectively, by the
* following substitution:
*
*     Vds = Vgst - (Vgst - Vds) = Vgst - Vgdt
*
*     Ids = K*W/L*(2*Vgst - Vds)*Vds
*         = K*W/L*(2*Vgst - (Vgst - Vgdt)*(Vgst - Vgdt)
*         = K*W/L*(Vgst + Vgdt)*(Vgst - Vgdt)
*         = K*W/L*(Vgst^2 - Vgdt^2)
*
* This turns out to be a general equation which covers both the triode
* and saturation modes (where the second term is 0 in saturation mode).
* The equation is also symmetrical, i.e. it can calculate negative
* currents without any change of parameters (since the terms for drain
* and source are identical except for the sign).
*
* FIXME: Subthreshold as function of Vgs, Vgd.
*
*     Ids = I0*W/L*e^(Vgst/(Ut/k))   , Vgst < 0               (subthreshold mode)
*
* where
*     I0 = (2 * uCox * Ut^2) / k
*
* The remaining problem with the textbook model is that the transition
* from subthreshold to triode/saturation is not continuous.
*
* Realizing that the subthreshold and triode/saturation modes may both
* be defined by independent (and equal) terms of Vgs and Vds,
* respectively, the corresponding terms can be blended into (equal)
* continuous functions suitable for table lookup.
*
* The EKV model (Enz, Krummenacher and Vittoz) essentially performs this
* blending using an elegant mathematical formulation:
*
*     Ids = Is * (if - ir)
*     Is = ((2 * u*Cox * Ut^2)/k) * W/L
*     if = ln^2(1 + e^((k*(Vg - Vt) - Vs)/(2*Ut))
*     ir = ln^2(1 + e^((k*(Vg - Vt) - Vd)/(2*Ut))
*
* For our purposes, the EKV model preserves two important properties
* discussed above:
*
* - It consists of two independent terms, which can be represented by
*   the same lookup table.
* - It is symmetrical, i.e. it calculates current in both directions,
*   facilitating a branch-free implementation.
*
* Rw in the circuit diagram above is a VCR (voltage controlled resistor),
* as shown in the circuit diagram below.
*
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
*
* In order to calculate the current through the VCR, its gate voltage
* must be determined.
*
* Assuming triode mode and applying Kirchoff's current law, we get the
* following equation for Vg:
*
*     u*Cox/2*W/L*((nVddt - Vg)^2 - (nVddt - vi)^2 + (nVddt - Vg)^2 - (nVddt - Vw)^2) = 0
*     2*(nVddt - Vg)^2 - (nVddt - vi)^2 - (nVddt - Vw)^2 = 0
*     (nVddt - Vg) = sqrt(((nVddt - vi)^2 + (nVddt - Vw)^2)/2)
*
*     Vg = nVddt - sqrt(((nVddt - vi)^2 + (nVddt - Vw)^2)/2)
*/
class Integrator6581 final
{
private:
	const double	wlSnake;
	uint16_t		nSnake;

	#ifdef SLOPE_FACTOR
		// Slope factor n = 1/k
		// where k is the gate coupling coefficient
		// k = Cox/(Cox+Cdep) ~ 0.7 (depends on gate voltage)
		double n = 1.4;
	#endif

	unsigned int	nVddt_Vw_2 = 0;

	const uint16_t	nVddt;
	const uint16_t	nVt;
	const uint16_t	nVmin;
	const uint16_t	nVt_nVmin;

	const FilterModelConfig6581& fmc;

	const uint16_t* const	opamp_rev_biased;	// indexed by vc >> 15, the constant offset is in the pointer
	const uint16_t* const	vcr_nVg;
	const uint16_t*			vcr_n_Ids_biased;	// indexed by nVg - Vx, the constant part of kVgt - Vx is in the pointer

public:
	Integrator6581 ( const FilterModelConfig6581& _fmc )
		: wlSnake ( _fmc.getWL_snake () )
		, nSnake ( _fmc.getNormalizedCurrentFactor<13> ( _fmc.getWL_snake () ) )
		, nVddt ( _fmc.getNormalizedValue ( _fmc.getVddt () ) )
		, nVt ( _fmc.getNormalizedValue ( _fmc.getVth () ) )
		, nVmin ( _fmc.getNVmin () )
		, nVt_nVmin ( uint16_t ( _fmc.getNormalizedValue ( _fmc.getVth () ) + _fmc.getNVmin () ) )
		, fmc ( _fmc )
		, opamp_rev_biased ( _fmc.getOpampRevPtr () + ( 1 << 15 ) )
		, vcr_nVg ( _fmc.getVcr_nVgPtr () )
		, vcr_n_Ids_biased ( _fmc.getVcr_n_Ids_termPtr () + ( 1 << 15 ) - nVt_nVmin )
	{
		state.vx = getRestingPoint ();
	}

	// Output with no charge on the capacitor, where input = output and no current flows
	[[ nodiscard ]] int getRestingPoint () const noexcept { return opamp_rev_biased[ 0 ]; }

	// After a change in the model configuration
	void refresh () noexcept
	{
		nSnake = fmc.getNormalizedCurrentFactor<13> ( wlSnake );
		vcr_n_Ids_biased = fmc.getVcr_n_Ids_termPtr () + ( 1 << 15 ) - nVt_nVmin;
	}

	sidinline void setVw ( uint16_t Vw ) noexcept
	{
		nVddt_Vw_2 = ( ( nVddt - Vw ) * ( nVddt - Vw ) ) >> 1;
	}

	// 64 bit from the lookups on, so nothing on the way to the result needs a conversion
	// cycles = how much time the step covers
	sidinline int64_t solve ( int64_t vi, int64_t cycles ) noexcept	{	return solve ( state, vi, cycles );	}

	// The state from outside, a copy of it can stay in registers during a loop
	struct State final
	{
		int	vx = 0;
		int	vc = 0;

		// No current flows with this input, however long and for any cutoff
		[[ nodiscard ]] sidinline bool isAtRest ( const int64_t vi ) const noexcept { return vi == vx; }
	};

	/**
	* The VCR opens with the voltage, no matter how low the cutoff is. Close to the resting point it's as slow
	* as it should be, but with loud inputs everything happens within a few cycles
	*/
	[[ nodiscard ]] static sidinline bool isQuiet ( const int64_t vi ) noexcept	{	return vi > 17'000 && vi < 27'000;	}
	[[ nodiscard ]] static sidinline bool isLoud ( const int64_t vi ) noexcept	{	return vi > 34'000;	}

	/**
	* Is the cutoff so low that a step of that many cycles is still a small one?
	*/
	[[ nodiscard ]] bool isSlow ( const int cycles ) const noexcept
	{
		// The part of an input change that arrives at the output with one step
		constexpr auto	probe = 1024;
		constexpr auto	limit = int ( 0.2 * probe );

		State	rest { getRestingPoint (), 0 };

		return std::abs ( solve ( rest, rest.vx + probe, cycles ) - getRestingPoint () ) <= limit;
	}

	[[ nodiscard ]] sidinline State getState () const noexcept			{	return state;	}
	sidinline void setState ( const State& newState ) noexcept			{	state = newState;	}

	[[ nodiscard ]] sidinline int64_t solve ( State& st, int64_t vi, int64_t cycles ) const noexcept
	{
		const auto	vx = st.vx;
		const auto	vc = st.vc;

		// Make sure Vgst>0 so we're not in subthreshold mode
		assert ( vx < nVddt );

		// Check that transistor is actually in triode mode
		// Vds < Vgs - Vth
		assert ( vi < nVddt );

		// "Snake" voltages for triode mode calculation.
		const unsigned int Vgst = nVddt - vx;
		const auto	Vgdt = unsigned ( nVddt - vi );

		const unsigned int Vgst_2 = Vgst * Vgst;
		const unsigned int Vgdt_2 = Vgdt * Vgdt;

		// "Snake" current, scaled by (1/m)*2^13*m*2^16*m*2^16*2^-15 = m*2^30
		const auto	n_I_snake = int64_t ( nSnake ) * int ( Vgst_2 - Vgdt_2 ) >> 15;

		// VCR gate voltage.       // Scaled by m*2^16
		// Vg = Vddt - sqrt(((Vddt - Vw)^2 + Vgdt^2)/2)
		#ifdef SLOPE_FACTOR
			const auto	nVgate = int ( vcr_nVg[ ( nVddt_Vw_2 + ( Vgdt_2 >> 1 ) ) >> 16 ] );
			const double nVp = static_cast<double>( nVgate - nVt ) / n; // Pinch-off voltage
			const auto	nVg = int64_t ( nVp + 0.5 ) + nVt;
		#else
			const auto	nVg = int64_t ( vcr_nVg[ ( 2 * uint64_t ( nVddt_Vw_2 ) + Vgdt_2 ) >> 17 ] );
		#endif

		// VCR voltages for EKV model table lookup, 64 bit so they index without a conversion
		const auto	nVg_Vs = nVg - vx;
		assert ( ( nVg_Vs - nVt_nVmin >= -( 1 << 15 ) ) && ( nVg_Vs - nVt_nVmin < ( 1 << 15 ) ) );
		const auto	nVg_Vd = nVg - vi;
		assert ( ( nVg_Vd - nVt_nVmin >= -( 1 << 15 ) ) && ( nVg_Vd - nVt_nVmin < ( 1 << 15 ) ) );

		// VCR current, scaled by m*2^15*2^15 = m*2^30
		#ifdef SLOPE_FACTOR
			const auto	If = vcr_n_Ids_biased[ nVg_Vs ] << 15;
			const auto	Ir = vcr_n_Ids_biased[ nVg_Vd ] << 15;
			const double iVcr = static_cast<double>( If - Ir );
			const int n_I_vcr = static_cast<int>( iVcr * n );

			// estimate new slope factor based on gate voltage
			const double gamma = 1.0;   // body effect factor
			const double phi = 0.8;     // bulk Fermi potential
			const double Vp = nVp / fmc.getN16 ();
			n = 1.0 + ( gamma / ( 2.0 * sqrt ( Vp + phi + 4.0 * fmc.getUt () ) ) );
			assert ( ( n > 1.2 ) && ( n < 1.8 ) );
		#else
			const auto	n_I_vcr = int64_t ( vcr_n_Ids_biased[ nVg_Vs ] ) - int64_t ( vcr_n_Ids_biased[ nVg_Vd ] );
		#endif

		// Change in capacitor charge. The VCR current comes last, everything else can be ready by then
		const auto	newVc = ( vc + cycles * n_I_snake ) + n_I_vcr * ( cycles << 15 );

		// vx = g(vc)
		const auto	tmp = newVc >> 15;
		assert ( tmp >= -( 1 << 15 ) && tmp < ( 1 << 15 ) );
		const auto	newVx = int64_t ( opamp_rev_biased[ tmp ] );

		st.vc = int ( newVc );
		st.vx = int ( newVx );

		// Return vo
		return newVx - ( newVc >> 14 );
	}

private:
	State	state;
};

} // namespace reSIDfp
