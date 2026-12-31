#pragma once
/*
* This file is part of libUltra64, based on libsidplayfp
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

#include <array>
#include <cstdint>
#include <memory>
#include <span>

#include "../c64/Bank.h"
#include "../EventScheduler.h"
#include "DigiCapture.h"
#include "Model.h"
#include "Settings.h"

namespace libUltra64::sid
{

// A SID on the C64's bus. It runs whenever somebody accesses it, and collects its samples until the mixer takes them
class Chip : public c64::Bank
{
public:
	// Without its filter a chip is a lot faster, voices that go through it can't be heard then
	[[ nodiscard ]] static std::unique_ptr<Chip> create ( Model model, bool hasFilter, EventScheduler& scheduler );

	virtual ~Chip () = default;

	virtual void setRates ( double clockFrequency, double sampleRate ) = 0;

	// Only rebuilds what's different, so it can be called while playing
	virtual void setSettings ( const Settings& settings ) = 0;

	// 0 = ideal DACs, 1 = like in a real chip
	virtual void setDacLeakage ( double amount ) = 0;

	virtual void reset () noexcept = 0;

	// Call it when the tune's init routine is done
	virtual void startDeclick () noexcept = 0;

	// Up to the present moment, or the last whole step of the filter before it. When nobody calls it or writes to
	// the chip for longer than maxCyclesBetweenClocks, there are no samples for that time
	virtual void clock () noexcept = 0;

	static constexpr auto	maxCyclesBetweenClocks = 4000u;

	[[ nodiscard ]] virtual float getEnvelope ( int voice ) const noexcept = 0;

	// The last values written to them
	[[ nodiscard ]] std::span<const uint8_t, 32> getRegisters () const noexcept	{	return registers;	}

	[[ nodiscard ]] DigiCapture& getDigi () noexcept				{	return digi;	}
	[[ nodiscard ]] const DigiCapture& getDigi () const noexcept	{	return digi;	}

	[[ nodiscard ]] int getNumSamples () const noexcept				{	return numSamples;	}
	[[ nodiscard ]] const int16_t* getSamples () const noexcept		{	return samples.data ();	}
	[[ nodiscard ]] const int8_t* getDigiSamples () const noexcept	{	return digiSamples.data ();	}

	// Takes the first ones out of the buffer
	void removeSamples ( int count ) noexcept;
	void removeAllSamples () noexcept								{	numSamples = 0;	}

protected:
	explicit Chip ( EventScheduler& scheduler ) noexcept : eventScheduler ( scheduler )	{}

	// More than 50 ms at 96 kHz
	static constexpr auto	bufferSize = 5000;

	EventScheduler&	eventScheduler;

	std::array<uint8_t, 32>	registers = {};
	DigiCapture				digi;

	std::array<int16_t, bufferSize>	samples;
	std::array<int8_t, bufferSize>	digiSamples;
	int								numSamples = 0;
};
//-----------------------------------------------------------------------------

}
