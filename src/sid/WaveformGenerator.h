#pragma once
/*
* This file is part of libUltra64, based on libsidplayfp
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

#include <algorithm>
#include <array>
#include <cstdint>

#include "../config.h"
#include "VoiceTables.h"
#include "WaveformCalculator.h"

namespace libUltra64::sid
{

/**
* An oscillator with its waveforms. It's a 24 bit accumulator that adds up the frequency, one step per
* cycle. The test bit sets it to zero and holds it there. The waveforms are:
*
* - None: the input of the DAC floats. It keeps its last value until the charge has leaked away
*
* - Triangle: the upper 12 bits of the accumulator. The top bit inverts the 11 below, that makes the
*   falling edge. Then it's dropped and the others move up by one: half the resolution, full amplitude.
*   Ring modulation replaces the top bit with top bit EOR NOT top bit of the other oscillator
*
* - Sawtooth: the upper 12 bits as they are
*
* - Pulse: a 12 bit comparator, all bits are high while the upper 12 bits are not below the pulse width.
*   The result arrives one cycle after the compare. The test bit holds it high, whatever the width
*
* - Noise: 8 bits of a 23 bit shift register, the lower 4 bits of the waveform are grounded. It shifts
*   two cycles after bit 19 of the accumulator went high
*
*                    reset  +--------------------------------------------+
*                      |    |                                            |
*               test--OR-->EOR<--+                                       |
*                      |         |                                       |
*                      2 2 2 1 1 1 1 1 1 1 1 1 1                         |
*     Register bits:   2 1 0 9 8 7 6 5 4 3 2 1 0 9 8 7 6 5 4 3 2 1 0 <---+
*                          |   |       |     |   |       |     |   |
*     Waveform bits:       1   1       9     8   7       6     5   4
*                          1   0
*
*
* The shift takes three cycles:
*
* - Cycle 0: bit 19 goes high. The noise register works as always, the output may pull some bits down
*
* - Cycle 1, first phase: the bits are connected to each other, each one is latched into the next.
*   The output may overwrite what's latched
*
* - Cycle 2, second phase: the latched values become active in the first half of the cycle, from the
*   second half on everything is back to normal
*
* While test or reset is active, the first phase repeats with every cycle. The second one follows when
* it's released.
*
*      |       |    bit n     |   bit n+1
*      | bit19 | latch output | latch output
* -----+-------+--------------+--------------
* phi1 |   0   |   A <-> A    |   B <-> B
* phi2 |   0   |   A <-> A    |   B <-> B
* -----+-------+--------------+--------------
* phi1 |   1   |   A <-> A    |   B <-> B      <- bit 19 goes high
* phi2 |   1   |   A <-> A    |   B <-> B
* -----+-------+--------------+--------------
* phi1 |   1   |   X     A  --|-> A     B      <- first phase
* phi2 |   1   |   X     A  --|-> A     B
* -----+-------+--------------+--------------
* phi1 |   1   |   X --> X    |   A --> A      <- second phase
* phi2 |   1   |   X <-> X    |   A <-> A
*
*
* Normal cycles: c1 and c2 are closed. When noise is combined with another waveform, the output bits
* pull down the bits of the register they come from
*
*        noi_out_x             noi_out_x+1
*          ^                     ^
*          |                     |
*          +-------------+       +-------------+
*          |             |       |             |
*          +---o<|---+   |       +---o<|---+   |
*          |         |   |       |         |   |
*       c2 |      c1 |   |    c2 |      c1 |   |
*          |         |   |       |         |   |
*  >---/---+---|>o---+   +---/---+---|>o---+   +---/--->
*      LC                    LC                    LC
*
*
* First phase: c1 and c2 are open. The bits float, the output of combined waveforms drives them, or
* they slowly go high
*
*        noi_out_x             noi_out_x+1
*          ^                     ^
*          |                     |
*          +-------------+       +-------------+
*          |             |       |             |
*          +---o<|---+   |       +---o<|---+   |
*          |         |   |       |         |   |
*       c2 /      c1 /   |    c2 /      c1 /   |
*          |         |   |       |         |   |
*  >-------+---|>o---+   +-------+---|>o---+   +------->
*      LC                    LC                    LC
*
*
* Second phase, phi1: c1 is closed, the value of noi_out_x-1 enters the bit. At phi2 c2 closes, too
*
*        noi_out_x             noi_out_x+1
*          ^                     ^
*          |                     |
*          +-------------+       +-------------+
*          |             |       |             |
*          +---o<|---+   |       +---o<|---+   |
*          |         |   |       |         |   |
*       c2 /      c1 |   |    c2 /      c1 |   |
*          |         |   |       |         |   |
*  >---/---+---|>o---+   +---/---+---|>o---+   +---/--->
*      LC                    LC                    LC
*/
template <bool is6581>
class WaveformGenerator final
{
public:
	// The accumulator as another voice sees it, it moves by the same step every cycle
	struct Phase final
	{
		unsigned	accumulator;
		unsigned	step;

		sidinline void clock ( const unsigned cycles ) noexcept	{	accumulator = ( accumulator + step * cycles ) & 0xFFFFFF;	}
	};

	// clockSteps () works in steps of that many cycles
	static constexpr auto	stepCycles = 8u;

	// The current waveform goes on with the new tables
	void setTables ( const VoiceTables& newTables ) noexcept
	{
		tables = &newTables;
		selectTables ();
	}

	// For 6581s whose sawtooth with pulse doesn't pull down the top bit of the accumulator
	void setUltraSawPulse ( const bool isOn ) noexcept
	{
		hasUltraSawPulse = isOn;
		updateMsbPulldown ();
	}

	// How fast charges leak away: 1 = a warm R4, about 10 = a warm R3, below 1 = colder. An 8580 ignores it
	void setLeakageRate ( const double newRate ) noexcept
	{
		if constexpr ( is6581 )
		{
			const auto	rate = std::clamp ( newRate, 0.1, 20.0 );

			dacHold = unsigned ( dacHold6581 / rate );
			noiseHold = unsigned ( noiseHold6581 / rate );
			dacFade = unsigned ( dacFade6581 / rate );
			noiseFade = unsigned ( noiseFade6581 / rate );
		}
	}

	// Everything but the accumulator, a reset doesn't touch that one
	void reset () noexcept
	{
		freq = 0;
		pw = 0;

		isMsbRising = false;
		pullsMsbDown = false;

		waveform = 0;
		osc3 = 0;

		test = false;
		sync = false;

		wave = nullptr;
		pulldown = nullptr;

		ringMsbMask = 0;
		noNoise = 0xFFF;
		noPulse = 0xFFF;
		pulseOutput = 0xFFF;

		// The end of a reset clocks the register once, bit 0 goes low: ( bit 22 | reset ) ^ bit 17 = 1 ^ 1
		shiftRegisterReset = 0;
		shiftRegister = allOnes;
		testOrReset = true;
		shiftLatch = shiftRegister;
		shiftPhase2 ( 0, 0 );

		shiftPipeline = 0;
		pendingShifts = 0;

		waveformOutput = 0;
		floatingOutputTtl = 0;
	}

	// Frequency in Hz = freq * clock / 2^24, pulse width in % = pw / 40.95
	void writeFrequencyLow ( const uint8_t value ) noexcept	{	freq = ( freq & 0xFF00 ) | value;		}
	void writeFrequencyHigh ( const uint8_t value ) noexcept	{	freq = ( value << 8 ) | ( freq & 0xFF );	}
	void writePulseWidthLow ( const uint8_t value ) noexcept	{	pw = ( pw & 0xF00 ) | value;			}
	void writePulseWidthHigh ( const uint8_t value ) noexcept	{	pw = ( value << 8 & 0xF00 ) | ( pw & 0xFF );	}

	void writeControl ( const uint8_t control ) noexcept
	{
		catchUp ();

		const auto	oldWaveform = waveform;
		const auto	oldTest = test;

		waveform = control >> 4;
		test = ( control & 0x08 ) != 0;
		sync = ( control & 0x02 ) != 0;

		// The sawtooth blocks ring modulation
		ringMsbMask = ( ( ~control >> 5 ) & ( control >> 2 ) & 0x1 ) << 23;

		if ( waveform != oldWaveform ) [[ unlikely ]]
		{
			selectTables ();
			updateMsbPulldown ();

			noNoise = ( waveform & 0x8 ) != 0 ? 0x000 : 0xFFF;
			setNoNoiseOrNoiseOutput ();
			noPulse = ( waveform & 0x4 ) != 0 ? 0x000 : 0xFFF;

			if ( waveform == 0 )
				floatingOutputTtl = is6581 ? dacHold : dacHold8580;
		}

		if ( test != oldTest ) [[ unlikely ]]
		{
			if ( test ) [[ unlikely ]]
			{
				accumulator = 0;

				shiftPipeline = 0;
				shiftLatch = shiftRegister;
				shiftRegisterReset = is6581 ? noiseHold : noiseHold8580;
			}
			else
			{
				shiftPhase2 ( oldWaveform, waveform );
			}
		}
	}

	/**
	* Clocks several cycles, few enough for the noise to be clocked once at most
	*
	* @param cycles up to 8
	* @param ring the oscillator that ring modulates this one, as it was before these cycles
	* @param isAudible false = nobody needs the output, only the state it leaves behind
	* @param play gets every output level and the number of cycles it lasts
	*/
	template <typename Fn>
	sidinline void clock ( const unsigned cycles, Phase ring, const bool isAudible, Fn&& play ) noexcept
	{
		const auto	isFading = ! waveform && floatingOutputTtl && floatingOutputTtl <= cycles;

		// Only after a sync in the very cycle of the last trigger
		const auto	isTriggeredTwice = shiftPipeline && isNoiseTriggered ( cycles );

		// With the top bit low all the way there's nothing to pull down
		const auto	isPulled = isPullingDown () && ( ( accumulator | ( accumulator + freq * cycles ) ) & 0x800000 );

		const auto	dac = tables->oscDac.data ();

		if ( test || waveform > 8 || isPulled || isFading || isTriggeredTwice ) [[ unlikely ]]
		{
			unsigned	levels[ 8 ];
			clockSingly ( cycles, ring, levels );

			for ( auto i = 0u; i < cycles; ++i )
				play ( dac[ levels[ i ] ], 1u );
			return;
		}

		const auto	oldNoise = noiseOutput;
		const auto	noiseCycles = clockShiftRegister ( cycles );

		// The first cycle takes what the pipelines hold, the second to last one fills them for the last
		const auto	start = accumulator;
		const auto	previous = ( start + freq * ( cycles - 1 ) ) & 0xFFFFFF;
		const auto	firstPulse = noPulse | pulseOutput;

		accumulator = ( previous + freq ) & 0xFFFFFF;
		isMsbRising = ~previous & accumulator & 0x800000;
		pulseOutput = pulseAt ( accumulator );

		switch ( waveform )
		{
			case 0:
				play ( dac[ waveformOutput ], cycles );

				if ( floatingOutputTtl )
					floatingOutputTtl -= cycles;
				return;

			case 4:
			{
				const auto	second = ( start + freq ) & 0xFFFFFF;
				const auto	lastPulse = cycles > 1 ? pulseAt ( previous ) : firstPulse;

				if ( firstPulse == lastPulse && pulseAt ( second ) == lastPulse && second <= previous ) [[ likely ]]
				{
					// No edge in between, or a lone cycle
					play ( dac[ lastPulse ], cycles );
				}
				else
				{
					play ( dac[ firstPulse ], 1u );

					auto	acc = start;
					for ( auto i = 1u; i < cycles; ++i )
					{
						acc = ( acc + freq ) & 0xFFFFFF;
						play ( dac[ pulseAt ( acc ) ], 1u );
					}
				}

				waveformOutput = osc3 = lastPulse;
				return;
			}

			case 8:
				play ( dac[ oldNoise ], noiseCycles );

				if ( noiseCycles < cycles )
					play ( dac[ noiseOutput ], cycles - noiseCycles );

				waveformOutput = osc3 = noiseOutput;
				return;

			default:
				break;
		}

		// Triangle and sawtooth, alone or combined with a pulse
		const auto	table = wave;
		const auto	pull = pulldown;
		const auto	step = freq;
		const auto	ringMask = ringMsbMask;

		auto waveAt = [ table, ringMask ] ( const unsigned acc, const unsigned ringAcc ) sidinline_lambda
		{
			return unsigned ( table[ ( acc ^ ( ~ringAcc & ringMask ) ) >> 12 ] );
		};

		auto pulled = [ pull ] ( const unsigned value ) sidinline_lambda	{	return pull ? unsigned ( pull[ value ] ) : value;	};

		if ( isAudible ) [[ likely ]]
		{
			const auto	levels = waveLevels;

			auto	acc = start;
			auto	modulator = ring;
			auto	pulse = firstPulse;

			for ( auto i = 0u; i < cycles; ++i )
			{
				acc = ( acc + step ) & 0xFFFFFF;
				modulator.clock ( 1 );

				play ( pulse ? levels[ ( acc ^ ( ~modulator.accumulator & ringMask ) ) >> 12 ] : lowLevel, 1u );
				pulse = noPulse | pulseAt ( acc );
			}
		}

		// What the last cycle leaves behind
		auto	lastPulse = firstPulse;
		auto	lastTriSaw = triSawPipeline;

		if ( cycles > 1 )
		{
			ring.clock ( cycles - 1 );

			lastPulse = noPulse | pulseAt ( previous );
			lastTriSaw = waveAt ( previous, ring.accumulator );
		}
		ring.clock ( 1 );

		const auto	triSaw = waveAt ( accumulator, ring.accumulator );
		waveformOutput = pulled ( triSaw & lastPulse );

		if constexpr ( is6581 )
		{
			osc3 = waveformOutput;
		}
		else
		{
			osc3 = pulled ( lastTriSaw & lastPulse );
			triSawPipeline = triSaw;
		}
	}

	// For how many cycles does the output have no effect on what comes next? 0 = clock () has to deal with it
	[[ nodiscard ]] sidinline unsigned regularCycles () const noexcept
	{
		// The cycle in which something fades doesn't count
		auto	cycles = waveform || ! floatingOutputTtl ? ~0u : floatingOutputTtl - 1;

		if ( isStopped () ) [[ unlikely ]]
		{
			if ( ! isHeld () )
				return 0;

			if ( test && shiftRegisterReset )
				cycles = std::min ( cycles, shiftRegisterReset - 1 );
		}
		else if ( waveform > 8 && ! isNoiseDead () ) [[ unlikely ]]
		{
			return 0;
		}

		return cycles;
	}

	/**
	* Clocks a block of regular cycles
	*
	* @param steps how many times stepCycles, at least one
	* @param ring the oscillator that ring modulates this one, as it was before
	* @param isAudible false = nobody needs the levels, only the state
	* @param sums gets the sum of the levels in each step
	*/
	void clockSteps ( const unsigned steps, const Phase ring, const bool isAudible, int* const sums ) noexcept
	{
		const auto	cycles = steps * stepCycles;

		if ( isStopped () ) [[ unlikely ]]
		{
			std::fill_n ( sums, steps, tables->oscDac[ waveformOutput ] * int ( stepCycles ) );

			if ( ! waveform && floatingOutputTtl )
				floatingOutputTtl -= cycles;

			if ( test && shiftRegisterReset )
				shiftRegisterReset -= cycles;
			return;
		}

		const auto	start = accumulator;
		const auto	previous = ( start + freq * ( cycles - 1 ) ) & 0xFFFFFF;

		if ( waveform < 8 ) [[ likely ]]
			countShifts ( cycles );
		else if ( waveform == 8 )
			playNoise ( cycles, sums );
		else
			clockNoise ( cycles, [] ( unsigned ) {} );

		if ( waveform > 8 ) [[ unlikely ]]
		{
			skipDeadNoise ( cycles );
			std::fill_n ( sums, steps, tables->oscDac[ 0 ] * int ( stepCycles ) );
			return;
		}

		if ( isPullingDown () )
		{
			playPullingDown ( steps, sums );
			return;
		}

		accumulator = ( previous + freq ) & 0xFFFFFF;
		isMsbRising = ~previous & accumulator & 0x800000;

		const auto	firstPulse = noPulse | pulseOutput;
		const auto	lastPulse = noPulse | pulseAt ( previous );
		pulseOutput = pulseAt ( accumulator );

		switch ( waveform )
		{
			case 0:
				std::fill_n ( sums, steps, tables->oscDac[ waveformOutput ] * int ( stepCycles ) );

				if ( floatingOutputTtl )
					floatingOutputTtl -= cycles;
				return;

			case 4:
				if ( isAudible )
					playPulse ( start, firstPulse, steps, sums );

				waveformOutput = osc3 = lastPulse;
				return;

			case 8:
				waveformOutput = osc3 = noiseOutput;
				return;

			default:
				break;
		}

		if ( isAudible )
		{
			if ( ringMsbMask )
				playRingModulated ( start, ring, firstPulse, steps, sums );
			else if ( noPulse )
				playWave ( start, steps, sums );
			else
				playWaveAndPulse ( start, firstPulse, steps, sums );
		}

		// What the last cycle leaves behind
		auto waveAt = [ this, &ring ] ( const unsigned acc, const unsigned cycle )
		{
			return unsigned ( wave[ ( acc ^ ( ~( ring.accumulator + ring.step * cycle ) & ringMsbMask ) ) >> 12 ] );
		};

		auto pulled = [ this ] ( const unsigned value )	{	return pulldown ? unsigned ( pulldown[ value ] ) : value;	};

		const auto	triSaw = waveAt ( accumulator, cycles );
		waveformOutput = pulled ( triSaw & lastPulse );

		if constexpr ( is6581 )
		{
			osc3 = waveformOutput;
		}
		else
		{
			osc3 = pulled ( waveAt ( previous, cycles - 1 ) & lastPulse );
			triSawPipeline = triSaw;
		}
	}

	/**
	* Restarts syncDest when this oscillator's top bit has gone high. All three have to be clocked before.
	* If syncSource restarts this one in the same cycle, nothing happens to syncDest, that's verified by
	* sampling OSC3
	*/
	sidinline void synchronize ( WaveformGenerator& syncDest, const WaveformGenerator& syncSource ) const noexcept
	{
		if ( isMsbRising && syncDest.sync && ! ( sync && syncSource.isMsbRising ) ) [[ unlikely ]]
			syncDest.accumulator = 0;
	}

	[[ nodiscard ]] sidinline Phase getPhase () const noexcept	{	return { accumulator, test ? 0 : freq };	}

	// Does the output depend on another oscillator? Only the triangle does
	[[ nodiscard ]] sidinline bool isRingModulated () const noexcept	{	return ringMsbMask && ( waveform & 1 );	}

	// Can the output change the accumulator? Then it doesn't move by the same step anymore
	[[ nodiscard ]] sidinline bool isPullingDown () const noexcept
	{
		// A plain sawtooth can't pull a top bit down that isn't low already
		return is6581 && pullsMsbDown && ( pulldown || waveform > 8 );
	}

	// No waveform, no fading, and the oscillator stands still
	[[ nodiscard ]] bool isResting () const noexcept	{	return ! waveform && ! waveformOutput && ! floatingOutputTtl && ! freq && ! test && ! shiftPipeline;	}

	[[ nodiscard ]] sidinline uint8_t readOsc3 () const noexcept				{	return uint8_t ( osc3 >> 4 );	}
	[[ nodiscard ]] sidinline unsigned getAccumulator () const noexcept	{	return accumulator;	}
	[[ nodiscard ]] sidinline unsigned getFrequency () const noexcept			{	return freq;	}
	[[ nodiscard ]] sidinline bool hasTestBit () const noexcept				{	return test;	}
	[[ nodiscard ]] sidinline bool hasSyncBit () const noexcept				{	return sync;	}

private:
	// The noise is triggered every time bit 19 of the accumulator goes high, the register shifts two cycles later
	static constexpr auto	noisePeriod = 1u << 20;
	static constexpr auto	noiseDelay = 2u;

	// The register is mirrored in here: the chip's bit 0 is bit 22, and it shifts to the right
	static constexpr auto	registerBits = 23;
	static constexpr auto	allOnes = ( 1u << registerBits ) - 1;

	// All bits without a connection to the output
	static constexpr auto	shiftMask = ~(
			( 1u << 2 )			// the chip's bit 20
		|	( 1u << 4 )			// 18
		|	( 1u << 8 )			// 14
		|	( 1u << 11 )		// 11
		|	( 1u << 13 )		// 9
		|	( 1u << 17 )		// 5
		|	( 1u << 20 )		// 2
		|	( 1u << 22 ) );		// 0

	/**
	* How long charges last, in cycles. A floating DAC input holds its value for a while and then fades
	* away. With the test bit set the noise register does the same, but goes high. Measured on warm chips
	* by reading OSC3. It varies wildly with the temperature and from chip to chip, an R3 leaks about 10
	* times as fast as this R4. See the VICE bugs #290 and #1128
	*/
	static constexpr auto	dacHold6581 = 1'000'000.0;
	static constexpr auto	dacFade6581 = 38'000.0;			// between two steps
	static constexpr auto	noiseHold6581 = 2'150'000.0;
	static constexpr auto	noiseFade6581 = 241'000.0;		// estimated from the 8580's, by the ratio 2.15 / 2.8

	static constexpr auto	dacHold8580 = 800'000u;
	static constexpr auto	dacFade8580 = 50'000u;
	static constexpr auto	noiseHold8580 = 986'000u;
	static constexpr auto	noiseFade8580 = 314'300u;

	// The play functions keep the 24 bits of an oscillator at the top of 32, so it wraps by itself
	static constexpr auto	wrapShift = 8;
	static constexpr auto	indexShift = 12 + wrapShift;

	const VoiceTables*	tables = nullptr;

	// What the current waveform needs of them
	const int16_t*	wave = nullptr;
	const int16_t*	pulldown = nullptr;
	const int*		waveLevels = nullptr;
	int				lowLevel = 0;

	unsigned	pw = 0;

	unsigned	shiftRegister = 0;
	unsigned	shiftLatch;		// taken in the first phase of a shift

	// Shifts the register still has to do. Only the noise needs it up to date, so it's never
	// behind with that waveform or with the test bit
	unsigned	pendingShifts = 0;

	// Cycles until the register shifts, 0 = nothing on its way
	int			shiftPipeline = 0;

	// The masks keep noise and pulse out of the output while they aren't selected, without a branch
	unsigned	ringMsbMask = 0;
	unsigned	noNoise = 0;
	unsigned	noiseOutput = 0;
	unsigned	noNoiseOrNoiseOutput = 0;
	unsigned	noPulse = 0;
	unsigned	pulseOutput = 0;

	// The upper 4 bits of the control register: 1 = triangle, 2 = sawtooth, 4 = pulse, 8 = noise
	unsigned	waveform = 0;
	unsigned	waveformOutput = 0;

	// Every other bit is high after power-on
	unsigned	accumulator = 0x555555;

	bool		hasUltraSawPulse = false;
	bool		pullsMsbDown = false;

	unsigned	freq = 0;

	// 8580 only: triangle and sawtooth arrive half a cycle late
	unsigned	triSawPipeline = 0x555;

	unsigned	osc3 = 0;

	// Cycles until the next step, 0 = none
	unsigned	shiftRegisterReset = 0;
	unsigned	floatingOutputTtl = 0;

	// This 6581's
	unsigned	dacHold = unsigned ( dacHold6581 );
	unsigned	noiseHold = unsigned ( noiseHold6581 );
	unsigned	dacFade = unsigned ( dacFade6581 );
	unsigned	noiseFade = unsigned ( noiseFade6581 );

	bool		test = false;
	bool		sync = false;

	// Latched at phi2, for bit 0 of the noise register
	bool		testOrReset;

	// Has the accumulator's top bit gone high in this cycle?
	bool		isMsbRising = false;

	void selectTables () noexcept
	{
		const auto	pulldownIndex = WaveformCalculator::getPulldownIndex ( waveform );

		wave = WaveformCalculator::getWaveTable ().data () + ( ( waveform & 3 ) << 12 );
		pulldown = pulldownIndex < 0 ? nullptr : tables->pulldown->data () + ( pulldownIndex << 12 );
		waveLevels = tables->waveLevels[ waveform & 7 ].data ();
		lowLevel = tables->lowLevels[ waveform & 7 ];
	}

	void updateMsbPulldown () noexcept
	{
		pullsMsbDown = ( waveform & 0x2 ) && ! ( hasUltraSawPulse && waveform == 0x6 );
	}

	[[ nodiscard ]] sidinline unsigned pulseAt ( const unsigned acc ) const noexcept	{	return -( ( acc >> 12 ) >= pw ) & 0xFFF;	}

	//
	// One cycle after the other
	//
	sidinline void clock () noexcept
	{
		if ( test ) [[ unlikely ]]
		{
			if ( shiftRegisterReset && ( --shiftRegisterReset == 0 ) ) [[ unlikely ]]
			{
				shiftregBitfade ();
				shiftLatch = shiftRegister;

				setNoiseOutput ();
			}

			testOrReset = true;
			pulseOutput = 0xFFF;
		}
		else
		{
			const auto	oldAccumulator = accumulator;
			accumulator = ( accumulator + freq ) & 0xFFFFFF;

			const auto	risingBits = ~oldAccumulator & accumulator;

			isMsbRising = risingBits & 0x800000;

			if ( risingBits & 0x080000 ) [[ unlikely ]]
			{
				shiftPipeline = noiseDelay;
			}
			else if ( shiftPipeline != 0 )
			{
				switch ( --shiftPipeline )
				{
					case 0:
						shiftPhase2 ( waveform, waveform );
						break;

					case 1:
						// First phase
						testOrReset = false;
						shiftLatch = shiftRegister;
						break;
				}
			}
		}
	}

	[[ nodiscard ]] sidinline unsigned output ( const unsigned ringAccumulator ) noexcept
	{
		if ( waveform ) [[ likely ]]
		{
			const auto	ix = ( accumulator ^ ( ~ringAccumulator & ringMsbMask ) ) >> 12;

			waveformOutput = wave[ ix ] & ( noPulse | pulseOutput ) & noNoiseOrNoiseOutput;
			if ( pulldown )
				waveformOutput = pulldown[ waveformOutput ];

			if constexpr ( is6581 )
			{
				osc3 = waveformOutput;

				// A combined waveform with a sawtooth can drive the top bit of the accumulator low
				if ( pullsMsbDown && ( ( waveformOutput & 0x800 ) == 0 ) )
				{
					isMsbRising = false;
					accumulator &= 0x7FFFFF;
				}
			}
			else
			{
				// OSC3 is latched in the first half of the cycle, so half a cycle late means a whole one there
				if ( waveform & 3 )
				{
					osc3 = triSawPipeline & ( noPulse | pulseOutput ) & noNoiseOrNoiseOutput;
					if ( pulldown )
						osc3 = pulldown[ osc3 ];

					triSawPipeline = wave[ ix ];
				}
				else
				{
					osc3 = waveformOutput;
				}
			}

			writeShiftRegister ();
		}
		else
		{
			if ( floatingOutputTtl && ( --floatingOutputTtl == 0 ) ) [[ unlikely ]]
			{
				waveformOutput &= waveformOutput >> 1;
				osc3 = waveformOutput;
				if ( waveformOutput )
					floatingOutputTtl = is6581 ? dacFade : dacFade8580;
			}
		}

		// For the next cycle
		pulseOutput = pulseAt ( accumulator );

		return waveformOutput;
	}

	// Whatever happens in them
	sidnoinline void clockSingly ( const unsigned cycles, Phase ring, unsigned* const levels ) noexcept
	{
		catchUp ();

		for ( auto i = 0u; i < cycles; ++i )
		{
			clock ();
			ring.clock ( 1 );
			levels[ i ] = output ( ring.accumulator );
		}
	}

	//
	// The noise register
	//
	[[ nodiscard ]] static sidinline unsigned getNoiseWriteback ( const unsigned output ) noexcept
	{
		// The same bits as in shiftMask, from the top bit of the output down
		return	( ( output & ( 1u << 11 ) ) >> 9 )
			|	( ( output & ( 1u << 10 ) ) >> 6 )
			|	( ( output & ( 1u << 9 ) ) >> 1 )
			|	( ( output & ( 1u << 8 ) ) << 3 )
			|	( ( output & ( 1u << 7 ) ) << 6 )
			|	( ( output & ( 1u << 6 ) ) << 11 )
			|	( ( output & ( 1u << 5 ) ) << 15 )
			|	( ( output & ( 1u << 4 ) ) << 18 );
	}

	sidinline void setNoiseOutput () noexcept
	{
		noiseOutput =	( ( shiftRegister & ( 1u << 2 ) ) << 9 )
					|	( ( shiftRegister & ( 1u << 4 ) ) << 6 )
					|	( ( shiftRegister & ( 1u << 8 ) ) << 1 )
					|	( ( shiftRegister & ( 1u << 11 ) ) >> 3 )
					|	( ( shiftRegister & ( 1u << 13 ) ) >> 6 )
					|	( ( shiftRegister & ( 1u << 17 ) ) >> 11 )
					|	( ( shiftRegister & ( 1u << 20 ) ) >> 15 )
					|	( ( shiftRegister & ( 1u << 22 ) ) >> 18 );

		setNoNoiseOrNoiseOutput ();
	}

	sidinline void setNoNoiseOrNoiseOutput () noexcept	{	noNoiseOrNoiseOutput = noNoise | noiseOutput;	}

	// The latched bits move on. The waveforms differ when the test bit is released together with a new one
	sidinline void shiftPhase2 ( const unsigned oldWaveform, const unsigned newWaveform ) noexcept
	{
		// Does the output of combined waveforms drive the bits? The rules come from VICE's noise_writeback tests on
		// old and new chips, why some of the changes don't do it isn't known
		auto isWritingBack = [ = ] () -> bool
		{
			if ( oldWaveform <= 8 || newWaveform < 8 )
				return false;

			// noise_writeback_check_F_to_8_old says the same for 0xF, but other tests need it to write back
			if ( newWaveform == 8 && oldWaveform != 0xF )
				return false;

			if constexpr ( is6581 )
			{
				// From triangle to sawtooth or the other way around
				if (	( ( oldWaveform & 3 ) == 1 && ( newWaveform & 3 ) == 2 )
					||	( ( oldWaveform & 3 ) == 2 && ( newWaveform & 3 ) == 1 ) )
					return false;
			}

			if ( oldWaveform == 0xC )
				return ! is6581 && ( newWaveform == 0x9 || newWaveform == 0xE );

			return newWaveform != 0xC;
		};

		if ( isWritingBack () )
			shiftLatch = ( shiftRegister & shiftMask ) | getNoiseWriteback ( waveformOutput );

		// The chip's bit 0 = ( bit 22 | test | reset ) ^ bit 17
		const auto	bit22 = ( ( testOrReset ? 1 : 0 ) | shiftLatch ) << 22;
		const auto	bit0 = ( bit22 ^ ( shiftLatch << 17 ) ) & ( 1 << 22 );

		shiftRegister = ( shiftLatch >> 1 ) | bit0;
		setNoiseOutput ();
	}

	sidinline void writeShiftRegister () noexcept
	{
		if ( waveform > 8 ) [[ unlikely ]]
		{
			if ( shiftPipeline != 1 && ! test ) [[ likely ]]
			{
				// The output pulls the bits down
				shiftRegister = shiftRegister & ( shiftMask | getNoiseWriteback ( waveformOutput ) );
				noiseOutput &= waveformOutput;
			}
			else
			{
				// In the first phase of a shift it drives them
				noiseOutput = waveformOutput;
			}

			setNoNoiseOrNoiseOutput ();
		}
	}

	// The test bit is set for so long that the bits go high, each one takes its neighbor along
	sidinline void shiftregBitfade () noexcept
	{
		shiftRegister |= shiftRegister >> 1;
		shiftRegister |= 0x400000;

		if ( shiftRegister != allOnes )
			shiftRegisterReset = is6581 ? noiseFade : noiseFade8580;
	}

	[[ nodiscard ]] sidinline bool isNoiseTriggered ( const unsigned cycles ) const noexcept
	{
		const auto	position = accumulator + noisePeriod / 2;

		return position / noisePeriod != ( position + freq * cycles ) / noisePeriod;
	}

	/**
	* Clocks the noise for several cycles, few enough for it to happen once at most. Not for the test bit,
	* and not for noise that writes back into the register
	*
	* @return for how many of the cycles the output from before still lasts
	*/
	sidinline unsigned clockShiftRegister ( const unsigned cycles ) noexcept
	{
		auto	shiftCycle = unsigned ( shiftPipeline );

		if ( ! shiftCycle ) [[ likely ]]
		{
			if ( ! isNoiseTriggered ( cycles ) ) [[ likely ]]
				return cycles;

			const auto	missing = noisePeriod - ( accumulator + noisePeriod / 2 ) % noisePeriod;
			shiftCycle = ( missing + freq - 1 ) / freq + noiseDelay;
		}

		const auto	cyclesLeft = int ( shiftCycle ) - int ( cycles );

		if ( cyclesLeft < 2 && shiftPipeline != 1 )
		{
			// First phase
			testOrReset = false;
			shiftLatch = shiftRegister;		// catchUp () does it again if there's more to come
		}

		shiftPipeline = std::max ( cyclesLeft, 0 );
		if ( shiftPipeline )
			return cycles;

		if ( waveform < 8 )
			++pendingShifts;
		else
			shiftPhase2 ( waveform, waveform );

		return shiftCycle - 1;
	}

	// The same for a block of regular cycles without noise in the output: only count what happens
	sidinline void countShifts ( const unsigned cycles ) noexcept
	{
		if ( shiftPipeline )
		{
			++pendingShifts;
			shiftPipeline = 0;
			testOrReset = false;
		}

		const auto	start = accumulator + noisePeriod / 2;

		auto triggersUpTo = [ this, start ] ( const unsigned cycle ) sidinline_lambda	{	return ( start + freq * cycle ) / noisePeriod - start / noisePeriod;	};

		const auto	triggers = triggersUpTo ( cycles );

		if ( ! triggers )
			return;

		const auto	shifts = triggersUpTo ( cycles - noiseDelay );

		testOrReset = false;
		pendingShifts += shifts;

		// They are too far apart for a second one
		if ( shifts != triggers )
		{
			shiftPipeline = triggersUpTo ( cycles - 1 ) != shifts ? 1 : 2;

			if ( shiftPipeline == 1 )
				shiftLatch = shiftRegister;		// catchUp () does it again if there's more to come
		}
	}

	sidinline void catchUp () noexcept
	{
		if ( pendingShifts )
			doPendingShifts ();
	}

	[[ nodiscard ]] static constexpr unsigned shifted ( const unsigned value ) noexcept	{	return ( value >> 1 ) | ( ( ( value << 22 ) ^ ( value << 17 ) ) & ( 1u << 22 ) );	}

	sidnoinline void doPendingShifts () noexcept
	{
		// What 1, 2, 4, 8... shifts make out of each single bit. All bits together are those XORed
		using Jump = std::array<uint32_t, registerBits>;

		static constexpr auto	jumps = []
		{
			std::array<Jump, 32>	result {};

			for ( auto bit = 0; bit < registerBits; ++bit )
				result[ 0 ][ bit ] = shifted ( 1u << bit );

			for ( auto i = 1u; i < result.size (); ++i )
				for ( auto bit = 0; bit < registerBits; ++bit )
					for ( auto b = 0; b < registerBits; ++b )
						if ( result[ i - 1 ][ bit ] >> b & 1 )
							result[ i ][ bit ] ^= result[ i - 1 ][ b ];

			return result;
		} ();

		for ( ; pendingShifts & 15; --pendingShifts )
			shiftRegister = shifted ( shiftRegister );

		for ( auto i = 4u; pendingShifts >> i; ++i )
		{
			if ( ! ( pendingShifts >> i & 1 ) )
				continue;

			auto	result = 0u;
			for ( auto bit = 0; bit < registerBits; ++bit )
				result ^= jumps[ i ][ bit ] & ( 0u - ( shiftRegister >> bit & 1 ) );

			shiftRegister = result;
		}

		pendingShifts = 0;

		if ( shiftPipeline == 1 )
			shiftLatch = shiftRegister;

		setNoiseOutput ();
	}

	/**
	* Clocks the noise for a block of regular cycles
	*
	* @param onShift gets the cycle after each shift, the first one is 1
	*/
	template <typename Fn>
	sidinline void clockNoise ( const unsigned cycles, Fn&& onShift ) noexcept
	{
		auto	hasShifted = false;

		auto shift = [ & ] ( const unsigned cycle ) sidinline_lambda
		{
			shiftRegister = shifted ( shiftLatch );
			hasShifted = true;
			onShift ( cycle );
		};

		if ( const auto pipeline = unsigned ( shiftPipeline ) )
		{
			if ( pipeline == noiseDelay )
				shiftLatch = shiftRegister;

			testOrReset = false;
			shiftPipeline = 0;
			shift ( pipeline );
		}

		if ( freq )
		{
			const auto	missing = noisePeriod - ( accumulator + noisePeriod / 2 ) % noisePeriod;

			// The first trigger, and how far the oscillator goes past it in that cycle
			auto	trigger = ( missing + freq - 1 ) / freq;

			if ( trigger <= cycles )
			{
				auto	excess = int ( trigger * freq - missing );

				const auto	periodCycles = noisePeriod / freq;
				const auto	periodRest = int ( noisePeriod % freq );

				testOrReset = false;

				while ( trigger + noiseDelay <= cycles )
				{
					shiftLatch = shiftRegister;
					shift ( trigger + noiseDelay );

					trigger += periodCycles;
					excess -= periodRest;
					if ( excess < 0 )
					{
						excess += int ( freq );
						++trigger;
					}
				}

				if ( trigger <= cycles )
				{
					shiftPipeline = int ( trigger + noiseDelay - cycles );

					if ( shiftPipeline == 1 )
						shiftLatch = shiftRegister;
				}
			}
		}

		if ( hasShifted )
			setNoiseOutput ();
	}

	/**
	* The other waveforms pull all bits out of the noise register sooner or later. The output is zero from
	* then on, and with it everything that goes back into the register
	*/
	[[ nodiscard ]] bool isNoiseDead () const noexcept
	{
		return	! isRingModulated () && ! shiftRegister && ! shiftLatch && ! noiseOutput && ! waveformOutput && ! osc3 && ! ( pulldown && pulldown[ 0 ] )
			&&	! ( is6581 && pullsMsbDown && ( accumulator & 0x800000 ) );
	}

	void skipDeadNoise ( const unsigned cycles ) noexcept
	{
		const auto	previous = accumulator + freq * ( cycles - 1 );

		// A zero pulls the top bit of the oscillator down in every cycle
		const auto	mask = is6581 && pullsMsbDown ? 0x7FFFFFu : 0xFFFFFFu;

		accumulator = ( previous + freq ) & mask;
		isMsbRising = ~previous & accumulator & 0x800000;
		pulseOutput = pulseAt ( accumulator );

		if constexpr ( ! is6581 )
			if ( waveform & 3 )
				triSawPipeline = wave[ accumulator >> 12 ];
	}

	//
	// A stopped oscillator
	//

	// The test bit does it, and so does a frequency of zero. That's a special case only for the noise
	// that writes back into its register
	[[ nodiscard ]] sidinline bool isStopped () const noexcept	{	return test || ( waveform > 8 && ! freq );	}

	// Would another cycle leave everything as it is? Takes a cycle or two after the oscillator stopped
	[[ nodiscard ]] bool isHeld () const noexcept
	{
		// What's still on its way, with the pulse being the one for the first cycle after the test bit
		if ( ( test ? ! testOrReset : shiftPipeline || isMsbRising ) || pulseOutput != pulseAt ( accumulator ) || isRingModulated () )
			return false;

		if ( ! waveform )
			return true;

		const auto	triSaw = unsigned ( wave[ accumulator >> 12 ] );
		const auto	digital = triSaw & ( test ? 0xFFF : noPulse | pulseOutput ) & noNoiseOrNoiseOutput;
		const auto	pulled = pulldown ? unsigned ( pulldown[ digital ] ) : digital;

		if ( waveformOutput != pulled || osc3 != pulled || ( ! is6581 && ( waveform & 3 ) && triSawPipeline != triSaw ) || ( pullsMsbDown && ( accumulator & 0x800000 ) ) )
			return false;

		// Nothing left for the output to pull out of the noise register
		return waveform <= 8 || ( test ? noiseOutput == pulled : ! ( noiseOutput & ~pulled ) && ! ( shiftRegister & ~( shiftMask | getNoiseWriteback ( pulled ) ) ) );
	}

	//
	// Blocks of whole steps, one function per kind of waveform
	//
	void playWave ( const unsigned start, const unsigned steps, int* const sums ) const noexcept
	{
		const auto	levels = waveLevels;
		const auto	step = uint32_t ( freq ) << wrapShift;

		auto	acc = uint32_t ( start ) << wrapShift;

		for ( auto s = 0u; s < steps; ++s )
		{
			// Independent of each other, so the CPU can do them side by side
			auto levelAfter = [ = ] ( const uint32_t cycles ) sidinline_lambda	{	return levels[ ( acc + step * cycles ) >> indexShift ];	};

			sums[ s ] = ( ( levelAfter ( 1 ) + levelAfter ( 2 ) ) + ( levelAfter ( 3 ) + levelAfter ( 4 ) ) )
					  + ( ( levelAfter ( 5 ) + levelAfter ( 6 ) ) + ( levelAfter ( 7 ) + levelAfter ( 8 ) ) );

			acc += step * stepCycles;
		}
	}

	// Adds up levels that last for a while
	class StepSums final
	{
	public:
		explicit StepSums ( int* const _sums ) noexcept : sums ( _sums )	{}

		sidinline void add ( const int level, unsigned cycles ) noexcept
		{
			if ( filled )
			{
				const auto	part = std::min ( cycles, stepCycles - filled );

				sum += level * int ( part );
				filled += part;
				cycles -= part;

				if ( filled < stepCycles )
					return;

				*sums++ = sum;
			}

			const auto	whole = cycles / stepCycles;
			sums = std::fill_n ( sums, whole, level * int ( stepCycles ) );

			filled = cycles % stepCycles;
			sum = level * int ( filled );
		}

	private:
		int*		sums;
		int			sum = 0;
		unsigned	filled = 0;		// cycles of the unfinished step
	};

	void playPulse ( const unsigned start, const unsigned firstPulse, const unsigned steps, int* const sums ) const noexcept
	{
		constexpr auto	wrap = 1u << 24;

		const int	levels[ 2 ] = { tables->oscDac[ 0 ], tables->oscDac[ 0xFFF ] };
		const auto	edge = pw << 12;

		StepSums	result ( sums );

		// The first level was decided by the cycle before, maybe with a different pulse width
		result.add ( levels[ firstPulse != 0 ], 1 );

		auto	left = steps * stepCycles - 1;
		auto	acc = ( start + freq ) & ( wrap - 1 );

		while ( left )
		{
			const auto	isHigh = acc >= edge;
			const auto	missing = ( isHigh ? wrap : edge ) - acc;

			// Up to the next edge
			const auto	run = freq * left <= missing ? left : ( missing + freq - 1 ) / freq;

			result.add ( levels[ isHigh ], run );

			acc = ( acc + freq * run ) & ( wrap - 1 );
			left -= run;
		}
	}

	void playWaveAndPulse ( const unsigned start, const unsigned firstPulse, const unsigned steps, int* const sums ) const noexcept
	{
		const auto	levels = waveLevels;
		const auto	low = lowLevel;

		const auto	step = uint32_t ( freq ) << wrapShift;
		const auto	edge = uint32_t ( pw ) << indexShift;

		auto	acc = uint32_t ( start ) << wrapShift;
		auto	isHigh = firstPulse != 0;

		for ( auto s = 0u; s < steps; ++s )
		{
			const auto	last = acc + step * ( stepCycles - 1 );
			const auto	hasEdge = last < acc || ( last >= edge ) != isHigh || ( acc >= edge ) != isHigh;

			auto	sum = 0;

			if ( hasEdge ) [[ unlikely ]]
			{
				for ( auto i = 0u; i < stepCycles; ++i )
				{
					acc += step;
					sum += isHigh ? levels[ acc >> indexShift ] : low;
					isHigh = acc >= edge;
				}
			}
			else
			{
				if ( isHigh )
				{
					for ( auto i = 0u; i < stepCycles; ++i )
						sum += levels[ ( acc += step ) >> indexShift ];
				}
				else
				{
					sum = low * int ( stepCycles );
					acc += step * stepCycles;
				}

				isHigh = acc >= edge;
			}

			sums[ s ] = sum;
		}
	}

	// The combined waveforms with a sawtooth on the 6581. A low top bit in the output clears the one of the
	// oscillator, too
	void playPullingDown ( const unsigned steps, int* const sums ) noexcept
	{
		constexpr auto	topBit = 0x80000000u;

		const auto	levels = waveLevels;
		const auto	low = lowLevel;

		const auto	step = uint32_t ( freq ) << wrapShift;
		const auto	edge = noPulse ? 0u : uint32_t ( pw ) << indexShift;

		auto outputAt = [ this ] ( const bool isHigh, const uint32_t acc ) sidinline_lambda	{	return unsigned ( pulldown[ isHigh ? wave[ acc >> indexShift ] : 0 ] );	};

		auto	acc = uint32_t ( accumulator ) << wrapShift;
		auto	isHigh = ( noPulse | pulseOutput ) != 0;

		// The last cycle: the oscillator before it, and before the output changes it
		auto	previous = acc;
		auto	unpulled = acc;

		for ( auto s = 0u; s < steps; ++s )
		{
			const auto	last = acc + step * ( stepCycles - 1 );
			auto		sum = 0;

			if ( last + step < topBit && acc < topBit && ( last >= edge ) == isHigh && ( acc >= edge ) == isHigh ) [[ likely ]]
			{
				// No top bit and no pulse edge
				if ( isHigh )
				{
					for ( auto i = 0u; i < stepCycles; ++i )
						sum += levels[ ( acc += step ) >> indexShift ];
				}
				else
				{
					sum = low * int ( stepCycles );
					acc += step * stepCycles;
				}

				previous = last;
				unpulled = acc;
				isHigh = acc >= edge;
			}
			else
			{
				for ( auto i = 0u; i < stepCycles; ++i )
				{
					previous = acc;
					unpulled = acc += step;

					sum += isHigh ? levels[ acc >> indexShift ] : low;

					if ( ! ( outputAt ( isHigh, acc ) & 0x800 ) )
						acc &= ~topBit;

					isHigh = acc >= edge;
				}
			}

			sums[ s ] = sum;
		}

		waveformOutput = osc3 = outputAt ( previous >= edge, unpulled );
		isMsbRising = acc & ~previous & topBit;
		accumulator = acc >> wrapShift;
		pulseOutput = pulseAt ( accumulator );
	}

	void playRingModulated ( const unsigned start, const Phase& ring, const unsigned firstPulse, const unsigned steps, int* const sums ) const noexcept
	{
		const auto	levels = waveLevels;
		const auto	low = lowLevel;

		const auto	step = uint32_t ( freq ) << wrapShift;
		const auto	ringStep = uint32_t ( ring.step ) << wrapShift;
		const auto	edge = noPulse ? 0u : uint32_t ( pw ) << indexShift;

		auto	acc = uint32_t ( start ) << wrapShift;
		auto	ringAcc = uint32_t ( ring.accumulator ) << wrapShift;
		auto	isHigh = firstPulse != 0;

		for ( auto s = 0u; s < steps; ++s )
		{
			auto	sum = 0;

			for ( auto i = 0u; i < stepCycles; ++i )
			{
				acc += step;
				ringAcc += ringStep;

				sum += isHigh ? levels[ ( acc ^ ( ~ringAcc & 0x80000000u ) ) >> indexShift ] : low;
				isHigh = acc >= edge;
			}

			sums[ s ] = sum;
		}
	}

	void playNoise ( const unsigned cycles, int* const sums ) noexcept
	{
		StepSums	result ( sums );

		auto	position = 0u;
		auto	level = tables->oscDac[ noiseOutput ];

		clockNoise ( cycles, [ & ] ( const unsigned cycle )
		{
			result.add ( level, cycle - 1 - position );
			position = cycle - 1;

			setNoiseOutput ();
			level = tables->oscDac[ noiseOutput ];
		} );

		result.add ( level, cycles - position );
	}
};
//-----------------------------------------------------------------------------

}
