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
#include <memory>
#include <optional>

#include "../config.h"
#include "Filter.h"
#include "FilterModelConfig6581.h"
#include "Integrator6581.h"
#include "Settings.h"

namespace libUltraSID::sid
{

/*
* The 6581's filter is a biquad, a loop with two integrators. Bob Yannes has confirmed that, and the theory is in
* "Microelectronic Circuits" by Sedra and Smith. The SID has one more inverter in the feedback from the band-pass,
* so the op-amp of the summer can work in single-ended mode. That makes the output levels independent of Q, just
* as measured on real chips.
*
* Vhp is the output of the summer, Vbp that of the first integrator and Vlp that of the second.
*
* The model is very close to measurements, except for a high resonance with high sustain levels: the SID's op-amps
* are far from ideal then. That changes the volume more than the sound.
*
* They aren't really op-amps, but simple NMOS inverters. With a feedback resistor between input and output, an
* inverter works in an almost linear range, and is like an op-amp for small signals around its switching threshold.
*
* The schematics come from Michael Huth's photographs of the die, vectorized and annotated by Tommi Lempinen.
*
*
* Filter, mixer and output
* ------------------------
*
*               +---------------------------------------------------+
*               |                                                   |
*               |                        +--1R1-- \--+ D7           |
*               |             +---R1--+  |           |              |
*               |             |       |  o--2R1-- \--o D6           |
*               |   +---------o--<A]--o--o           |     $17      |
*               |   |                    o--4R1-- \--o D5  1=open   | (3.5R1)
*               |   |                    |           |              |
*               |   |                    +--8R1-- \--o D4           | (7.0R1)
*               |   |                                |              |
* $17           |   |                    (CAP2B)     |  (CAP1B)     |
* 0=to mixer    |   +--R8--+  +---R8--+      +---C---o      +---C---o
* 1=to filter   |          |  |       |      |       |      |       |
*                ------R8--o--o--[A>--o--Rw--o--[A>--o--Rw--o--[A>--o
*     ve (EXT IN)          |          |              |              |
* D3  \ ---------------R8--o          |              | (CAP2A)      | (CAP1A)
*     |   v3               |          | vhp          | vbp          | vlp
* D2  |   \ -----------R8--o    +-----+              |              |
*     |   |   v2           |    |                    |              |
* D1  |   |   \ -------R8--o    |   +----------------+              |
*     |   |   |   v1       |    |   |                               |
* D0  |   |   |   \ ---R8--+    |   |   +---------------------------+
*     |   |   |   |             |   |   |
*     R6  R6  R6  R6            R6  R6  R6
*     |   |   |   | $18         |   |   |  $18
*     |    \  |   | D7: 1=open   \   \   \ D6 - D4: 0=open
*     |   |   |   |             |   |   |
*     +---o---o---o-------------o---o---+                         12V
*                 |
*                 |               D3 +--/ --1R2--+                 |
*                 |   +---R8--+      |           |  +---R2--+      |
*                 |   |       |   D2 o--/ --2R2--o  |       |  ||--+
*                 +---o--[A>--o------o           o--o--[A>--o--||
*                                 D1 o--/ --4R2--o (4.25R2)    ||--+
*                        $18         |           |                 |
*                        0=open   D0 +--/ --8R2--+ (8.75R2)        |
*
*                                                                  vo (AUDIO
*                                                                      OUT)
*
*
* v1  - voice 1
* v2  - voice 2
* v3  - voice 3
* ve  - ext in
* vhp - highpass output
* vbp - bandpass output
* vlp - lowpass output
* vo  - audio out
* [A> - single ended inverting op-amp (self-biased NMOS inverter)
* Rn  - "resistors", implemented with custom NMOS FETs
* Rw  - cutoff frequency resistor (VCR)
* C   - capacitor
*
*     R2  ~  2.0*R1
*     R6  ~  6.0*R1
*     R8  ~  8.0*R1
*     R24 ~ 24.0*R1
*
* The Rn "resistors" are NMOS FETs, probably to save space on the die. Each is a narrow strip of silicon, a "snake",
* and the longer it is, the higher is its resistance. The gate covers all of it and is fixed at 12V, that keeps the
* FET in triode mode (or linear, or ohmic mode).
*
* It's still not quite a resistor: its resistance increases with the voltage between drain and source. When that
* gets close to the gate's 12V, the FET goes into saturation mode (or active mode), and is nothing like a resistor
* anymore.
*
*
* VCR (voltage controlled resistor)
* ---------------------------------
*
*                Vw
*
*                |
*                |
*                R1
*                |
*         +--R1--o
*         |    __|__
*         |    -----
*         |    |   |
* vi -----o----+   +--o----- vo
*         |           |
*         +----R24----+
*
* vi  - input
* vo  - output
* Rn  - "resistors", implemented with custom NMOS FETs
* Vw  - voltage from 11-bit DAC (frequency cutoff control)
*
* R24 follows from the lowest cutoff frequency: with that and a quiet input, next to no current flows through the
* transistor. For C = 470pF and FCmin = 220Hz (measured):
*
*     FCmin = 1/(2*pi*Rmax*C)
*     Rmax = 1/(2*pi*FCmin*C) = 1/(2*pi*220*470e-12) ~ 1.5MOhm
*
* And from that:
*
*     R24 =  Rmax   ~ 1.5MOhm
*     R1  ~  R24/24 ~  64kOhm
*     R2  ~  2.0*R1 ~ 128kOhm
*     R6  ~  6.0*R1 ~ 384kOhm
*     R8  ~  8.0*R1 ~ 512kOhm
*
* All of them are approximate and for a single chip, others can be very different.
*
*
* Cutoff DAC
* ----------
*
*    12V  10   9   8   7   6   5   4   3   2   1   0   VGND
*      |   |   |   |   |   |   |   |   |   |   |   |     |   Missing
*     2R  2R  2R  2R  2R  2R  2R  2R  2R  2R  2R  2R    2R   termination
*      |   |   |   |   |   |   |   |   |   |   |   |     |
* Vw --o-R-o-R-o-R-o-R-o-R-o-R-o-R-o-R-o-R-o-R-o-R-o-   -+
*
* Bit on:  12V
* Bit off:  5V (VGND)
*
* Like in all DACs of the 6581, the termination to (virtual) ground at bit 0 is missing. The two VCRs are a load on
* the DAC's output too, and it changes with their input signals.
*
*
* "Op-amp" (self-biased NMOS inverter)
* ------------------------------------
*
*                        12V
*
*                         |
*             +-----------o
*             |           |
*             |    +------o
*             |    |      |
*             |    |  ||--+
*             |    +--||
*             |       ||--+
*         ||--+           |
* vi -----||              o---o----- vo
*         ||--+           |   |
*             |       ||--+   |
*             o-------||      |
*             |       ||--+   |
*         ||--+           |   |
*      +--||              |   |
*      |  ||--+           |   |
*      |      |           |   |
*      |      +-----------o   |
*      |                  |   |
*      |                      |
*      |                 GND  |
*      |                      |
*      +----------------------+
*
* vi  - input
* vo  - output
*
* It has two parts. On the right is an NMOS inverter with a saturated load. On the left is its buffer and bias
* input, another inverter with a variable saturated load.
*
* As long as the input impedance is high enough and the output impedance low enough, it can be modeled as a function
* from input to output voltage.
*
*
* Output buffer (NMOS voltage follower)
* -------------------------------------
*
*            12V
*
*             |
*             |
*         ||--+
* vi -----||
*         ||--+
*             |
*             o------ vo
*             |     (AUDIO
*            Rext    OUT)
*             |
*             |
*
*            GND
*
* vi   - input
* vo   - output
* Rext - external resistor, 1kOhm
*
* The voltage follower needs Rext to be complete, 1kOhm is the recommended value. The die has two transistors here,
* but all their terminals are connected, so they can be modeled as one.
*/
template <bool useFilter>
class Filter6581 final : public Filter<useFilter>
{
public:
	Filter6581 ()
		: cutoffDac ( config.getCutoffDac ( 0.5 ) )
		, hpIntegrator ( config )
		, bpIntegrator ( config )
	{
		this->mixer = config.getMixer ();
		this->summer = config.getSummer ();
		this->volume = config.getVolume ();
		this->resonance = config.getResonance ();

		this->Vbp = this->Vlp = hpIntegrator.getRestingPoint ();

		updateCenterFrequency ();

		this->Ve = config.getIdleInput ();
	}

	/**
	* @param last what was set before, only the differences get calculated
	*/
	void setSettings ( const Settings& settings, const std::optional<Settings>& last )
	{
		auto hasNew = [ & ] ( const auto... members )	{	return ! last || ( ... || ( ( *last ).*members != settings.*members ) );	};

		if constexpr ( useFilter )
		{
			const auto	hasNewTransistors = hasNew ( &Settings::hasOldCapacitors, &Settings::filterSaturation );
			const auto	hasNewCurve = hasNew ( &Settings::filterCurve );

			if ( hasNewTransistors )
			{
				config.setTransistors ( settings.hasOldCapacitors, settings.filterSaturation );
				hpIntegrator.refresh ();
				bpIntegrator.refresh ();
			}

			if ( hasNewCurve )
				cutoffDac = config.getCutoffDac ( settings.filterCurve );

			if ( hasNewTransistors || hasNewCurve )
				updateCenterFrequency ();

			if ( hasNew ( &Settings::filterGain ) )
			{
				filterGain = int ( settings.filterGain * ( 1 << 12 ) );
				filterOffset = 32767 * ( ( 1 << 12 ) - filterGain );
			}

			if ( hasNew ( &Settings::filterResonance ) )
				setResonance ( settings.filterResonance );
		}

		if ( hasNew ( &Settings::waveDc ) )
			config.setWaveDc ( settings.waveDc );

		if ( hasNew ( &Settings::extInDc, &Settings::waveDc ) )
			this->Ve = int ( settings.extInDc * config.getIdleInput () );

		if ( hasNew ( &Settings::voiceBias ) )
			config.setVoiceBias ( settings.voiceBias );
	}

	// How the voices have to come in
	[[ nodiscard ]] sidinline const FilterModelConfig::VoiceInput& getVoiceInput () const noexcept	{	return config.getVoiceInput ();	}

	// Where a voice bleeds from the filter into the mixer, its DC has to be removed
	[[ nodiscard ]] sidinline bool needsEnvelope ( const int voice ) const noexcept	{	return useFilter && ( this->routing >> voice & 1 );	}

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
			constexpr auto	inputLeak = int ( 0.06 * ( 1 << 12 ) );

			const auto	hasInput = ( routing & 0x0F ) != 0;

			if ( hasInput )
			{
				for ( auto i = 0u; i < count; ++i )
				{
					auto	inputDc = 0;

					for ( auto v = 0; v < 3; ++v )
						if ( ( routing >> v ) & 1 )
							inputDc += config.getVoiceDc ( steps.envelopes[ v ][ i ] );

					mixed[ i ] = std::max ( mixed[ i ] + ( ( ( filtered[ i ] - inputDc ) * inputLeak ) >> 12 ), 0 );
				}
			}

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

			// The offset belongs to the filter outputs and not to the voices
			const auto	gain = filterGain;
			const auto	offset = routing & 0x70 ? filterOffset : 0;

			// The low-pass and the band-pass are ahead of time by half a step. The average of before and after
			// a step isn't, which takes the filter much closer to one with a step per cycle
			auto smoothOutputs = [ & ] () sidinline_lambda	{	return ( Vlp & mixLp ) + ( Vbp & mixBp );	};

			auto play = [ & ] ( const int voices, const int64_t smooth ) sidinline_lambda
			{
				const auto	outputs = ( ( smooth + ( Vhp & mixHp ) ) * gain + offset ) >> 12;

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
	FilterModelConfig6581	config;

	std::shared_ptr<const FilterModelConfig6581::CutoffDac>	cutoffDac;

	// The VCRs with their capacitors, behind the high-pass and behind the band-pass output
	Integrator6581	hpIntegrator;
	Integrator6581	bpIntegrator;

	// Scaled by 2^12. The offset keeps the middle of the range where it is
	int	filterGain = int ( 0.92 * ( 1 << 12 ) );
	int	filterOffset = 32767 * ( ( 1 << 12 ) - filterGain );

	sidinline void updateCenterFrequency () noexcept override
	{
		if constexpr ( useFilter )
		{
			const auto	Vw = ( *cutoffDac )[ size_t ( this->fc ) ];

			hpIntegrator.setVw ( Vw );
			bpIntegrator.setVw ( Vw );

			this->isSlow = hpIntegrator.isSlow ( this->slowStepCycles );
		}
	}

	void setResonance ( const double resonance )
	{
		config.setResonance ( resonance );

		// The table can be another one now, both pointers have to follow it
		const auto	index = this->currentResonance ? this->currentResonance - this->resonance : 0;

		this->resonance = config.getResonance ();

		if ( this->currentResonance )
			this->currentResonance = this->resonance + index;

		this->settled = false;
	}
};
//-----------------------------------------------------------------------------

}
