#pragma once
/*
* This file is part of libsidplayfp, a SID player engine.
*
* Copyright 2011-2024 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2004,2010 Dag Lem <resid@nimrod.no>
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

#include "Filter.h"
#include "Integrator6581.h"

namespace reSIDfp
{

/**
* The SID filter is modeled with a two-integrator-loop biquadratic filter,
* which has been confirmed by Bob Yannes to be the actual circuit used in
* the SID chip.
*
* Measurements show that excellent emulation of the SID filter is achieved,
* except when high resonance is combined with high sustain levels.
* In this case the SID op-amps are performing less than ideally and are
* causing some peculiar behavior of the SID filter. This however seems to
* have more effect on the overall amplitude than on the color of the sound.
*
* The theory for the filter circuit can be found in "Microelectric Circuits"
* by Adel S. Sedra and Kenneth C. Smith.
* The circuit is modeled based on the explanation found there except that
* an additional inverter is used in the feedback from the bandpass output,
* allowing the summer op-amp to operate in single-ended mode. This yields
* filter outputs with levels independent of Q, which corresponds with the
* results obtained from a real SID.
*
* We have been able to model the summer and the two integrators of the circuit
* to form components of an IIR filter.
* Vhp is the output of the summer, Vbp is the output of the first integrator,
* and Vlp is the output of the second integrator in the filter circuit.
*
* According to Bob Yannes, the active stages of the SID filter are not really
* op-amps. Rather, simple NMOS inverters are used. By biasing an inverter
* into its region of quasi-linear operation using a feedback resistor from
* input to output, a MOS inverter can be made to act like an op-amp for
* small signals centered around the switching threshold.
*
* In 2008, Michael Huth facilitated closer investigation of the SID 6581
* filter circuit by publishing high quality microscope photographs of the die.
* Tommi Lempinen has done an impressive work on re-vectorizing and annotating
* the die photographs, substantially simplifying further analysis of the
* filter circuit.
*
* The filter schematics below are reverse engineered from these re-vectorized
* and annotated die photographs. While the filter first depicted in reSID 0.9
* is a correct model of the basic filter, the schematics are now completed
* with the audio mixer and output stage, including details on intended
* relative resistor values. Also included are schematics for the NMOS FET
* voltage controlled resistors (VCRs) used to control cutoff frequency, the
* DAC which controls the VCRs, the NMOS op-amps, and the output buffer.
*
*
* SID filter / mixer / output
* ---------------------------
* ~~~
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
* ~~~
* Notes:
*
*     R2  ~  2.0*R1
*     R6  ~  6.0*R1
*     R8  ~  8.0*R1
*     R24 ~ 24.0*R1
*
* The Rn "resistors" in the circuit are implemented with custom NMOS FETs,
* probably because of space constraints on the SID die. The silicon substrate
* is laid out in a narrow strip or "snake", with a strip length proportional
* to the intended resistance. The polysilicon gate electrode covers the entire
* silicon substrate and is fixed at 12V in order for the NMOS FET to operate
* in triode mode (a.k.a. linear mode or ohmic mode).
*
* Even in "linear mode", an NMOS FET is only an approximation of a resistor,
* as the apparant resistance increases with increasing drain-to-source
* voltage. If the drain-to-source voltage should approach the gate voltage
* of 12V, the NMOS FET will enter saturation mode (a.k.a. active mode), and
* the NMOS FET will not operate anywhere like a resistor.
*
*
*
* NMOS FET voltage controlled resistor (VCR)
* ------------------------------------------
* ~~~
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
*
* vi  - input
* vo  - output
* Rn  - "resistors", implemented with custom NMOS FETs
* Vw  - voltage from 11-bit DAC (frequency cutoff control)
* ~~~
* Notes:
*
* An approximate value for R24 can be found by using the formula for the
* filter cutoff frequency:
*
*     FCmin = 1/(2*pi*Rmax*C)
*
* Assuming that a the setting for minimum cutoff frequency in combination with
* a low level input signal ensures that only negligible current will flow
* through the transistor in the schematics above, values for FCmin and C can
* be substituted in this formula to find Rmax.
* Using C = 470pF and FCmin = 220Hz (measured value), we get:
*
*     FCmin = 1/(2*pi*Rmax*C)
*     Rmax = 1/(2*pi*FCmin*C) = 1/(2*pi*220*470e-12) ~ 1.5MOhm
*
* From this it follows that:
*     R24 =  Rmax   ~ 1.5MOhm
*     R1  ~  R24/24 ~  64kOhm
*     R2  ~  2.0*R1 ~ 128kOhm
*     R6  ~  6.0*R1 ~ 384kOhm
*     R8  ~  8.0*R1 ~ 512kOhm
*
* Note that these are only approximate values for one particular SID chip,
* due to process variations the values can be substantially different in
* other chips.
*
*
*
* Filter frequency cutoff DAC
* ---------------------------
*
* ~~~
*    12V  10   9   8   7   6   5   4   3   2   1   0   VGND
*      |   |   |   |   |   |   |   |   |   |   |   |     |   Missing
*     2R  2R  2R  2R  2R  2R  2R  2R  2R  2R  2R  2R    2R   termination
*      |   |   |   |   |   |   |   |   |   |   |   |     |
* Vw --o-R-o-R-o-R-o-R-o-R-o-R-o-R-o-R-o-R-o-R-o-R-o-   -+
*
*
* Bit on:  12V
* Bit off:  5V (VGND)
* ~~~
* As is the case with all MOS 6581 DACs, the termination to (virtual) ground
* at bit 0 is missing.
*
* Furthermore, the control of the two VCRs imposes a load on the DAC output
* which varies with the input signals to the VCRs. This can be seen from the
* VCR figure above.
*
*
*
* "Op-amp" (self-biased NMOS inverter)
* ------------------------------------
* ~~~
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
*
* vi  - input
* vo  - output
* ~~~
* Notes:
*
* The schematics above are laid out to show that the "op-amp" logically
* consists of two building blocks; a saturated load NMOS inverter (on the
* right hand side of the schematics) with a buffer / bias input stage
* consisting of a variable saturated load NMOS inverter (on the left hand
* side of the schematics).
*
* Provided a reasonably high input impedance and a reasonably low output
* impedance, the "op-amp" can be modeled as a voltage transfer function
* mapping input voltage to output voltage.
*
*
*
* Output buffer (NMOS voltage follower)
* -------------------------------------
* ~~~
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
* ~~~
* Notes:
*
* The external resistor Rext is needed to complete the NMOS voltage follower,
* this resistor has a recommended value of 1kOhm7.
*
* Die photographs show that actually, two NMOS transistors are used in the
* voltage follower. However the two transistors are coupled in parallel (all
* terminals are pairwise common), which implies that we can model the two
* transistors as one.
*/
template< bool useFilter = true >
class Filter6581 final : public Filter<useFilter>
{
private:
	FilterModelConfig6581	fmc6581;

	const uint16_t* f0_dac = nullptr;

	Integrator6581	hpIntegrator;	// VCR + associated capacitor connected to highpass output
	Integrator6581	bpIntegrator;	// VCR + associated capacitor connected to bandpass output

	int	filterGain = int ( 0.92 * ( 1 << 12 ) );				// Filter gain
	int	filterOffset = 32767 * ( ( 1 << 12 ) - filterGain );	// Filter offset, used to adjust the filter output to the correct level

protected:
	/**
	* Set filter cutoff frequency.
	*/
	sidinline void updatedCenterFrequency () noexcept override
	{
		if constexpr ( useFilter )
		{
			const auto	Vw = f0_dac[ this->fc ];

			hpIntegrator.setVw ( Vw );
			bpIntegrator.setVw ( Vw );

			this->isSlow = hpIntegrator.isSlow ( this->slowStepCycles );
		}
	}

public:
	Filter6581 ()
		: Filter<useFilter> ( fmc6581 )
		, f0_dac ( fmc6581.getDAC ( 0.5 ) )
		, hpIntegrator ( fmc6581 )
		, bpIntegrator ( fmc6581 )
	{
		// The base class is constructed before the model configuration, so it can't do this
		this->mixer = fmc6581.getMixer ();
		this->summer = fmc6581.getSummer ();
		this->volume = fmc6581.getVolume ();
		this->resonance = fmc6581.getResonance ();

		this->Vbp = this->Vlp = hpIntegrator.getRestingPoint ();

		updatedCenterFrequency ();

		input ( 0 );
	}

	~Filter6581 () override
	{
		delete[] f0_dac;
	}

	/**
	* Its DC gets removed where a voice bleeds from the filter into the mixer
	*/
	[[ nodiscard ]] sidinline bool needsEnvelope ( const int voice ) const noexcept	{	return useFilter && ( this->filterModeRouting >> voice & 1 );	}

	/**
	* How the voices have to come in
	*/
	[[ nodiscard ]] sidinline const FilterModelConfig::VoiceInput& getVoiceInput () const noexcept	{	return fmc6581.getVoiceInput ();	}

	/**
	* Clock a number of steps
	*
	* @param cycles the length of each step, up to 8
	* @param next gets the output of each step
	*/
	template <typename Steps, typename Fn>
	sidinline void clock ( const Steps& steps, const unsigned count, const unsigned cycles, Fn&& next ) noexcept
	{
		constexpr int	leakMutedV3 = static_cast<int>( 0.02 * ( 1 << 12 ) );	// muted voice3 transistor leak

		// The voices, straight into the mixer or into the filter
		int	mixed[ Steps::maxSteps ];
		int	filtered[ Steps::maxSteps ];

		const auto	routing = useFilter ? this->filterModeRouting : 0;

		std::fill_n ( mixed, count, routing & 8 ? 0 : this->Ve );
		std::fill_n ( filtered, count, routing & 8 ? this->Ve : 0 );

		for ( auto v = 0; v < 3; ++v )
		{
			const auto	target = ( routing >> v ) & 1 ? filtered : mixed;

			if ( v == 2 && this->voice3LeakIdx )
				for ( auto i = 0u; i < count; ++i )
					target[ i ] += ( steps.voltages[ v ][ i ] * leakMutedV3 ) >> 12;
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
			constexpr auto	leakInput = static_cast<int>( 0.06 * ( 1 << 12 ) );

			const auto	hasInput = ( routing & 0x0F ) != 0;

			if ( hasInput )
				for ( auto i = 0u; i < count; ++i )
				{
					auto	inputDC = 0;
					for ( auto v = 0; v < 3; ++v )
						if ( ( routing >> v ) & 1 )
							inputDC += fmc6581.getNormalizedVoiceDC ( steps.envelopes[ v ][ i ] );

					mixed[ i ] = std::max ( mixed[ i ] + ( ( ( filtered[ i ] - inputDC ) * leakInput ) >> 12 ), 0 );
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

	/**
	* Set filter curve
	*
	* @param curvePosition 0 .. 1, where 0 sets center frequency high ("light") and 1 sets it low ("dark"), default is 0.5
	*/
	void setFilterCurve ( double curvePosition ) noexcept
	{
		delete[] f0_dac;
		f0_dac = fmc6581.getDAC ( curvePosition );
		updatedCenterFrequency ();
	}

	/**
	* Set filter range
	*
	* @param newUCox 1...40, 20 is the default value for 6581
	* @param oldCap true/false 450...2400, 470 is the default value for newer boards, older boards used 2200
	*/
	void setFilter_uCoxAndCap ( double uCox, bool oldCap ) noexcept
	{
		fmc6581.setFilter_uCoxAndCap ( uCox, oldCap );
		hpIntegrator.refresh ();
		bpIntegrator.refresh ();
		updatedCenterFrequency ();
	}

	/**
	* Set filter gain
	*
	* @param adjustment 0 .. 2
	*/
	void setFilterGain ( double adjustment ) noexcept
	{
		filterGain = int ( adjustment * ( 1 << 12 ) );
		filterOffset = 32767 * ( ( 1 << 12 ) - filterGain );
	}

	/**
	* Set filter saturation/distortion amount.
	*
	* Blends the VCR transistor model in vcr_n_Ids_term between the full EKV
	* log²(1+eˣ) curve (saturation=1.0) and a linear approximation of it
	* (saturation=0.0). The linear approximation matches the EKV slope at the
	* operating point (x=0), so the filter's small-signal gain and cutoff frequency
	* are preserved at all values. Only the large-signal harmonic content changes.
	* The hot path is unaffected; the blend is baked into the table at build time.
	*
	* @param saturation  0.0 = fully linear (no distortion), 1.0 = original EKV (default)
	*/
	void setFilterSaturation ( double saturation ) noexcept
	{
		fmc6581.setVcrSaturation ( saturation );
		hpIntegrator.refresh ();
		bpIntegrator.refresh ();
		updatedCenterFrequency ();
	}

	/**
	* Set resonance strength.
	*
	* The filter is a two-integrator loop whose resonance feedback is the 1/Q
	* term; weakening resonance adds a constant floor to that feedback across
	* all 16 resonance registers - including register 15, whose feedback is 0 -
	* modelling weak/"broken" 6581 chips whose resonance never narrowed much.
	* Bandwidth and resonance are the same parameter in this topology, so less
	* resonance also means a wider band (at 1 kHz cutoff, 0 ≈ +1 kHz).
	*
	* Rebuilds a resonance table, so this is a config-time control, not per-sample.
	*
	* @param resonance 1 = stock chip, 0 = no resonance peak at all
	*/
	void setResonance ( double resonance ) noexcept
	{
		fmc6581.setResonance ( resonance );

		// A non-default resonance swaps in this instance's own table, so both
		// cached pointers have to follow it
		const auto	resonanceIndex = this->currentResonance ? this->currentResonance - this->resonance : 0;

		this->resonance = fmc6581.getResonance ();

		if ( this->currentResonance )
			this->currentResonance = this->resonance + resonanceIndex;

		this->settled = false;
	}

	/**
	* Scale the DC a grounded EXT-IN pin feeds into the mix - constant, not
	* envelope-scaled, so it shifts the digi baseline even with idle voices
	*
	* @param adjustment 1 = chip default ( input ( 0 ) ), 0 = no DC; not clamped
	*/
	void setExtInDC ( double adjustment ) noexcept
	{
		this->Ve = int ( adjustment * fmc6581.getNormalizedVoice ( 0.0f, 0 ) );
	}

	/**
	* Set Voice DC drift
	*
	* @param adjustment 0 .. 1, where 0 has no drift at all and 1 is with full drift
	*/
	void setVoiceDCDrift ( double adjustment ) noexcept
	{
		fmc6581.setVoiceDCDrift ( adjustment );
	}

	/**
	* Set voice DC bias, the per-chip spread of the ~5V voice operating point -
	* the $d418 digi-loudness spread
	*
	* @param bias -1 .. 1 (clamped), 0 = nominal chip, ~ -5 .. +5 dB of digi
	*/
	void setVoiceDCBias ( double bias ) noexcept
	{
		fmc6581.setVoiceDCBias ( bias );
	}

	/**
	* Set waveform DAC DC offset, the envelope-scaled part of the digi volume
	*
	* @param adjustment 0 is a centered waveform DAC, 1 the full offset of the real chip; not clamped, >1 exaggerates
	*/
	void setWaveDCOffset ( double adjustment ) noexcept
	{
		fmc6581.setWaveDCOffset ( adjustment );
	}

	/**
	* Apply a signal to EXT-IN
	*
	* @param input a signed 16 bit sample
	*/
	void input ( int16_t _input ) noexcept { this->Ve = fmc6581.getNormalizedVoice ( _input / 32768.0f, 0 ); }
};


} // namespace reSIDfp
