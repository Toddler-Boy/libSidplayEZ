/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2022 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2000-2001 Simon White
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

#include "Mixer.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <numbers>

#include "config.h"
#include "fm/SoundExpander.h"
#include "sid/Chip.h"

namespace libUltraSID
{

static constexpr auto	fullScale = 1.0f / 32'768.0f;
static constexpr auto	centerGain = 0.708f;		// -3 dB

//-----------------------------------------------------------------------------

void Mixer::removeChips () noexcept
{
	chips.clear ();
	channels.clear ();
	soundExpander = nullptr;
}
//-----------------------------------------------------------------------------

void Mixer::setFmLevel ( const float decibels ) noexcept
{
	fmGain = std::pow ( 10.0f, decibels / 20.0f );
}
//-----------------------------------------------------------------------------

void Mixer::begin ( const std::span<float> newLeft, const std::span<float> newRight, const std::span<const std::span<int8_t>> newDigis ) noexcept
{
	assert ( newRight.empty () || newRight.size () == newLeft.size () );
	assert ( newDigis.empty () || ( newDigis.size () >= chips.size () && std::ranges::all_of ( newDigis, [ & ] ( const auto& digi ) { return digi.size () >= newLeft.size (); } ) ) );

	left = newLeft;
	right = newRight;
	digis = newDigis;
	position = 0;
}
//-----------------------------------------------------------------------------

bool Mixer::needsMoreSamples () const noexcept
{
	return size_t ( chips.front ()->getNumSamples () ) < left.size () - position;
}
//-----------------------------------------------------------------------------

void Mixer::clockChips () noexcept
{
	for ( const auto chip : chips )
		chip->clock ();

	if ( soundExpander )
		soundExpander->clock ();
}
//-----------------------------------------------------------------------------

void Mixer::discardSamples () noexcept
{
	for ( const auto chip : chips )
		chip->removeAllSamples ();

	if ( soundExpander )
		soundExpander->discardSamples ();
}
//-----------------------------------------------------------------------------

void Mixer::mix () noexcept
{
	// All chips run at the same clock, so they have the same number of samples
	const auto	count = std::min ( chips.front ()->getNumSamples (), int ( left.size () - position ) );

	mixDigis ( count );
	mixSids ( count );

	if ( soundExpander )
		mixFm ( count );

	for ( const auto chip : chips )
		chip->removeSamples ( count );

	position += size_t ( count );
}
//-----------------------------------------------------------------------------

void Mixer::mixDigis ( const int count ) noexcept
{
	if ( digis.empty () )
		return;

	for ( auto i = size_t ( 0 ); i < chips.size (); ++i )
		std::copy_n ( chips[ i ]->getDigiSamples (), count, digis[ i ].begin () + ptrdiff_t ( position ) );
}
//-----------------------------------------------------------------------------

tune::Channel Mixer::getChannel ( const size_t chipNo ) const noexcept
{
	if ( chipNo < channels.size () )
		return channels[ chipNo ];

	return chipNo == 0 ? tune::Channel::left : chipNo == 1 ? tune::Channel::right : tune::Channel::center;
}
//-----------------------------------------------------------------------------

void Mixer::mixSids ( const int count ) noexcept
{
	// The first chip on a side replaces what's in the buffer, the others add up
	auto addTo = [ this, count ] ( const std::span<float> side, bool& hasSamples, const sid::Chip& chip, const float gain )
	{
		const auto	out = side.data () + position;
		const auto	in = chip.getSamples ();

		if ( hasSamples )
			for ( auto i = 0; i < count; ++i )
			{
				auto	sample = in[ i ] * fullScale * gain;
				sidkeepproduct ( sample );

				out[ i ] += sample;
			}
		else
			for ( auto i = 0; i < count; ++i )
				out[ i ] = in[ i ] * fullScale * gain;

		hasSamples = true;
	};

	auto	hasLeft = false;
	auto	hasRight = false;

	if ( right.empty () )
	{
		for ( const auto chip : chips )
			addTo ( left, hasLeft, *chip, 1.0f );

		return;
	}

	for ( auto i = size_t ( 0 ); i < chips.size (); ++i )
	{
		const auto	channel = getChannel ( i );
		const auto	gain = channel == tune::Channel::center ? centerGain : 1.0f;

		if ( channel != tune::Channel::right )
			addTo ( left, hasLeft, *chips[ i ], gain );

		if ( channel != tune::Channel::left )
			addTo ( right, hasRight, *chips[ i ], gain );
	}

	// A side without a chip gets the same as the other one
	const auto	start = ptrdiff_t ( position );

	if ( ! hasRight )
		std::copy_n ( left.begin () + start, count, right.begin () + start );
	else if ( ! hasLeft )
		std::copy_n ( right.begin () + start, count, left.begin () + start );
}
//-----------------------------------------------------------------------------

void Mixer::mixFm ( const int count ) noexcept
{
	const auto	samples = soundExpander->getSamples ();

	if ( hasFmDigi && ! digis.empty () )
		for ( auto i = 0; i < count; ++i )
			digis.front ()[ position + size_t ( i ) ] = chips.front ()->getDigi ().condition ( float ( samples[ i ] ) * ( 1.5f / 64.0f ) );

	// In the center. A lone SID plays at full level on both sides, then the FM chip does too
	const auto	scale = ( ! right.empty () && chips.size () > 1 ? centerGain : 1.0f ) * fmGain * fullScale;

	for ( const auto side : { left, right } )
		if ( ! side.empty () )
			for ( auto i = 0; i < count; ++i )
			{
				auto	sample = samples[ i ] * scale;
				sidkeepproduct ( sample );

				side[ position + size_t ( i ) ] += sample;
			}

	soundExpander->removeSamples ( count );
}
//-----------------------------------------------------------------------------

}
