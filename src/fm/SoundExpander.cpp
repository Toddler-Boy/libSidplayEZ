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
	samplePosition = 0;
	heldSample = 0;
	dcLevel = 0;
}
//-----------------------------------------------------------------------------

void SoundExpander::setSampling ( const double systemFrequency, const double outputFrequency ) noexcept
{
	samplesPerCycle = uint32_t ( std::llround ( YM3812::sampleRate / systemFrequency * 0x1p32 ) );

	resampler.setup ( systemFrequency, outputFrequency );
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

int SoundExpander::nextSample () noexcept
{
	// Half-wave sounds sit above zero, a high-pass at 1.9 Hz takes the offset out as the coupling capacitor does
	constexpr auto	dcShift = 12;

	const auto	sample = chip.clock () - ( dcLevel >> dcShift );
	dcLevel += sample;

	return std::clamp<int> ( sample, INT16_MIN, INT16_MAX );
}
//-----------------------------------------------------------------------------

void SoundExpander::clock () noexcept
{
	const auto	now = eventScheduler.getTime ( EVENT_CLOCK_PHI1 );
	auto		cycles = now - accessClock;
	accessClock = now;

	auto feed = [ this ] ( const int input )
	{
		if ( resampler.input ( input ) ) [[ unlikely ]]
			buffer[ size_t ( bufferPos++ ) ] = resampler.output ();
	};

	while ( cycles > 0 )
	{
		// The DAC holds its level until the next sample is due
		const auto	held = std::min<event_clock_t> ( cycles, ( UINT32_MAX - samplePosition ) / samplesPerCycle );

		for ( auto i = event_clock_t ( 0 ); i < held; ++i )
			feed ( heldSample );

		samplePosition += uint32_t ( held ) * samplesPerCycle;
		cycles -= held;

		if ( cycles == 0 )
			break;

		// It steps somewhere inside this cycle, weigh both levels by their share
		samplePosition += samplesPerCycle;

		const auto	next = nextSample ();
		feed ( heldSample + int ( int64_t ( next - heldSample ) * samplePosition / samplesPerCycle ) );

		heldSample = next;
		--cycles;
	}
}
//-----------------------------------------------------------------------------

}
