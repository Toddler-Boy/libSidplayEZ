#pragma once
/*
* This file is part of libsidplayfp, a SID player engine.
*
* Copyright 2011-2024 Leandro Nini <drfiemost@users.sourceforge.net>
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

#include "WaveformGenerator.h"
#include "EnvelopeGenerator.h"
#include "FilterModelConfig.h"
#include "VoiceTables.h"

namespace reSIDfp
{

/**
* Representation of SID voice block.
*/
template < bool is6581 >
class Voice final
{
public:
	using Oscillator = WaveformGenerator<is6581>;

	// The longest block for clockSteps ()
	static constexpr auto	maxSteps = 64u;

	Oscillator					waveformGenerator;
	EnvelopeGenerator			envelopeGenerator;

private:
	const VoiceTables*	tables = nullptr;

	float	envLevel = 0.0f;

public:
	/**
	* Clock several cycles and add up the amplitude modulated waveform output of each.
	*
	* The waveform DAC generates a voltage between
	* 3.43-7 V for the 6581 and 4.5-5 V for the 8580
	* corresponding to oscillator state 0 .. 4095.
	*
	* The envelope DAC generates a voltage between
	* 3.43-7 V for the 6581 and 4.51-4.99 V for the 8580
	* corresponding to envelope state 0 .. 255.
	*
	* The tables hold normalized voltages: the waveform contribution is
	* offset-centered around zero, the envelope scales it by 0..1, so the
	* result spans roughly -0.5 .. 0.5
	*
	* @param cycles how many, up to 8
	* @param ring the oscillator that ring modulates this voice, as it was before these cycles
	* @param sum gets the voice's analog output added
	*/
	sidinline void clock ( const unsigned cycles, Oscillator::Phase ring, float& sum ) noexcept
	{
		for ( auto left = cycles; left; )
		{
			const auto	steady = envelopeGenerator.clockSteady ( left );
			const auto	env = envLevel = tables->envDac[ envelopeGenerator.output () ];

			auto	level = 0;

			waveformGenerator.clock ( steady, ring, env != 0.0f, [ & ] ( const int lvl, const unsigned count ) sidinline_lambda
			{
				level += lvl * int ( count );
			} );

			// The filter amplifies rounding errors, so they have to be the same everywhere
			auto	product = float ( level ) * env;
			sidkeepproduct ( product );
			sum += product;

			ring.clock ( steady );
			left -= steady;
		}
	}

	/**
	* The same for a block of whole steps
	*
	* @param steps how many times 8 cycles, up to maxSteps
	* @param input how the filter wants the analog output
	* @param voltages gets its average over each step
	* @param envelopes gets the envelope output at the end of each step, or nullptr
	*/
	void clockSteps ( const unsigned steps, Oscillator::Phase ring, const FilterModelConfig::VoiceInput& input, int* const voltages, uint8_t* const envelopes ) noexcept
	{
		// The envelope doesn't depend on the waveform, so it goes first
		float	scales[ maxSteps ];
		int		offsets[ maxSteps ];

		const auto	isSteady = clockEnvelope ( steps, input, scales, offsets, envelopes );

		int	levels[ maxSteps ];
		clockWaveform ( steps, ring, ! isSteady || scales[ 0 ] != 0.0f, levels );

		if ( isSteady )
			for ( auto i = 0u; i < steps; ++i )
				voltages[ i ] = input.normalize ( float ( levels[ i ] ), scales[ 0 ], offsets[ 0 ] );
		else
			for ( auto i = 0u; i < steps; ++i )
				voltages[ i ] = input.normalize ( float ( levels[ i ] ), scales[ i ], offsets[ i ] );
	}

	void setTables ( const VoiceTables& newTables ) noexcept
	{
		tables = &newTables;
		waveformGenerator.setTables ( newTables );
	}

	/**
	* Write control register.
	*
	* @param control Control register value.
	*/
	void writeCONTROL_REG ( uint8_t control ) noexcept
	{
		waveformGenerator.writeCONTROL_REG ( control );
		envelopeGenerator.writeCONTROL_REG ( control );
	}

	/**
	* SID reset.
	*/
	void reset () noexcept
	{
		waveformGenerator.reset ();
		envelopeGenerator.reset ();
	}

	float getEnvLevel () const noexcept { return envLevel * VoiceTables::levelOne; }

private:
	/**
	* Clock the envelope only
	*
	* @param scales,offsets get what turns the level sum of each step into the voltage for the filter, only
	*        the first ones with a steady envelope
	* @return true if the envelope stays the same all the time
	*/
	[[ nodiscard ]] bool clockEnvelope ( const unsigned steps, const FilterModelConfig::VoiceInput& input, float* const scales, int* const offsets, uint8_t* const envelopes ) noexcept
	{
		constexpr auto	stepCycles = Oscillator::stepCycles;

		const auto	average = input.scale / stepCycles;
		const auto&	envDac = tables->envDac;

		auto fill = [ & ] ( const unsigned from, const unsigned count, const float scale ) sidinline_lambda
		{
			const auto	envelope = envelopeGenerator.output ();

			std::fill_n ( scales + from, count, scale );
			std::fill_n ( offsets + from, count, input.offsets[ envelope ] );

			if ( envelopes )
				std::fill_n ( envelopes + from, count, envelope );
		};

		if ( envelopeGenerator.steadyCycles () >= steps * stepCycles ) [[ likely ]]
		{
			envelopeGenerator.skipSteady ( steps * stepCycles );

			const auto	envelope = envelopeGenerator.output ();

			envLevel = envDac[ envelope ];
			scales[ 0 ] = envLevel * average;
			offsets[ 0 ] = input.offsets[ envelope ];

			if ( envelopes )
				std::fill_n ( envelopes, steps, envelope );

			return true;
		}

		for ( auto done = 0u; done < steps; )
		{
			if ( const auto count = std::min ( envelopeGenerator.steadyCycles () / stepCycles, steps - done ) )
			{
				envelopeGenerator.skipSteady ( count * stepCycles );

				fill ( done, count, envDac[ envelopeGenerator.output () ] * average );
				done += count;
			}
			else
			{
				// It can change in here
				auto	sum = 0.0f;

				for ( auto left = stepCycles; left; )
				{
					const auto	cycles = envelopeGenerator.clockSteady ( left );

					// Not calculated together with the sum, that would be different on other CPUs
					auto	product = envDac[ envelopeGenerator.output () ] * float ( cycles );
					sidkeepproduct ( product );
					sum += product;
					left -= cycles;
				}

				fill ( done, 1, sum * ( average / stepCycles ) );
				++done;
			}
		}

		envLevel = envDac[ envelopeGenerator.output () ];

		return false;
	}

	/**
	* Clock the waveform only
	*
	* @param isAudible false = nobody needs the levels, only the state
	* @param levels gets the sum of the levels in each step
	*/
	void clockWaveform ( const unsigned steps, Oscillator::Phase ring, const bool isAudible, int* const levels ) noexcept
	{
		constexpr auto	stepCycles = Oscillator::stepCycles;

		for ( auto done = 0u; done < steps; )
		{
			auto	count = std::min ( waveformGenerator.regularCycles () / stepCycles, steps - done );

			if ( count ) [[ likely ]]
			{
				waveformGenerator.clockSteps ( count, ring, isAudible, levels + done );
			}
			else
			{
				count = 1;
				levels[ done ] = 0;

				waveformGenerator.clock ( stepCycles, ring, isAudible, [ & ] ( const int level, const unsigned cycles ) sidinline_lambda
				{
					levels[ done ] += level * int ( cycles );
				} );
			}

			ring.clock ( count * stepCycles );
			done += count;
		}
	}
};

} // namespace reSIDfp
