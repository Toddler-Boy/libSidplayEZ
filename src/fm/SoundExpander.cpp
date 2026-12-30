/*
* This file is part of libUltraSID
*
* Copyright 2026 Michael Hartmann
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

#include "SoundExpander.h"

#include <algorithm>

namespace libUltraSID::fm
{

SoundExpander::SoundExpander ( EventScheduler& scheduler, c64::Bank& _openBus ) noexcept
	: eventScheduler ( scheduler )
	, openBus ( _openBus )
{
}
//-----------------------------------------------------------------------------

void SoundExpander::reset () noexcept
{
	chip.reset ();
	resampler.reset ();

	selectedRegister = 0;
	accessClock = 0;
	time = sampleLength;
	dcLevel = 0;
}
//-----------------------------------------------------------------------------

void SoundExpander::setRates ( const double clockFrequency, const double sampleRate ) noexcept
{
	constexpr auto	stepCycles = dsp::StepResampler<1>::stepCycles;

	resampler.setup ( YM3812::sampleRate, sampleRate, dsp::ResamplerOutput::passband ( sampleRate ) );

	// Both ratios are exact fractions, and so is the one between chip samples and cycles that follows from
	// them. That's why the FM chip can never drift away from the SIDs, or run out of samples for them
	const auto	[ chipSamples, outputs ] = dsp::SincResampler::getRatio ( YM3812::sampleRate, sampleRate );
	const auto	[ sidSteps, sidOutputs ] = dsp::SincResampler::getRatio ( clockFrequency / stepCycles, sampleRate );

	sampleLength = unsigned ( sidSteps ) * stepCycles * unsigned ( outputs );
	cycleLength = unsigned ( chipSamples ) * unsigned ( sidOutputs );
	time = sampleLength;
}
//-----------------------------------------------------------------------------

void SoundExpander::poke ( const uint16_t address, const uint8_t value ) noexcept
{
	const auto	reg = address & 0xFF;

	if ( reg == 0x40 )
	{
		selectedRegister = value;
	}
	else if ( reg == 0x50 )
	{
		clock ();
		chip.write ( selectedRegister, value );
	}
}
//-----------------------------------------------------------------------------

uint8_t SoundExpander::peek ( const uint16_t address ) noexcept
{
	if ( ( address & 0xFF ) != 0x60 )
		return openBus.peek ( address );

	clock ();
	return chip.readStatus ();
}
//-----------------------------------------------------------------------------

void SoundExpander::clock () noexcept
{
	const auto	now = eventScheduler.getTime ( EVENT_CLOCK_PHI1 );

	time += uint64_t ( now - accessClock ) * cycleLength;
	accessClock = now;

	auto	due = int ( time / sampleLength );
	time %= sampleLength;

	std::array<int, 64>	block;

	while ( due > 0 )
	{
		const auto	count = std::min ( due, int ( block.size () ) );
		due -= count;

		chip.clock ( block.data (), count );

		// Half-wave sounds sit above zero, a high-pass at 1.9 Hz takes the offset out as the coupling capacitor does
		constexpr auto	dcShift = 12;

		for ( auto i = 0; i < count; ++i )
		{
			auto&	sample = block[ size_t ( i ) ];

			sample -= dcLevel >> dcShift;
			dcLevel += sample;
		}

		resampler.inputBlock ( block.data (), count, [ this ] { samples[ size_t ( numSamples++ ) ] = dsp::ResamplerOutput::softClip ( resampler.output () ); } );
	}
}
//-----------------------------------------------------------------------------

void SoundExpander::removeSamples ( const int count ) noexcept
{
	std::copy ( samples.begin () + count, samples.begin () + numSamples, samples.begin () );
	numSamples -= count;
}
//-----------------------------------------------------------------------------

}
