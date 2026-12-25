/*
* This file is part of libsidplayfp, a SID player engine.
*
* Copyright 2011-2023 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2000 Simon White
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
#include <cassert>
#include <cmath>
#include <cstring>

#include "fm/SoundExpander.h"
#include "mixer.h"
#include "sidemu.h"

namespace libsidplayfp {

constexpr auto	centerGain = 0.708f;	// -3dB per side

//-----------------------------------------------------------------------------

void Mixer::clockChips () noexcept
{
	for ( auto chp : m_chips )
		chp->clock ();

	if ( m_soundExpander )
		m_soundExpander->clock ();
}
//-----------------------------------------------------------------------------

void Mixer::resetBufs () noexcept
{
	for ( auto chp : m_chips )
		chp->setBufferPos ( 0 );

	if ( m_soundExpander )
		m_soundExpander->setBufferPos ( 0 );
}
//-----------------------------------------------------------------------------

void Mixer::doMix () noexcept
{
	// extract buffer info now that the SID is updated
	// clock() may update bufferpos
	// NB: if more than one chip exists, their bufferpos is identical to first chip's
	const auto	sampleCount = m_chips.front ()->bufferpos ();
	const auto	toCopy = std::min ( sampleCount, int ( m_sampleCount - m_sampleIndex ) );

	const auto	samplesLeft = sampleCount - toCopy;

	constexpr auto smp16ToFloat = [] ( const int16_t input )
	{
		constexpr auto inv = 1.0f / ( INT16_MAX + 1 );

		return input * inv;
	};

	auto convertBuffer = [ &smp16ToFloat ] ( float* out, int16_t* in, int count )
	{
		for ( auto i = 0; i < count; ++i )
			out[ i ] = smp16ToFloat ( in[ i ] );
	};

	auto sumBuffer = [ &smp16ToFloat ] ( float* out, int16_t* in, int count )
	{
		for ( auto i = 0; i < count; ++i )
			out[ i ] += smp16ToFloat ( in[ i ] );
	};

	// Copy digi buffers, unless the caller wants none
	if ( ! m_digiBuffers.empty () )
	{
		for ( auto i = 0; auto chp : m_chips )
		{
			const auto	buf = chp->getDigiBuffer ();

			// move digi data to final buffer
			std::memcpy ( m_digiBuffers[ i++ ].data () + m_sampleIndex, buf, toCopy );

			// move the unhandled data to start of buffer, if any (the ranges overlap)
			std::memmove ( buf, buf + toCopy, samplesLeft * sizeof ( *buf ) );
		}
	}

	// Render chips
	if ( ! m_sampleBuffer[ 1 ] )
	{
		//
		// Render all chips into same mono-output
		//
		for ( auto chp : m_chips )
		{
			const auto	buf = chp->getBuffer ();
			const auto	outBuf = m_sampleBuffer[ 0 ] + m_sampleIndex;

			if ( chp == m_chips[ 0 ] )
				convertBuffer ( outBuf, buf, toCopy );
			else
				sumBuffer ( outBuf, buf, toCopy );

			// move the unhandled data to start of buffer, if any
			std::memmove ( buf, buf + toCopy, samplesLeft * sizeof ( *buf ) );

			// Update sample-position
			chp->setBufferPos ( samplesLeft );
		}
	}
	else
	{
		//
		// Render every chip into the left buffer, the right one, or both
		//
		// The first chip on a side assigns, the rest sum
		bool	written[ 2 ] = { false, false };

		auto renderTo = [ & ] ( const int side, const int16_t* buf, const float gain )
		{
			const auto	outBuf = m_sampleBuffer[ side ] + m_sampleIndex;

			if ( written[ side ] )
			{
				for ( auto i = 0; i < toCopy; ++i )
					outBuf[ i ] += smp16ToFloat ( buf[ i ] ) * gain;
			}
			else
			{
				for ( auto i = 0; i < toCopy; ++i )
					outBuf[ i ] = smp16ToFloat ( buf[ i ] ) * gain;

				written[ side ] = true;
			}
		};

		// Without a placement by the tune, everything past the second chip is centered
		auto getChannel = [ this ] ( const size_t i )
		{
			if ( i < m_channels.size () )
				return m_channels[ i ];

			return i == 0 ? SidTuneInfo::CHANNEL_LEFT : i == 1 ? SidTuneInfo::CHANNEL_RIGHT : SidTuneInfo::CHANNEL_CENTER;
		};

		for ( auto i = size_t ( 0 ); auto chp : m_chips )
		{
			const auto	buf = chp->getBuffer ();

			switch ( getChannel ( i ) )
			{
				case SidTuneInfo::CHANNEL_LEFT:		renderTo ( 0, buf, 1.0f );	break;
				case SidTuneInfo::CHANNEL_RIGHT:	renderTo ( 1, buf, 1.0f );	break;

				case SidTuneInfo::CHANNEL_CENTER:
					renderTo ( 0, buf, centerGain );
					renderTo ( 1, buf, centerGain );
					break;
			}

			// move the unhandled data to start of buffer, if any
			std::memmove ( buf, buf + toCopy, samplesLeft * sizeof ( *buf ) );
			chp->setBufferPos ( samplesLeft );

			++i;
		}

		// Mirror into a side that got nothing
		for ( auto side = 0; side < 2; ++side )
			if ( ! written[ side ] && written[ ! side ] )
				std::copy_n ( m_sampleBuffer[ ! side ] + m_sampleIndex, toCopy, m_sampleBuffer[ side ] + m_sampleIndex );
	}

	if ( m_soundExpander )
		mixSoundExpander ( toCopy );

	m_sampleIndex += toCopy;
}
//-----------------------------------------------------------------------------

void Mixer::mixSoundExpander ( const int count ) noexcept
{
	assert ( m_soundExpander->getBufferPos () >= count && "the FM chip has to keep up with the SIDs" );

	// A lone SID plays at full level on both sides, so the FM chip does too
	const auto	isStereo = m_sampleBuffer[ 1 ] && m_chips.size () > 1;
	const auto	scale = ( isStereo ? centerGain : 1.0f ) * m_fmGain / ( INT16_MAX + 1 );

	const auto	buf = m_soundExpander->getBuffer ();

	if ( m_fmDigi && ! m_digiBuffers.empty () )
		for ( auto i = 0; i < count; ++i )
			m_digiBuffers.front ()[ m_sampleIndex + uint32_t ( i ) ] = m_chips.front ()->conditionDigi ( float ( buf[ i ] ) * ( 1.5f / 64.0f ) );

	for ( const auto side : m_sampleBuffer )
		if ( side )
			for ( auto i = 0; i < count; ++i )
				side[ m_sampleIndex + uint32_t ( i ) ] += buf[ i ] * scale;

	// Keep what did not fit
	const auto	samplesLeft = m_soundExpander->getBufferPos () - count;
	std::copy_n ( buf + count, samplesLeft, buf );
	m_soundExpander->setBufferPos ( samplesLeft );
}
//-----------------------------------------------------------------------------

bool Mixer::needsMoreSamples () const noexcept
{
	// Clocking on top of samples the chips still hold would append past the end of their fixed buffer
	return m_chips.front ()->bufferpos () < int ( m_sampleCount - m_sampleIndex );
}
//-----------------------------------------------------------------------------

void Mixer::begin ( std::span<float> bufferL, std::span<float> bufferR, std::span<const std::span<int8_t>> digiBuffers ) noexcept
{
	assert ( ( bufferR.empty () || bufferR.size () == bufferL.size () ) && "stereo needs two buffers of the same length" );

	m_sampleIndex = 0;
	m_sampleCount = uint32_t ( bufferL.size () );
	m_sampleBuffer[ 0 ] = bufferL.data ();
	m_sampleBuffer[ 1 ] = bufferR.empty () ? nullptr : bufferR.data ();
	m_digiBuffers = digiBuffers;

	// All or nothing: anything short of one full buffer per chip means the caller got its
	// chips wrong, so drop digi output rather than write past the end
	if ( ! m_digiBuffers.empty () )
	{
		auto	usable = m_digiBuffers.size () >= m_chips.size ();

		for ( auto i = 0u; usable && i < m_chips.size (); ++i )
			usable = m_digiBuffers[ i ].size () >= m_sampleCount;

		if ( ! usable )
		{
			assert ( false && "one digi buffer per chip is required, see getNumChips ()" );
			m_digiBuffers = {};
		}
	}
}
//-----------------------------------------------------------------------------

void Mixer::clearSids () noexcept
{
	m_chips.clear ();
	m_channels.clear ();
	m_soundExpander = nullptr;
}
//-----------------------------------------------------------------------------

void Mixer::addSid ( sidemu* chip ) noexcept
{
	if ( chip )
		m_chips.push_back ( chip );
}
//-----------------------------------------------------------------------------

void Mixer::setChannels ( std::vector<SidTuneInfo::channel_t> channels ) noexcept
{
	m_channels = std::move ( channels );
}
//-----------------------------------------------------------------------------

void Mixer::setFmLevel ( const float decibels ) noexcept
{
	m_fmGain = std::pow ( 10.0f, decibels / 20.0f );
}
//-----------------------------------------------------------------------------

void Mixer::setSamplerate ( uint32_t rate ) noexcept
{
	m_sampleRate = rate;
}
//-----------------------------------------------------------------------------

}
