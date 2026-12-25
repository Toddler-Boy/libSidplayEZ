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

#include <array>
#include <cstdint>

#include "YM3812.h"

#include "../c64/Banks/Bank.h"
#include "../EventScheduler.h"
#include "../sidplayfp/residfp/resample/TwoPassSincResampler.h"

namespace libsidplayfp
{

class SaveState;

/**
* FM cartridge at $DF00-$DFFF: the Commodore SFX Sound Expander and the FM-YAM that
* follows it. Clocked with the same cycles as the SIDs, it returns as many samples
*/
class SoundExpander final : public Bank
{
	friend class SaveState;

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
	[[ nodiscard ]] int16_t* getBuffer () noexcept		{	return buffer.data ();	}

private:
	[[ nodiscard ]] int nextSample () noexcept;

	EventScheduler&	eventScheduler;
	Bank&			openBus;

	YM3812	chip;
	uint8_t	selectedRegister = 0;

	event_clock_t	accessClock = 0;

	// Chip samples per C64 cycle, and the position between two of them, as 0.32 fixed point
	uint32_t	samplesPerCycle = 0;
	uint32_t	samplePosition = 0;

	int32_t		heldSample = 0;
	int32_t		dcLevel = 0;

	reSIDfp::TwoPassSincResampler<2>	resampler;

	std::array<int16_t, 5'000>	buffer;
	int		bufferPos = 0;
};
//-----------------------------------------------------------------------------

}
