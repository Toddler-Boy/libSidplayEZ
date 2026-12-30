#pragma once
/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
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

#include <bit>
#include <cstdint>
#include <iterator>

#include "../config.h"

namespace libUltraSID::sid
{

// What the filters of both models have in common: the registers, and the lookup tables they select
template <bool useFilter>
class Filter
{
public:
	Filter () noexcept
	{
		for ( auto i = 0u; i < std::size ( inputCounts ); ++i )
		{
			// The three voices and the audio input go into the filter or straight into the mixer
			const auto	numFiltered = std::popcount ( i & 0x0F );
			const auto	numOutputs = std::popcount ( i & 0x70 );
			const auto	numMixed = 4 - numFiltered + numOutputs - ( isVoice3Off ( i ) ? 1 : 0 );

			inputCounts[ i ] = uint8_t ( ( numFiltered << 4 ) | numMixed );
		}
	}

	virtual ~Filter () = default;

	// Without input, and nothing moves in here anymore
	[[ nodiscard ]] bool isResting () const noexcept	{	return ! useFilter || settled;	}

	void reset () noexcept
	{
		writeCutoffLow ( 0 );
		writeCutoffHigh ( 0 );
		writeModeVolume ( 15 );
		writeResonanceRouting ( 0 );
	}

	void writeCutoffLow ( const uint8_t value ) noexcept
	{
		if constexpr ( useFilter )
		{
			fc = ( fc & 0x7F8 ) | ( value & 7 );

			updateCenterFrequency ();
		}
	}

	void writeCutoffHigh ( const uint8_t value ) noexcept
	{
		if constexpr ( useFilter )
		{
			fc = ( ( value << 3 ) & 0x7F8 ) | ( fc & 7 );

			updateCenterFrequency ();
		}
	}

	void writeResonanceRouting ( const uint8_t value ) noexcept
	{
		constexpr auto	mask = useFilter ? 0x0F : 0x00;

		const auto	oldRouting = routing;
		const auto	oldResonance = currentResonance;

		routing = ( routing & 0xF0 ) | ( value & mask );

		if constexpr ( useFilter )
			currentResonance = resonance + ( ( value >> 4 ) << 16 );

		if ( routing != oldRouting || currentResonance != oldResonance )
			settled = false;

		updateMixing ();
	}

	void writeModeVolume ( const uint8_t value ) noexcept
	{
		constexpr auto	mask = useFilter ? 0xF0 : 0x80;

		routing = ( routing & 0x0F ) | ( value & mask );

		currentVolume = volume + ( ( value & 0x0F ) << 16 );

		updateMixing ();
	}

protected:
	// The model's tables, and the ones in there for the current settings
	const uint16_t* const*	mixer = nullptr;
	const uint16_t* const*	summer = nullptr;
	const uint16_t*	resonance = nullptr;
	const uint16_t*	volume = nullptr;

	const uint16_t*	currentVolume = nullptr;
	const uint16_t*	currentMixer = nullptr;
	const uint16_t*	currentSummer = nullptr;
	const uint16_t*	currentResonance = nullptr;

	// Low-pass, band-pass and high-pass output
	int	Vlp = 0;
	int	Vbp = 0;
	int	Vhp = 0;

	// Audio input
	int	Ve = 0;

	// The cutoff register, 11 bits
	unsigned	fc = 0;

	bool	isVoice3Muted = false;		// off and not filtered, only its transistor leaks a bit

	bool	settled = false;			// nothing goes into the filter and nothing moves in there anymore
	bool	isSlow = false;				// the cutoff is low enough for steps twice as long

	uint8_t	routing = 0;				// voice 3 off, high-pass, band-pass, low-pass, then what's filtered: audio input, voice 3, 2, 1
	uint8_t	inputCounts[ 256 ];			// by the routing: inputs of the summer << 4 | inputs of the mixer

	// Two whole steps
	static constexpr auto	slowStepCycles = 16;

	sidinline virtual void updateCenterFrequency () noexcept = 0;

private:
	// The switch has no effect on a filtered voice 3
	[[ nodiscard ]] static constexpr bool isVoice3Off ( const unsigned routing ) noexcept	{	return ( routing & 0x84 ) == 0x80;	}

	sidinline void updateMixing () noexcept
	{
		isVoice3Muted = isVoice3Off ( routing );

		const auto	counts = inputCounts[ routing ];

		currentMixer = mixer[ counts & 0xF ];

		if constexpr ( useFilter )
			currentSummer = summer[ counts >> 4 ];
	}
};
//-----------------------------------------------------------------------------

}
