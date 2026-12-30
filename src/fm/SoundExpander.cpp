/*
* This file is part of libsidplayfp, a SID player engine.
*
*  This program is free software; you can redistribute it and/or modify
*  it under the terms of the GNU General Public License as published by
*  the Free Software Foundation; either version 2 of the License, or
*  (at your option) any later version.
*
*  This program is distributed in the hope that it will be useful,
*  but WITHOUT ANY WARRANTY; without even the implied warranty of
*  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
*  GNU General Public License for more details.
*
*  You should have received a copy of the GNU General Public License
*  along with this program; if not, write to the Free Software
*  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
*/

#include "SoundExpander.h"

#include <algorithm>
#include <cmath>

namespace libsidplayfp
{

SoundExpander::SoundExpander ( EventScheduler& _eventScheduler, Bank& _openBus )
	: eventScheduler ( _eventScheduler )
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

void SoundExpander::setSampling ( const double systemFrequency, const double outputFrequency ) noexcept
{
	using Resampler = reSIDfp::SincResampler;
	using Steps = reSIDfp::StepResampler<1>;

	resampler.setup ( YM3812::sampleRate, outputFrequency, reSIDfp::ResamplerOutput::passband ( outputFrequency ), true );

	// Both ratios are exact fractions, and so is the one between chip samples and cycles that follows from
	// them. That's why the FM chip can never drift away from the SIDs, or run out of samples for them
	const auto	[ chipSamples, outputs ] = Resampler::getRatio ( YM3812::sampleRate, outputFrequency );
	const auto	[ sidSteps, sidOutputs ] = Resampler::getRatio ( systemFrequency / Steps::stepCycles, outputFrequency );

	sampleLength = unsigned ( sidSteps ) * Steps::stepCycles * unsigned ( outputs );
	cycleLength = unsigned ( chipSamples ) * unsigned ( sidOutputs );
	time = sampleLength;
}
//-----------------------------------------------------------------------------

void SoundExpander::poke ( const uint16_t address, const uint8_t value ) noexcept
{
	switch ( address & 0xFF )
	{
		case 0x40:
			selectedRegister = value;
			break;

		case 0x50:
			clock ();
			chip.write ( selectedRegister, value );
			break;

		default:
			break;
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

	std::array<int, 64>	samples;

	while ( due > 0 )
	{
		const auto	count = std::min ( due, int ( samples.size () ) );
		due -= count;

		chip.clock ( samples.data (), count );

		// Half-wave sounds sit above zero, a high-pass at 1.9 Hz takes the offset out as the coupling capacitor does
		constexpr auto	dcShift = 12;

		for ( auto i = 0; i < count; ++i )
		{
			auto&	sample = samples[ size_t ( i ) ];

			sample -= dcLevel >> dcShift;
			dcLevel += sample;
		}

		resampler.inputBlock ( samples.data (), count, [ this ] { buffer[ size_t ( bufferPos++ ) ] = reSIDfp::ResamplerOutput::softClip ( resampler.output () ); } );
	}
}
//-----------------------------------------------------------------------------

}
