#pragma once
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

#include <array>
#include <cstddef>
#include <cstdint>

#include "../config.h"
#include "DigiMode.h"

namespace libUltraSID::sid
{

template <bool> class Voice;

// Makes one sample for the digi display with every sample of the chip, from its registers and voices
class DigiCapture final
{
public:
	DigiCapture () noexcept;

	void setMode ( DigiMode newMode ) noexcept;

	// To measure a digi's rate: the modes that calculate their level move with any music, so this takes
	// the register behind them instead
	void setScanMode ( DigiMode newMode ) noexcept;

	// Off = the levels as they are
	void setSmoothing ( const bool isOn ) noexcept
	{
		isSmoothing = isOn;
		restingVolume = notResting;
	}

	void setSampleRate ( double newSampleRate ) noexcept;

	// Only the output modes use mixedSample
	template <bool is6581>
	[[ nodiscard ]] sidinline int8_t capture ( const uint8_t* const registers, const Voice<is6581>* const voices, const int mixedSample ) noexcept
	{
		if ( registers[ 0x18 ] == restingVolume ) [[ likely ]]
			return restingSample;

		return captureLevel ( registers, voices, mixedSample );
	}

	// Does the mode look at the voices? They have to be at the time of the sample then
	[[ nodiscard ]] bool needsVoices () const noexcept
	{
		return mode == DigiMode::pwLo1 || mode == DigiMode::voice1Pwm || mode == DigiMode::voice3Out || mode == DigiMode::carmina || mode == DigiMode::escos;
	}

	// The smoothing and centering every mode ends with, for a level from outside
	[[ nodiscard ]] int8_t condition ( float level ) noexcept;

	// $D400 to $D418
	static constexpr int	watchedRegs = 25;

	// Counts the changes for DigiMode::unknown. It has to see every write: the test bit comes and goes
	// within one sample
	void countWrite ( const int reg, const uint8_t value ) noexcept
	{
		if ( ! isCounting || reg >= watchedRegs || lastValues[ size_t ( reg ) ] == value )
			return;

		lastValues[ size_t ( reg ) ] = value;
		++blockChanges[ size_t ( reg ) ];
	}

	// Changes of each register in blocks of 1/60 s. A busy block has enough of them for a digi
	struct WriteRates final
	{
		std::array<uint16_t, watchedRegs>	maxPerBlock = {};
		std::array<uint32_t, watchedRegs>	busyBlocks = {};
	};

	[[ nodiscard ]] const WriteRates& getWriteRates () const noexcept	{	return rates;	}

private:
	DigiMode	mode = DigiMode::nibble;

	// Nibble only: the volume register as long as it stays the same and the smoothing has settled,
	// which is most of the time without a digi
	static constexpr int	notResting = -1;

	int			restingVolume = notResting;
	int8_t		restingSample = 0;

	bool		isSmoothing = true;

	// The corners of the filters at the current rate, alpha is the one of the mode
	double		sampleRate = 44100.0;
	float		alpha = 0.0f;
	float		dcAlpha = 0.0f;
	float		carminaAlpha = 0.0f;

	// Two low-passes in a row, and the slowly moving center
	float		lowPass1 = 0.0f;
	float		lowPass2 = 0.0f;
	float		dc = 0.0f;

	float		carminaLowPass = 0.0f;

	// Unknown only
	bool		isCounting = false;
	WriteRates	rates;
	std::array<uint8_t, watchedRegs>	lastValues = {};
	std::array<uint16_t, watchedRegs>	blockChanges = {};
	int			blockSamples = 735;
	int			blockCountdown = 735;

	template <bool is6581>
	[[ nodiscard ]] int8_t captureLevel ( const uint8_t* registers, const Voice<is6581>* voices, int mixedSample ) noexcept;
};
//-----------------------------------------------------------------------------

}
