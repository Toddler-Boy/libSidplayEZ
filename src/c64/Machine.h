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
#include <vector>

#include "../EventScheduler.h"
#include "cia/Cia.h"
#include "cpu/Cpu.h"
#include "Controls.h"
#include "IoArea.h"
#include "Mmu.h"
#include "VideoChip.h"

namespace libUltra64::sid { class Chip; }
namespace libUltra64::fm { class SoundExpander; }

namespace libUltra64::c64
{

// The C64 itself, everything but the chips for the picture and the sound. Those get plugged in
class Machine final
{
public:
	enum class Model : uint8_t
	{
		palB,
		ntscM,
		oldNtscM,
		palN,		// Drean
		palM,		// Brazil
	};

	Machine () noexcept;

	void setModel ( Model model ) noexcept;
	void setCiaModel ( CiaModel model ) noexcept;

	// Sets the CIAs' clocks to a random time at every reset, zero = always the same
	void setTodPowerOnSeed ( uint32_t seed ) noexcept;

	// Has to be there before the first reset
	void setVideoChip ( VideoChip& chip ) noexcept;

	// The first SID is all over its area, the others only take the 32 bytes at their address
	void addSid ( sid::Chip& chip, uint16_t address );
	void setSoundExpander ( fm::SoundExpander& expander ) noexcept;
	void removeSoundChips () noexcept;

	// All but the CPU, that one starts with resetCpu ()
	void reset () noexcept;
	void resetCpu () noexcept											{	cpu.reset ();	}

	sidinline void run ( const unsigned cycles ) noexcept				{	eventScheduler.run ( cycles );	}

	[[ nodiscard ]] EventScheduler& getScheduler () noexcept			{	return eventScheduler;	}
	[[ nodiscard ]] Mmu& getMemory () noexcept							{	return mmu;				}
	[[ nodiscard ]] Bank& getOpenBus () noexcept						{	return openBus;			}

	[[ nodiscard ]] double getClockFrequency () const noexcept			{	return clockFrequency;	}
	[[ nodiscard ]] uint32_t getTimeMs () const noexcept				{	return uint32_t ( eventScheduler.getTime ( EVENT_CLOCK_PHI1 ) * 1000 / clockFrequency );	}

	//
	// The keyboard and the joysticks, see Controls
	//
	void setKey ( Key key, bool isPressed ) noexcept;
	void setJoystick ( int port, uint8_t pressed ) noexcept;
	void pressRestore () noexcept										{	triggerNmi ();	}

	// An illegal opcode has halted the CPU
	[[ nodiscard ]] bool isJammed () const noexcept						{	return cpu.isJammed ();	}

	// From the interrupt's start until it was acknowledged
	[[ nodiscard ]] uint16_t getLastIrqCycles () const noexcept			{	return lastIrqCycles;	}

	//
	// What the chips signal
	//
	void setIrq ( bool state ) noexcept;
	void triggerNmi () noexcept											{	cpu.triggerNmi ();	}
	void setBusAvailable ( bool state ) noexcept;
	void setLightpen ( bool isHigh ) noexcept;
	void setVideoBank ( uint16_t address ) noexcept						{	videoChip->setMemoryBank ( address );	}

	[[ nodiscard ]] const Controls& getControls () const noexcept		{	return controls;	}

private:
	EventScheduler	eventScheduler;

	Cia		cia1;
	Cia		cia2;

	IoArea		ioArea;
	Mmu			mmu;
	ColorRam	colorRam;
	OpenBus		openBus;
	Cpu			cpu;
	Controls	controls;

	VideoChip*			videoChip = nullptr;
	VideoChip::Model	videoModel = VideoChip::Model::mos6569;

	std::vector<sid::Chip*>	sids;
	std::array<std::unique_ptr<SidPage>, 16>	sidPages;
	fm::SoundExpander*	soundExpander = nullptr;

	double	clockFrequency;

	int		numIrqs = 0;	// sources that ask for one
	bool	isBusAvailable = true;

	uint16_t		lastIrqCycles = 0;
	event_clock_t	irqStart = 0;

	void connectBanks () noexcept;
};
//-----------------------------------------------------------------------------

}
