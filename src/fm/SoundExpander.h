#pragma once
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

#include <algorithm>
#include <array>
#include <cstdint>

#include "YM3812.h"

#include "../c64/Banks/Bank.h"
#include "../EventScheduler.h"
#include "../sidplayfp/residfp/resample/Resamplers.h"

namespace libsidplayfp
{

/**
* FM cartridge at $DF00-$DFFF: the Commodore SFX Sound Expander and the FM-YAM that
* follows it. Clocked with the same cycles as the SIDs, it returns as many samples
*/
class SoundExpander final : public Bank
{
public:
	/**
	* @param openBus answers the addresses without a register
	*/
	SoundExpander ( EventScheduler& eventScheduler, Bank& openBus );

	void reset () noexcept;
	void setSampling ( double systemFrequency, double outputFrequency ) noexcept;

	/**
	* Clock the chip to the present moment
	*/
	void clock () noexcept;

	[[ nodiscard ]] FmVoices getVoices () const noexcept	{	return chip.getVoices ();	}

	// Bank functions
	void poke ( uint16_t address, uint8_t value ) noexcept override;
	[[ nodiscard ]] uint8_t peek ( uint16_t address ) noexcept override;

	[[ nodiscard ]] int getBufferPos () const noexcept	{	return bufferPos;		}
	void setBufferPos ( const int pos ) noexcept		{	bufferPos = pos;		}

	/**
	* Drop all samples but the last one: this chip can be one ahead of the SIDs, never behind
	*/
	void dropSamples () noexcept
	{
		buffer[ 0 ] = buffer[ size_t ( std::max ( bufferPos, 1 ) - 1 ) ];
		bufferPos = 1;
	}
	[[ nodiscard ]] int16_t* getBuffer () noexcept		{	return buffer.data ();	}

private:

	EventScheduler&	eventScheduler;
	Bank&			openBus;

	YM3812	chip;
	uint8_t	selectedRegister = 0;

	event_clock_t	accessClock = 0;

	// Since the last chip sample. The unit is a fraction of a cycle that both lengths are multiples of,
	// and the first sample is due at once
	uint64_t	time = 1;
	unsigned	cycleLength = 1;
	unsigned	sampleLength = 1;

	int32_t		dcLevel = 0;

	reSIDfp::SincResampler	resampler;

	std::array<int16_t, 5'000>	buffer;
	int		bufferPos = 0;
};
//-----------------------------------------------------------------------------

}
