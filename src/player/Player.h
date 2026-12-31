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
#include <string>
#include <vector>

#include "../c64/Machine.h"
#include "../c64/vic/FastVic.h"
#include "../fm/SoundExpander.h"
#include "../Mixer.h"
#include "../sid/Chip.h"
#include "TuneResolver.h"

namespace libUltra64::player
{

// Plays a tune on a C64 with all the chips it wants. One for every tune, they're cheap to make
class Player final
{
public:
	Player ();

	//
	// Before loading
	//
	void setSharedConfig ( std::shared_ptr<const profiles::SharedConfig> config )	{	resolver.setSharedConfig ( std::move ( config ) );	}
	[[ nodiscard ]] const std::shared_ptr<const profiles::SharedConfig>& getSharedConfig () const	{	return resolver.getSharedConfig ();	}

	// 8, 8 and 4 kB, nullptr = none. The most tunes don't need any
	void setRoms ( const void* kernal, const void* basic, const void* characters );

	// 11,025 to 48,000 Hz
	void setSampleRate ( const int newRate ) noexcept			{	sampleRate = newRate;	}

	// Starts the C64's clocks at a random time, 0 = always the same
	void setTodPowerOnSeed ( const uint32_t seed ) noexcept		{	machine.setTodPowerOnSeed ( seed );	}

	//
	// Loading
	//

	// The second one is for files that are somewhere else, e.g. in an archive
	[[ nodiscard ]] tune::Error load ( const std::string& filename );
	[[ nodiscard ]] tune::Error load ( const std::string& filename, std::vector<uint8_t> file );

	/**
	* Runs the tune's init routine
	*
	* @param song counted from 1, 0 = the start song
	* @param hasFilter false makes tunes that don't use it a lot faster
	*/
	[[ nodiscard ]] tune::Error selectSong ( unsigned song = 0, bool hasFilter = true );

	[[ nodiscard ]] bool isReady () const noexcept				{	return ready;	}

	// Complete once a song is selected
	[[ nodiscard ]] const tune::Info& getInfo () const noexcept	{	return resolver.getInfo ();		}
	[[ nodiscard ]] const tune::Tune& getTune () const noexcept	{	return resolver.getTune ();		}

	// The ones the tune starts with
	[[ nodiscard ]] const sid::Settings& getChipSettings () const noexcept	{	return resolver.getChipSettings ();	}

	[[ nodiscard ]] int getNumChips () const noexcept			{	return int ( chips.size () );	}

	//
	// Playing
	//

	/**
	* @param right empty for mono
	* @param digis one for each chip, or empty for none at all
	* @return the number of samples, it's less than asked for when the CPU is jammed
	*/
	uint32_t render ( std::span<float> left, std::span<float> right, std::span<const std::span<int8_t>> digis );

	// An illegal opcode has halted the CPU, selectSong () can already run into one
	[[ nodiscard ]] bool isJammed () const noexcept				{	return machine.isJammed ();	}

	[[ nodiscard ]] uint32_t getTimeMs () const noexcept		{	return machine.getTimeMs () - startTime;	}

	// The last ones written, the envelopes are in the last three from $1D on
	using Registers = std::array<uint8_t, 32>;
	[[ nodiscard ]] Registers getRegisters ( int chip ) const noexcept;

	// All silent if the tune has no FM chip
	[[ nodiscard ]] fm::Voices getFmVoices () const noexcept;

	// What the last IRQ would cost a game: a jsr and the play routine
	[[ nodiscard ]] uint16_t getIrqCycles () const noexcept;

	//
	// All of these can change while playing
	//
	void setChipSettings ( const sid::Settings& settings );
	void setDacLeakage ( double amount );

	void setDigiMode ( sid::DigiMode mode ) noexcept;
	void setDigiSmoothing ( bool isOn ) noexcept;

	// To find out how a tune plays its digis
	void setDigiScanMode ( sid::DigiMode mode ) noexcept;
	[[ nodiscard ]] const sid::DigiCapture::WriteRates& getDigiWriteRates ( const int chip ) const noexcept	{	return chips[ size_t ( chip ) ]->getDigi ().getWriteRates ();	}

private:
	TuneResolver	resolver;
	c64::Machine	machine;
	c64::FastVic	vic;
	Mixer			mixer;

	std::vector<std::unique_ptr<sid::Chip>>	chips;
	std::unique_ptr<fm::SoundExpander>		soundExpander;

	int			sampleRate = 44'100;
	bool		hasKernal = false;
	bool		ready = false;

	uint32_t	startTime = 0;
	uint16_t	irqOverhead = 0;	// the driver's share of an IRQ

	void createChips ( bool hasFilter );
	[[ nodiscard ]] tune::Error start ();
	void runEvents ( unsigned count );
};
//-----------------------------------------------------------------------------

}
