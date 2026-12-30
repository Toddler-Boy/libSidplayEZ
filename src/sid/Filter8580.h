#pragma once
/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2024 Leandro Nini <drfiemost@users.sourceforge.net>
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

#include <algorithm>
#include <cstdint>

#include "../config.h"
#include "Filter.h"
#include "FilterModelConfig8580.h"
#include "Integrator8580.h"

namespace libUltraSID::sid
{

/*
* The 8580's filter was redesigned to be more linear and to depend less on the temperature. It has real op-amps and
* another way to set the resonance.
*
* The schematics come from Michael Huth's photographs of the die, vectorized and annotated by Tommi Lempinen. The
* circuit analysis is by ttlworks from forum.6502.org.
*
*
* Filter, mixer and output
* ------------------------
*
*               +---------------------------------------------------+
*               |    $17      +----Rf-+                             |
*               |             |       |                             |
*               |      D4&!D5 o- \-R3-o                             |
*               |             |       |                    $17      |
*               |     !D4&!D5 o- \-R2-o                             |
*               |             |       |  +---R8-- \--+  !D6&D7      |
*               |      D4&!D5 o- \-R1-o  |           |              |
*               |             |       |  o---RC-- \--o   D6&D7      |
*               |   +---------o--<A]--o--o           |              |
*               |   |                    o---R4-- \--o  D6&!D7      |
*               |   |                    |           |              |
*               |   |                    +---Ri-- \--o !D6&!D7      |
*               |   |                                |              |
* $17           |   |                    (CAP2B)     |  (CAP1B)     |
* 0=to mixer    |   +--R7--+  +---R7--+      +---C---o      +---C---o
* 1=to filter   |          |  |       |      |       |      |       |
*               +------R7--o--o--[A>--o--Rfc-o--[A>--o--Rfc-o--[A>--o
*     ve (EXT IN)          |          |              |              |
* D3  \ --------------R12--o          |              | (CAP2A)      | (CAP1A)
*     |   v3               |          | vhp          | vbp          | vlp
* D2  |   \ -----------R7--o    +-----+              |              |
*     |   |   v2           |    |                    |              |
* D1  |   |   \ -------R7--o    |   +----------------+              |
*     |   |   |   v1       |    |   |                               |
* D0  |   |   |   \ ---R7--+    |   |   +---------------------------+
*     |   |   |   |             |   |   |
*     R9  R5  R5  R5            R5  R5  R5
*     |   |   |   | $18         |   |   |  $18
*     |    \  |   | D7: 1=open   \   \   \ D6 - D4: 0=open
*     |   |   |   |             |   |   |
*     +---o---o---o-------------o---o---+
*                 |
*                 |               D3 +--/ --1R4--+
*                 |   +---R8--+      |           |  +---R2--+
*                 |   |       |   D2 o--/ --2R4--o  |       |
*                 +---o--[A>--o------o           o--o--[A>--o-- vo (AUDIO OUT)
*                                 D1 o--/ --4R4--o
*                        $18         |           |
*                        0=open   D0 +--/ --8R4--+
*
*
* Resonance
* ---------
*
* Two tiny DACs control the resistance at the input and in the feedback. The bits of register $17 switch their
* "resistors" like this:
*
* feedback:
* R1: bit4&!bit5
* R2: !bit4&bit5
* R3: bit4&bit5
* Rf: always on
*
* input:
* R4: bit6&!bit7
* R8: !bit6&bit7
* RC: bit6&bit7
* Ri: !(R4|R8|RC) = !(bit6|bit7) = !bit6&!bit7
*
* Their approximate values, by the length of the channels:
*
* R1 = 15.3*Ri
* R2 =  7.3*Ri
* R3 =  4.7*Ri
* Rf =  1.4*Ri
* R4 =  1.4*Ri
* R8 =  2.0*Ri
* RC =  2.8*Ri
*
* With an ideal op-amp, that makes 1/Q about:
*
* res  feedback  input  -gain (1/Q)
* ---  --------  -----  ----------
*  0   Rf        Ri     Rf/Ri      = 1/(Ri*(1/Rf))      = 1/0.71
*  1   Rf|R1     Ri     (Rf|R1)/Ri = 1/(Ri*(1/Rf+1/R1)) = 1/0.78
*  2   Rf|R2     Ri     (Rf|R2)/Ri = 1/(Ri*(1/Rf+1/R2)) = 1/0.85
*  3   Rf|R3     Ri     (Rf|R3)/Ri = 1/(Ri*(1/Rf+1/R3)) = 1/0.92
*  4   Rf        R4     Rf/R4      = 1/(R4*(1/Rf))      = 1/1.00
*  5   Rf|R1     R4     (Rf|R1)/R4 = 1/(R4*(1/Rf+1/R1)) = 1/1.10
*  6   Rf|R2     R4     (Rf|R2)/R4 = 1/(R4*(1/Rf+1/R2)) = 1/1.20
*  7   Rf|R3     R4     (Rf|R3)/R4 = 1/(R4*(1/Rf+1/R3)) = 1/1.30
*  8   Rf        R8     Rf/R8      = 1/(R8*(1/Rf))      = 1/1.43
*  9   Rf|R1     R8     (Rf|R1)/R8 = 1/(R8*(1/Rf+1/R1)) = 1/1.56
*  A   Rf|R2     R8     (Rf|R2)/R8 = 1/(R8*(1/Rf+1/R2)) = 1/1.70
*  B   Rf|R3     R8     (Rf|R3)/R8 = 1/(R8*(1/Rf+1/R3)) = 1/1.86
*  C   Rf        RC     Rf/RC      = 1/(RC*(1/Rf))      = 1/2.00
*  D   Rf|R1     RC     (Rf|R1)/RC = 1/(RC*(1/Rf+1/R1)) = 1/2.18
*  E   Rf|R2     RC     (Rf|R2)/RC = 1/(RC*(1/Rf+1/R2)) = 1/2.38
*  F   Rf|R3     RC     (Rf|R3)/RC = 1/(RC*(1/Rf+1/R3)) = 1/2.60
*
* So this must be the function they had in mind:
*
*    1/Q = 2^(1/2)*2^(-x/8) = 2^(1/2 - x/8) = 2^((4 - x)/8)
*
*
* Op-amps
* -------
*
* Temperature compensated differential amplifier:
*
*                9V
*
*                |
*      +-------o-o-o-------+
*      |       |   |       |
*      |       R   R       |
*      +--||   |   |   ||--+
*         ||---o   o---||
*      +--||   |   |   ||--+
*      |       |   |       |
*      o-----+ |   |       o--- Va
*      |     | |   |       |
*      +--|| | |   |   ||--+
*         ||-o-+---+---||
*      +--||   |   |   ||--+
*      |       |   |       |
*              |   |
*     GND      |   |      GND
*          ||--+   +--||
* in- -----||         ||------ in+
*          ||----o----||
*                |
*                8 Current sink
*                |
*
*               GND
*
* Inverter and non-inverting output amplifier:
*
* Va ---o---||-------------------o--------------------+
*       |                        |               9V   |
*       |             +----------+----------+     |   |
*       |        9V   |          |     9V   | ||--+   |
*       |         |   |      9V  |      |   +-||      |
*       |         R   |       |  |  ||--+     ||--+   |
*       |         |   |   ||--+  +--||            o---o--- Vout
*       |         o---o---||        ||--+     ||--+
*       |         |       ||--+         o-----||
*       |     ||--+           |     ||--+     ||--+
*       +-----||              o-----||            |
*             ||--+           |     ||--+
*                 |           R         |        GND
*                             |
*                GND                   GND
*                            GND
*
*
* Virtual ground
* --------------
*
* A voltage divider made of polysilicon resistors gives the op-amps of the filter the voltage for their positive input.
*
*     5V
*          +----------+
*      |   |   |\     |
*      R1  +---|-\    |
* 5V   |       |A >---o--- Vref
*      o-------|+/
*  |   |       |/
* R10  R4
*  |   |
*  o---+
*  |
* R10
*  |
*
* GND
*
* Rn = n*R1
*
*
* Rfc, the resistor ladder of the cutoff DACs
* -------------------------------------------
*
* The register has 11 bits, but the DACs have 12. With all 11 bits at 0 their resistance would be infinite, so a NOR
* gate below them looks for that and switches on the lowest of the 12 (R0) then.
*
*     ----o---o--...--o---o---o---
*         |   |       |   |   |
*       Rb10 Rb9 ... Rb1 Rb0  R0
*         |   |       |   |   |
*     ----o---o--...--o---o---o---
*
*
* Switched capacitor voltage divider
* ----------------------------------
*
* It makes the gate voltage of the cutoff DACs. A FET close to them works as a temperature sensor and changes that
* voltage, so the temperature has less effect on the cutoff.
*
* An asynchronous 3 bit counter, clocked by PHI2, drives two big capacitors, and their AC resistances are the voltage
* divider. As PHI2 isn't the same for PAL and NTSC, that might shift the cutoff by about 4 %.
*
*                                |\  OpAmp has a smaller capacitor than the other OPs
*                        Vref ---|+\
*                                |A >---o--- Vdac
*                        +-------|-/    |
*                        |       |/     |
*                        |              |
*       C1               |     C2       |
*   +---||---o---+   +---o-----||-------o
*   |        |   |   |   |              |
*   o----+   |   -----   |              |
*   |    |   |   -----   +----+   +-----o
*   |    -----     |          |   |     |
*   |    -----     |          -----     |
*   |      |       |          -----     |
*   |    +-----------+          |       |
*        | /Q      Q |          +-------+
*  GND   +-----------+      FET close to DAC
*        |   clk/8   |      working as temperature sensor
*        +-----------+
*/
template <bool useFilter>
class Filter8580 final : public Filter<useFilter>
{
public:
	Filter8580 ()
		: hpIntegrator ( config )
		, bpIntegrator ( config )
	{
		this->mixer = config.getMixer ();
		this->summer = config.getSummer ();
		this->volume = config.getVolume ();
		this->resonance = config.getResonance ();

		this->Vbp = this->Vlp = hpIntegrator.getRestingPoint ();

		// W/L of the lowest bit, every other bit has twice as much as the one before. R0 has half of it
		constexpr auto	lowestWl = 0.00615;

		cutoffDac[ 0 ] = lowestWl / 2.0;

		for ( auto i = 1; i < 2048; ++i )
		{
			auto	wl = 0.0;
			auto	bitWl = lowestWl;

			for ( auto bit = 0; bit < 11; ++bit )
			{
				if ( i & ( 1 << bit ) )
					wl += bitWl;

				bitWl *= 2.0;
			}

			cutoffDac[ i ] = wl;
		}

		updateCenterFrequency ();

		// Makes digis extremely quiet, but there are no clicks and pops
		this->Ve = config.getVoiceDc ();
	}

	// How the voices have to come in
	[[ nodiscard ]] sidinline const FilterModelConfig::VoiceInput& getVoiceInput () const noexcept	{	return config.getVoiceInput ();	}

	// The DC of a voice is always the same
	[[ nodiscard ]] static sidinline bool needsEnvelope ( int ) noexcept	{	return false;	}

	/**
	* @param steps the voices during each step
	* @param cycles the length of a step, up to 8
	* @param next gets the output of each step
	*/
	template <typename Steps, typename Fn>
	sidinline void clock ( const Steps& steps, const unsigned count, const unsigned cycles, Fn&& next ) noexcept
	{
		// Through the transistor that switches voice 3 off
		constexpr auto	voice3Leak = int ( 0.02 * ( 1 << 12 ) );

		// The voices, straight into the mixer or into the filter
		int	mixed[ Steps::maxSteps ];
		int	filtered[ Steps::maxSteps ];

		const auto	routing = useFilter ? this->routing : 0;

		std::fill_n ( mixed, count, routing & 8 ? 0 : this->Ve );
		std::fill_n ( filtered, count, routing & 8 ? this->Ve : 0 );

		for ( auto v = 0; v < 3; ++v )
		{
			const auto	target = ( routing >> v ) & 1 ? filtered : mixed;

			if ( v == 2 && this->isVoice3Muted )
				for ( auto i = 0u; i < count; ++i )
					target[ i ] += ( steps.voltages[ v ][ i ] * voice3Leak ) >> 12;
			else
				for ( auto i = 0u; i < count; ++i )
					target[ i ] += steps.voltages[ v ][ i ];
		}

		const auto	volumes = this->currentVolume;
		const auto	mixer = this->currentMixer;

		if constexpr ( ! useFilter )
		{
			for ( auto i = 0u; i < count; ++i )
				next ( volumes[ mixer[ mixed[ i ] ] ] );
		}
		else
		{
			// Filter input bleeds into the mixer, without its DC
			constexpr auto	inputLeak = int ( 0.04 * ( 1 << 12 ) );

			const auto	hasInput = ( routing & 0x0F ) != 0;

			if ( hasInput )
				for ( auto i = 0u; i < count; ++i )
					mixed[ i ] = std::max ( mixed[ i ] + ( ( ( filtered[ i ] - config.getFilterInputDc ( routing & 0x0F ) ) * inputLeak ) >> 12 ), 0 );

			const auto	summer = this->currentSummer;
			const auto	resonance = this->currentResonance;

			auto	Vlp = int64_t ( this->Vlp );
			auto	Vbp = int64_t ( this->Vbp );
			auto	Vhp = int64_t ( this->Vhp );

			auto	hp = hpIntegrator.getState ();
			auto	bp = bpIntegrator.getState ();
			auto	settled = this->settled;

			auto highPass = [ & ] ( const int64_t input ) sidinline_lambda	{	return int64_t ( summer[ resonance[ Vbp ] + input + Vlp ] );	};

			// Vhp has to be up to date
			auto integrate = [ & ] ( const int64_t stepCycles ) sidinline_lambda
			{
				const auto	oldVbp = Vbp;
				const auto	oldVlp = Vlp;

				Vbp = hpIntegrator.solve ( hp, Vhp, stepCycles );
				Vlp = bpIntegrator.solve ( bp, Vbp, stepCycles );

				if ( ! hasInput )
					settled = Vbp == oldVbp && Vlp == oldVlp && hp.isAtRest ( Vhp ) && bp.isAtRest ( Vbp );
			};

			auto takeStep = [ & ] ( const int64_t input ) sidinline_lambda
			{
				Vhp = highPass ( input );

				if ( hpIntegrator.isLoud ( Vhp ) ) [[ unlikely ]]
				{
					for ( auto left = cycles; left; --left )
					{
						integrate ( 1 );
						Vhp = highPass ( input );
					}
				}
				else
				{
					integrate ( cycles );
				}
			};

			// All bits set = this output goes into the mix
			const auto	mixLp = -int64_t ( ( routing >> 4 ) & 1 );
			const auto	mixBp = -int64_t ( ( routing >> 5 ) & 1 );
			const auto	mixHp = -int64_t ( ( routing >> 6 ) & 1 );

			// The low-pass and the band-pass are ahead of time by half a step. The average of before and after
			// a step isn't, which takes the filter much closer to one with a step per cycle
			auto smoothOutputs = [ & ] () sidinline_lambda	{	return ( Vlp & mixLp ) + ( Vbp & mixBp );	};

			auto play = [ & ] ( const int voices, const int64_t smooth ) sidinline_lambda
			{
				const auto	outputs = smooth + ( Vhp & mixHp );

				next ( volumes[ mixer[ voices + outputs ] ] );
			};

			auto	i = 0u;

			auto playStep = [ & ] ( const unsigned index ) sidinline_lambda
			{
				const auto	before = smoothOutputs ();

				if ( ! settled )
					takeStep ( filtered[ index ] );

				play ( mixed[ index ], ( before + smoothOutputs () ) >> 1 );
			};

			// The high-pass needs every step, the others are smooth enough with a low cutoff
			if ( this->isSlow && ! mixHp )
			{
				for ( ; i + 1 < count && ! settled; i += 2 )
				{
					Vhp = highPass ( ( filtered[ i ] + filtered[ i + 1 ] ) >> 1 );

					if ( hpIntegrator.isQuiet ( Vhp ) && hpIntegrator.isQuiet ( Vbp ) ) [[ likely ]]
					{
						const auto	before = smoothOutputs ();
						integrate ( 2 * cycles );

						play ( mixed[ i ], before );
						play ( mixed[ i + 1 ], ( before + smoothOutputs () ) >> 1 );
					}
					else
					{
						playStep ( i );
						playStep ( i + 1 );
					}
				}
			}

			for ( ; i < count; ++i )
				playStep ( i );

			this->settled = settled;

			this->Vlp = int ( Vlp );
			this->Vbp = int ( Vbp );
			this->Vhp = int ( Vhp );

			hpIntegrator.setState ( hp );
			bpIntegrator.setState ( bp );
		}
	}
private:
	FilterModelConfig8580	config;

	// The cutoff DACs with their capacitors, behind the high-pass and behind the band-pass output
	Integrator8580	hpIntegrator;
	Integrator8580	bpIntegrator;

	// W/L for each value of the register
	double	cutoffDac[ 2048 ];

	sidinline void updateCenterFrequency () noexcept override
	{
		if constexpr ( useFilter )
		{
			const auto	wl = cutoffDac[ this->fc ];

			hpIntegrator.setFc ( wl );
			bpIntegrator.setFc ( wl );

			this->isSlow = hpIntegrator.isSlow ( this->slowStepCycles );
		}
	}
};
//-----------------------------------------------------------------------------

}
