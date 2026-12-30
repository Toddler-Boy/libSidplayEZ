#pragma once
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

#include <cstdint>
#include <span>
#include <vector>

#include "tune/Info.h"

namespace libUltraSID::sid { class Chip; }
namespace libUltraSID::fm { class SoundExpander; }

namespace libUltraSID
{

// Collects the samples of all chips and puts them where they belong
class Mixer final
{
public:
	void addSid ( sid::Chip& chip )										{	chips.push_back ( &chip );			}
	void setSoundExpander ( fm::SoundExpander& expander ) noexcept		{	soundExpander = &expander;			}
	void removeChips () noexcept;

	// One per chip, or empty if the tune doesn't say where its chips belong
	void setChannels ( std::vector<tune::Channel> newChannels ) noexcept	{	channels = std::move ( newChannels );	}

	// The FM chip against the SIDs, in dB
	void setFmLevel ( float decibels ) noexcept;

	// Its output takes the place of the first chip's digi
	void setFmDigi ( const bool isOn ) noexcept							{	hasFmDigi = isOn;	}

	/**
	* Starts a block
	*
	* @param right empty for mono
	* @param digis one for each chip, or empty for none at all
	*/
	void begin ( std::span<float> left, std::span<float> right, std::span<const std::span<int8_t>> digis ) noexcept;

	[[ nodiscard ]] bool isFinished () const noexcept					{	return position >= left.size ();	}
	[[ nodiscard ]] uint32_t getNumSamples () const noexcept			{	return uint32_t ( position );		}

	// Do the chips have to run on to finish the block?
	[[ nodiscard ]] bool needsMoreSamples () const noexcept;

	// To the present moment
	void clockChips () noexcept;

	void mix () noexcept;
	void discardSamples () noexcept;

private:
	std::vector<sid::Chip*>		chips;
	std::vector<tune::Channel>	channels;

	fm::SoundExpander*	soundExpander = nullptr;
	float				fmGain = 1.0f;
	bool				hasFmDigi = false;

	std::span<float>	left;
	std::span<float>	right;
	std::span<const std::span<int8_t>>	digis;
	size_t				position = 0;

	[[ nodiscard ]] tune::Channel getChannel ( size_t chipNo ) const noexcept;

	void mixDigis ( int count ) noexcept;
	void mixSids ( int count ) noexcept;
	void mixFm ( int count ) noexcept;
};
//-----------------------------------------------------------------------------

}
