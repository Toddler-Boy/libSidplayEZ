#pragma once
/*
* This file is part of libsidplayfp, a SID player engine.
*
* Copyright 2011-2023 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright (C) 2000 Simon White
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
* Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
*/

#include <cstdint>
#include <span>
#include <vector>

#include "EZ/config.h"
#include "sidplayfp/SidTuneInfo.h"

namespace libsidplayfp
{

class sidemu;
class SoundExpander;

/**
* This class implements the mixer
*/
class Mixer
{
private:
	std::vector<sidemu*>	m_chips;

	SoundExpander*	m_soundExpander = nullptr;
	bool			m_fmDigi = false;
	float			m_fmGain = 1.0f;

	// Output channel per chip, empty when the tune does not place them itself
	std::vector<SidTuneInfo::channel_t>	m_channels;

	// Mixer settings
	float*		m_sampleBuffer[ 2 ] = { nullptr, nullptr };
	std::span<const std::span<int8_t>>	m_digiBuffers;
	uint32_t	m_sampleCount = 0;
	uint32_t	m_sampleIndex = 0;

	uint32_t	m_sampleRate = 0;

	void mixSoundExpander ( int count ) noexcept;

public:
	void doMix () noexcept;

	/**
	* This clocks the chips to the present moment, if they aren't already
	*/
	void clockChips () noexcept;

	/**
	* Reset sidemu buffer position discarding produced samples
	*/
	void resetBufs () noexcept;

	/**
	* Prepare for mixing cycle
	*
	* @param bufferL output buffer, and the sample count for this cycle
	* @param bufferR second output buffer, empty for mono, otherwise as long as bufferL
	* @param buffersDigi one digi buffer for every chip, each as long as bufferL, or empty
	*        for no digi output at all. Anything short of that is rejected and treated as empty
	*/
	void begin ( std::span<float> bufferL, std::span<float> bufferR, std::span<const std::span<int8_t>> buffersDigi ) noexcept;

	/**
	* Remove all SIDs and the FM cartridge from the mixer
	*/
	void clearSids () noexcept;

	/**
	* Add a SID to the mixer
	*
	* @param chip the sid emu to add
	*/
	void addSid ( sidemu* chip ) noexcept;

	/**
	* Mix in an FM cartridge, centered
	*/
	void setSoundExpander ( SoundExpander* expander ) noexcept { m_soundExpander = expander; }

	/**
	* Hand out the FM cartridge's output as the first chip's digi
	*/
	void setFmDigi ( bool enable ) noexcept { m_fmDigi = enable; }

	/**
	* Level of the FM cartridge against the SIDs
	*/
	void setFmLevel ( float decibels ) noexcept;

	/**
	* Place the chips. Only a tune that states its own placement (PSID v5) sets this
	*
	* @param channels one entry per chip, or empty
	*/
	void setChannels ( std::vector<SidTuneInfo::channel_t> channels ) noexcept;

	/**
	* Get a SID from the mixer
	*
	* @param i the number of the SID to get
	* @return a pointer to the requested sid emu or 0 if not found
	*/
	[[ nodiscard ]] sidinline sidemu* getSid ( int i ) const noexcept { return ( i < int ( m_chips.size () ) ) ? m_chips[ i ] : nullptr; }

	/**
	* Set sample rate.
	*
	* @param rate sample rate in Hertz
	*/
	void setSamplerate ( uint32_t rate ) noexcept;

	/**
	* Check if the buffer have been filled
	*/
	[[ nodiscard ]] sidinline bool notFinished () const noexcept { return m_sampleIndex < m_sampleCount; }

	/**
	* Get the number of samples generated up to now
	*/
	[[ nodiscard ]] sidinline uint32_t samplesGenerated () const noexcept { return m_sampleIndex; }

	/**
	* Check if the chips have to be clocked further to finish the block
	*/
	[[ nodiscard ]] bool needsMoreSamples () const noexcept;

	[[ nodiscard ]] sidinline int getNumChips () const noexcept { return int ( m_chips.size () ); }
};

}
