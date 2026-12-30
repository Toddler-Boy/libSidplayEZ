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

#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>

#include "../config.h"
#include "../dsp/Resamplers.h"
#include "Chip.h"
#include "ExternalFilter.h"
#include "Filter6581.h"
#include "Filter8580.h"
#include "StartupDeclick.h"
#include "Voice.h"
#include "VoiceTables.h"

namespace libUltraSID::sid
{

// The voices run every cycle, the filter and all that comes after it once per 8 cycles, on their average
template <typename FilterType>
class ChipEmulation final : public Chip
{
public:
	explicit ChipEmulation ( EventScheduler& scheduler ) noexcept
		: Chip ( scheduler )
	{
		reset ();
		updateVoiceTables ();
	}

	void setRates ( const double clockFrequency, const double sampleRate ) override
	{
		externalFilter.setClockFrequency ( clockFrequency );
		resampler.setup ( clockFrequency, sampleRate );
		digi.setSampleRate ( sampleRate );
	}

	void setSettings ( [[ maybe_unused ]] const Settings& settings ) override
	{
		if constexpr ( is6581 )
		{
			const auto	last = std::exchange ( current, settings );

			auto hasNew = [ & ] ( const auto member )	{	return ! last || ( *last ).*member != settings.*member;	};

			filter.setSettings ( settings, last );

			if ( hasNew ( &Settings::leakageRate ) )
				for ( auto& voice : voices )
					voice.waveformGenerator.setLeakageRate ( settings.leakageRate );

			if ( hasNew ( &Settings::combinedWaveforms ) )
				updateVoiceTables ();

			if ( hasNew ( &Settings::hasUltraSawPulse ) )
				for ( auto& voice : voices )
					voice.waveformGenerator.setUltraSawPulse ( settings.hasUltraSawPulse );
		}
	}

	void setDacLeakage ( const double amount ) override
	{
		dacLeakage = amount;
		updateVoiceTables ();
	}

	void reset () noexcept override
	{
		registers.fill ( 0 );

		for ( auto& voice : voices )
			voice.reset ();

		filter.reset ();
		externalFilter.reset ();
		resampler.reset ();
		declick.reset ();

		stepCycles = 0;
		std::ranges::fill ( stepLevels, 0.0f );

		voiceSync ( false );

		clockedUntil = 0;
		busValue = 0;
		busValueEnd = 0;

		write ( 0x18, 0x0F );
	}

	void startDeclick () noexcept override	{	declick.arm ();	}

	[[ nodiscard ]] float getEnvelope ( const int voiceNo ) const noexcept override	{	return voices[ voiceNo ].getEnvelopeLevel ();	}

	sidinline void clock () noexcept override	{	clockBy ( wholeSteps ( passedCycles () ) );	}

	sidinline void poke ( const uint16_t address, const uint8_t value ) noexcept override
	{
		setBusValue ( value );

		clockBy ( passedCycles () );
		write ( address & 0x1F, value );
	}

	// Only four registers can be read. All others return the last value on the bus, which fades away
	// after a while. Bit by bit on a real chip, here all at once
	[[ nodiscard ]] sidinline uint8_t peek ( const uint16_t address ) noexcept override
	{
		switch ( address & 0x1F )
		{
			case 0x19:	// paddles
			case 0x1A:
				setBusValue ( 0xFF );
				break;

			case 0x1B:
				clockBy ( passedCycles () );
				setBusValue ( voices[ 2 ].waveformGenerator.readOsc3 () );
				break;

			case 0x1C:
				clockBy ( passedCycles () );
				setBusValue ( voices[ 2 ].envelopeGenerator.readEnv3 () );
				break;

			default:
				// Reading discharges the bus faster, that halves the time it has left. No need for the chip
				// to catch up: every indexed store reads first
				if ( const auto left = busValueEnd - now (); left <= 0 )
					busValue = 0;
				else if ( busValueEnd != never )
					busValueEnd = left > 1 ? now () + left / 2 : never;		// Bluesbox keeps it alive like that
				break;
		}

		return busValue;
	}

private:
	static constexpr auto	is6581 = std::is_same_v<FilterType, Filter6581<true>> || std::is_same_v<FilterType, Filter6581<false>>;
	static constexpr auto	numVoices = 3;
	static constexpr auto	never = std::numeric_limits<event_clock_t>::max ();

	using Resampler = dsp::StepResampler<is6581 ? 3 : 5>;
	using Oscillator = Voice<is6581>::Oscillator;

	// One step of the filter
	static constexpr auto	filterCycles = Resampler::stepCycles;
	static_assert ( filterCycles == Oscillator::stepCycles );
	static_assert ( filterCycles <= ExternalFilter::maxCycles );

	// The input of the filter for a block of steps
	struct VoiceSteps final
	{
		static constexpr auto	maxSteps = Voice<is6581>::maxSteps;

		int		voltages[ numVoices ][ maxSteps ];
		uint8_t	envelopes[ numVoices ][ maxSteps ];
	};

	FilterType		filter;
	ExternalFilter	externalFilter;

	std::shared_ptr<const VoiceTables>	voiceTables;

	Resampler		resampler;

	Voice<is6581>	voices[ numVoices ];

	// An unfinished filter step: its cycles so far, and the voices added up over them
	unsigned		stepCycles = 0;
	float			stepLevels[ numVoices ] = {};

	StartupDeclick	declick;

	// Cycles until the next hard sync
	unsigned		nextVoiceSync = 0;

	double			dacLeakage = 0.01;

	// What setSettings () got last, nothing before the first time
	std::optional<Settings>	current;

	// The last value on the data bus, and when it's gone
	uint8_t			busValue = 0;
	event_clock_t	busValueEnd = 0;

	event_clock_t	clockedUntil = 0;

	[[ nodiscard ]] sidinline event_clock_t now () const noexcept		{	return eventScheduler.getTime ( EVENT_CLOCK_PHI1 );	}
	[[ nodiscard ]] sidinline unsigned passedCycles () const noexcept	{	return unsigned ( now () - clockedUntil );	}

	// Until the filter step is complete
	[[ nodiscard ]] sidinline unsigned missingCycles () const noexcept	{	return resampler.missingCycles () - stepCycles;	}

	// Without a register access in between, the filter takes whole steps only. Returns how many of the cycles
	// to clock now, the others have to wait for more
	[[ nodiscard ]] sidinline unsigned wholeSteps ( const unsigned cycles ) const noexcept
	{
		const auto	missing = missingCycles ();

		return cycles < missing ? 0 : cycles - ( cycles - missing ) % filterCycles;
	}

	// Does every cycle leave everything but the external filter as it is?
	[[ nodiscard ]] bool isResting () const noexcept
	{
		return filter.isResting () && std::ranges::all_of ( voices, [] ( const auto& voice ) { return voice.waveformGenerator.isResting () && voice.envelopeGenerator.isResting (); } );
	}

	void updateVoiceTables ()
	{
		// The voices still use the old ones until they get the new ones
		const auto	previous = std::exchange ( voiceTables, VoiceTables::get ( is6581, current ? current->combinedWaveforms : CombinedWaveforms::average, dacLeakage ) );

		for ( auto& voice : voices )
			voice.setTables ( *voiceTables );
	}

	sidinline void setBusValue ( const uint8_t value ) noexcept
	{
		constexpr auto	cyclesUntilGone = is6581 ? 0x1D00 : 0xA2000;

		busValue = value;
		busValueEnd = now () + cyclesUntilGone;
	}

	sidinline void write ( const int offset, const uint8_t value ) noexcept
	{
		registers[ size_t ( offset ) ] = value;
		digi.countWrite ( offset, value );

		// The filter has to be at the current cycle, for the voices their sums are enough
		if ( stepCycles && offset >= 0x15 ) [[ unlikely ]]
			(void)finishStep ();

		switch ( offset )
		{
			case 0x00:	voices[ 0 ].waveformGenerator.writeFrequencyLow ( value );		break;
			case 0x01:	voices[ 0 ].waveformGenerator.writeFrequencyHigh ( value );		break;
			case 0x02:	voices[ 0 ].waveformGenerator.writePulseWidthLow ( value );		break;
			case 0x03:	voices[ 0 ].waveformGenerator.writePulseWidthHigh ( value );	break;
			case 0x04:	writeVoiceControl ( 0, value );									break;
			case 0x05:	voices[ 0 ].envelopeGenerator.writeAttackDecay ( value );		break;
			case 0x06:	voices[ 0 ].envelopeGenerator.writeSustainRelease ( value );	break;

			case 0x07:	voices[ 1 ].waveformGenerator.writeFrequencyLow ( value );		break;
			case 0x08:	voices[ 1 ].waveformGenerator.writeFrequencyHigh ( value );		break;
			case 0x09:	voices[ 1 ].waveformGenerator.writePulseWidthLow ( value );		break;
			case 0x0A:	voices[ 1 ].waveformGenerator.writePulseWidthHigh ( value );	break;
			case 0x0B:	writeVoiceControl ( 1, value );									break;
			case 0x0C:	voices[ 1 ].envelopeGenerator.writeAttackDecay ( value );		break;
			case 0x0D:	voices[ 1 ].envelopeGenerator.writeSustainRelease ( value );	break;

			case 0x0E:	voices[ 2 ].waveformGenerator.writeFrequencyLow ( value );		break;
			case 0x0F:	voices[ 2 ].waveformGenerator.writeFrequencyHigh ( value );		break;
			case 0x10:	voices[ 2 ].waveformGenerator.writePulseWidthLow ( value );		break;
			case 0x11:	voices[ 2 ].waveformGenerator.writePulseWidthHigh ( value );	break;
			case 0x12:	writeVoiceControl ( 2, value );									break;
			case 0x13:	voices[ 2 ].envelopeGenerator.writeAttackDecay ( value );		break;
			case 0x14:	voices[ 2 ].envelopeGenerator.writeSustainRelease ( value );	break;

			case 0x15:	filter.writeCutoffLow ( value );								break;
			case 0x16:	filter.writeCutoffHigh ( value );								break;

			case 0x17:
				filter.writeResonanceRouting ( value );
				declick.write ();
				break;

			case 0x18:
				declick.write ();
				filter.writeModeVolume ( value );
				break;

			default:
				break;
		}

		// The frequency, test and sync bits change it
		voiceSync ( false );
	}

	sidinline void writeVoiceControl ( const int voiceNo, const uint8_t value ) noexcept
	{
		if ( value & 0x01 )
			declick.gateOn ();

		voices[ voiceNo ].writeControl ( value );
	}

	// Finds out when the next sync is. isDue = one happens right now
	sidinline void voiceSync ( const bool isDue ) noexcept
	{
		if ( isDue ) [[ unlikely ]]
		{
			voices[ 0 ].waveformGenerator.synchronize ( voices[ 1 ].waveformGenerator, voices[ 2 ].waveformGenerator );
			voices[ 1 ].waveformGenerator.synchronize ( voices[ 2 ].waveformGenerator, voices[ 0 ].waveformGenerator );
			voices[ 2 ].waveformGenerator.synchronize ( voices[ 0 ].waveformGenerator, voices[ 1 ].waveformGenerator );
		}

		nextVoiceSync = std::numeric_limits<int>::max ();

		auto updateSync = [ this ] ( const int from, const int to )
		{
			const auto&	wave = voices[ from ].waveformGenerator;
			const auto	freq = wave.getFrequency ();

			if ( wave.hasTestBit () || freq == 0 || ! voices[ to ].waveformGenerator.hasSyncBit () ) [[ likely ]]
				return;

			// Until the top bit of the accumulator goes from 0 to 1
			const auto	cycles = ( ( 0x7FFFFF - wave.getAccumulator () ) & 0xFFFFFF ) / freq + 1;

			if ( cycles < nextVoiceSync )
				nextVoiceSync = cycles;
		};

		updateSync ( 0, 1 );
		updateSync ( 1, 2 );
		updateSync ( 2, 0 );
	}

	sidinline void clockBy ( const unsigned cycles ) noexcept
	{
		// Playback never waits that long, only the start-up does and it has no use for the samples
		constexpr auto	maxPlayedCycles = 4000u;

		clockedUntil += cycles;

		if ( cycles > maxPlayedCycles ) [[ unlikely ]]
			clockUnheard ( cycles );
		else
			numSamples += clockInto ( samples.data () + numSamples, digiSamples.data () + numSamples, cycles );
	}

	// Returns the number of samples
	[[ nodiscard ]] sidinline int clockInto ( int16_t* const out, int8_t* const digiOut, unsigned cycles ) noexcept
	{
		declick.clock ( cycles );

		auto	count = 0;

		auto newSample = [ & ] () sidinline_lambda
		{
			const auto	sample = out[ count ] = resampler.output ();

			digiOut[ count++ ] = digi.capture ( registers.data (), voices, sample );
		};

		// A voice that ring modulates another one, but changes its own oscillator on the way: no
		// voice can get ahead of the others then
		auto ringModulates = [ this ] ( const int from, const int to ) sidinline_lambda
		{
			return voices[ to ].waveformGenerator.isRingModulated () && voices[ from ].waveformGenerator.isPullingDown ();
		};

		const auto	isEntangled = is6581 && ( ringModulates ( 2, 0 ) || ringModulates ( 0, 1 ) || ringModulates ( 1, 2 ) );

		// Some digi modes look at the voices with every sample
		const auto	needsVoices = digi.needsVoices ();

		while ( cycles )
		{
			// Up to the next sync
			auto	steps = std::min ( { cycles / filterCycles, nextVoiceSync / filterCycles, VoiceSteps::maxSteps } );

			if ( needsVoices )
				steps = std::min ( steps, resampler.stepsToOutput () );

			if ( steps && missingCycles () == filterCycles && ! isEntangled && ! declick.isPending ) [[ likely ]]
			{
				clockSteps ( steps, newSample );

				const auto	clocked = steps * filterCycles;

				cycles -= clocked;
				if ( nextVoiceSync -= clocked; ! nextVoiceSync ) [[ unlikely ]]
					voiceSync ( true );
			}
			else
			{
				const auto	clocked = std::min ( cycles, missingCycles () );

				clockVoices ( clocked, isEntangled );
				cycles -= clocked;

				if ( ! missingCycles () && finishStep () )
					newSample ();
			}
		}

		return count;
	}

	// Any number of cycles without the samples. Once nothing moves in the chip anymore, only the external
	// filter goes on, the rest starts again early enough to be back in step at the end
	void clockUnheard ( unsigned cycles ) noexcept
	{
		const auto	round = resampler.roundCycles ();

		while ( cycles )
		{
			// The first time up to a whole filter step
			const auto	length = std::min ( cycles, wholeSteps ( round ) );

			(void)clockInto ( samples.data (), digiSamples.data (), length );
			cycles -= length;

			if ( cycles >= 2 * round && isResting () )
			{
				const auto	skipped = ( cycles / round - 1 ) * round;

				holdLevel ( skipped );
				cycles -= skipped;
			}
		}
	}

	// For a resting chip, the cycles have to be whole filter steps
	void holdLevel ( const unsigned cycles ) noexcept
	{
		float	levels[ numVoices ] = {};

		for ( auto i = 0; i < numVoices; ++i )
		{
			voices[ i ].clock ( filterCycles, {}, levels[ i ] );
			voices[ i ].envelopeGenerator.skipSteady ( cycles - filterCycles );
		}

		externalFilter.hold ( clockFilter ( levels, filterCycles ), cycles / filterCycles, filterCycles );
	}

	// A block of whole filter steps without a sync in it. One voice after the other and then all that comes
	// after them, so each of these loops has what it needs in registers
	template <typename Fn>
	sidinline void clockSteps ( const unsigned count, Fn&& newSample ) noexcept
	{
		// Every voice can ring modulate the next one
		const typename Oscillator::Phase	phases[ numVoices ] = { voices[ 2 ].waveformGenerator.getPhase (), voices[ 0 ].waveformGenerator.getPhase (), voices[ 1 ].waveformGenerator.getPhase () };

		VoiceSteps	steps;

		for ( auto v = 0; v < numVoices; ++v )
			voices[ v ].clockSteps ( count, phases[ v ], filter.getVoiceInput (), steps.voltages[ v ], filter.needsEnvelope ( v ) ? steps.envelopes[ v ] : nullptr );

		int		outputs[ VoiceSteps::maxSteps ];
		auto	external = externalFilter;
		auto	numOutputs = 0;

		filter.clock ( steps, count, filterCycles, [ & ] ( const int level ) sidinline_lambda
		{
			outputs[ numOutputs++ ] = external.clock ( level + INT16_MIN, filterCycles );
		} );

		externalFilter = external;

		resampler.inputSteps ( outputs, count, newSample );
	}

	// The voices only, up to the end of the filter step at most
	void clockVoices ( const unsigned cycles, const bool isEntangled ) noexcept
	{
		auto&	[ o1, o2, o3 ] = stepLevels;

		for ( auto left = cycles; left; )
		{
			const auto	run = std::min ( left, nextVoiceSync );

			if ( ! isEntangled ) [[ likely ]]
			{
				// Every voice can ring modulate the next one
				const auto	phase1 = voices[ 0 ].waveformGenerator.getPhase ();
				const auto	phase2 = voices[ 1 ].waveformGenerator.getPhase ();

				voices[ 0 ].clock ( run, voices[ 2 ].waveformGenerator.getPhase (), o1 );
				voices[ 1 ].clock ( run, phase1, o2 );
				voices[ 2 ].clock ( run, phase2, o3 );
			}
			else
			{
				clockEntangled ( run, o1, o2, o3 );
			}

			left -= run;
			if ( nextVoiceSync -= run; ! nextVoiceSync ) [[ unlikely ]]
				voiceSync ( true );
		}

		stepCycles += cycles;
	}

	// The voices one cycle at a time, for when one changes the oscillator that ring modulates another one
	sidnoinline void clockEntangled ( const unsigned cycles, float& o1, float& o2, float& o3 ) noexcept
	{
		for ( auto i = 0u; i < cycles; ++i )
		{
			voices[ 0 ].clock ( 1, voices[ 2 ].waveformGenerator.getPhase (), o1 );

			// This cycle's output may have changed the accumulator already
			voices[ 1 ].clock ( 1, { voices[ 0 ].waveformGenerator.getAccumulator (), 0 }, o2 );
			voices[ 2 ].clock ( 1, { voices[ 1 ].waveformGenerator.getAccumulator (), 0 }, o3 );
		}
	}

	// Takes the filter and all after it to the cycle the voices are at. Returns true if there is a new output
	// sample, only a complete step can bring one
	[[ nodiscard ]] bool finishStep () noexcept
	{
		const auto	level = clockFilter ( stepLevels, stepCycles );
		const auto	hasSample = resampler.input ( clockExternalFilter ( level, stepCycles ), stepCycles );

		std::ranges::fill ( stepLevels, 0.0f );
		stepCycles = 0;

		return hasSample;
	}

	// One step, with the voices added up over it. Returns the input of the external filter
	[[ nodiscard ]] int clockFilter ( const float ( &levels )[ numVoices ], const unsigned cycles ) noexcept
	{
		VoiceSteps	step;

		const auto&	input = filter.getVoiceInput ();
		const auto	average = input.scale / float ( cycles );

		for ( auto v = 0; v < numVoices; ++v )
		{
			const auto	envelope = step.envelopes[ v ][ 0 ] = voices[ v ].envelopeGenerator.output ();
			step.voltages[ v ][ 0 ] = input.normalize ( levels[ v ], average, input.offsets[ envelope ] );
		}

		auto	output = 0;
		filter.clock ( step, 1, cycles, [ &output ] ( const int level ) sidinline_lambda	{	output = level + INT16_MIN;	} );

		return output;
	}

	[[ nodiscard ]] sidinline int clockExternalFilter ( const int input, const unsigned cycles ) noexcept
	{
		if ( declick.isPending ) [[ unlikely ]]
		{
			declick.isPending = false;
			externalFilter.settle ( input );
			return 0;
		}

		return externalFilter.clock ( input, cycles );
	}
};
//-----------------------------------------------------------------------------

}
