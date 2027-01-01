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
#include <optional>
#include <vector>

#include "../EventScheduler.h"
#include "cia/Cia.h"
#include "cpu/Cpu.h"
#include "Controls.h"
#include "expansion/RamExpansion.h"
#include "IoArea.h"
#include "Mmu.h"
#include "SerialDevice.h"
#include "TapeDevice.h"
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

	// The later one, it has the newer CIAs
	[[ nodiscard ]] bool isC64C () const noexcept						{	return ciaModel == CiaModel::mos8521;	}

	// Sets the CIAs' clocks to a random time at every reset, zero = always the same
	void setTodPowerOnSeed ( uint32_t seed ) noexcept;

	// Has to be there before the first reset
	void setVideoChip ( VideoChip& chip ) noexcept;

	// The first SID is all over its area, the others only take the 32 bytes at their address
	void addSid ( sid::Chip& chip, uint16_t address );
	void setSoundExpander ( fm::SoundExpander& expander ) noexcept;
	void removeSoundChips () noexcept;

	// nullptr = pulls it out. Only while the machine is off, and before the sound chips are in
	void setCartridge ( Cartridge* cartridge ) noexcept;

	// Next to the cartridge, the same applies
	void setRamExpansion ( RamExpansion* expansion ) noexcept;

	// The disk drive, nullptr = nothing is connected. Only while the machine is off
	void setSerialDevice ( SerialDevice* device ) noexcept;

	// The tape recorder, nullptr = nothing is connected
	void setTapeDevice ( TapeDevice* device ) noexcept;

	// All but the CPU, that one starts with resetCpu ()
	void reset () noexcept;
	void resetCpu () noexcept											{	cpu.reset ();	}

	void run ( unsigned cycles ) noexcept;

	[[ nodiscard ]] EventScheduler& getScheduler () noexcept			{	return eventScheduler;	}
	[[ nodiscard ]] Mmu& getMemory () noexcept							{	return mmu;				}
	[[ nodiscard ]] const Mmu& getMemory () const noexcept				{	return mmu;				}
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
	[[ nodiscard ]] bool isIrqActive () const noexcept					{	return numIrqs > 0;	}
	void triggerNmi () noexcept											{	cpu.triggerNmi ();	}

	/**
	* @param isLate the video chip pulls the line so late in this cycle that a RAM expansion doesn't notice it yet
	*/
	void setBusAvailable ( bool state, bool isLate = false ) noexcept;

	// A RAM expansion wants the bus for itself, but the video chip still comes first
	void setDma ( bool isActive ) noexcept;

	// It will, from the next cycle on. At 2 MHz the CPU could still do something before that
	void announceDma () noexcept										{	cpu.setDma ( true );	}

	// How many cycles ago has the video chip asked for the bus? Negative = it doesn't want it, and at 2 MHz it never does
	[[ nodiscard ]] int getBusTakenAge () const noexcept				{	return isBusAvailable || cpu.isFast () ? -1 : int ( eventScheduler.getTime ( EVENT_CLOCK_PHI2 ) - busTakenCycle );	}
	[[ nodiscard ]] bool isBusTakenLate () const noexcept				{	return isBusLate;	}

	void setLightpen ( bool isHigh ) noexcept;
	void setVideoBank ( uint16_t address, bool isByDirection ) noexcept	{	videoChip->setMemoryBank ( address, isByDirection );	}

	// Port A of the second CIA: 1 in bits 3 to 5 pulls down attention, clock and data. The last two come back in bits 6 and 7
	void writeSerialPort ( uint8_t pins ) noexcept;
	[[ nodiscard ]] uint8_t readSerialPort ( uint8_t pins ) noexcept;

	/**
	* The tape's signal goes low
	*
	* @return the C64 has looked at the one before
	*/
	bool pulseTape () noexcept;

	[[ nodiscard ]] const Controls& getControls () const noexcept		{	return controls;	}
	[[ nodiscard ]] const ColorRam& getColorRam () const noexcept		{	return colorRam;	}

	[[ nodiscard ]] uint16_t getProgramCounter () const noexcept		{	return cpu.getProgramCounter ();	}

	// The byte the CPU wants to read next, but always from the RAM
	[[ nodiscard ]] uint8_t getNextOpcode () const noexcept				{	return mmu.readRam ( cpu.getProgramCounter () );	}

	//
	// A C128's video chip selects the speed of the CPU, and sees what's on its bus
	//
	void setFastCpu ( bool isFast, unsigned cyclesSinceRefresh, unsigned cyclesPerLine ) noexcept;
	[[ nodiscard ]] uint8_t getCpuByte () const noexcept				{	return cpu.getBusByte ();	}

	// How many cycles it was fast since the last reset
	[[ nodiscard ]] event_clock_t getFastCycles () const noexcept		{	return fastCycles + ( cpu.isFast () ? eventScheduler.getTime ( EVENT_CLOCK_PHI1 ) - fastStart : 0 );	}

	// At 2 MHz, nothing = the CPU didn't have the bus
	[[ nodiscard ]] std::optional<uint8_t> getFastCpuByte ( const event_clock_t cycle, const event_phase_t phase ) const noexcept	{	return cpu.getFastByte ( cycle * 2 + phase );	}

private:
	// The first CIA has the keyboard and the joysticks and makes IRQs. Its port B is also the light pen
	class ControlsConnection final : public Cia::Connection
	{
	public:
		explicit ControlsConnection ( Machine& _machine ) noexcept : machine ( _machine )	{}

		[[ nodiscard ]] Ports readPorts ( Ports outputs ) noexcept override;
		void writePortA ( Ports outputs, bool isByDirection ) noexcept override;
		void writePortB ( const Ports outputs ) noexcept override		{	updateLightpen ( outputs );	}
		void setIrq ( const bool isActive ) noexcept override			{	machine.setIrq ( isActive );	}

		void updateLightpen ( Ports outputs ) noexcept;

	private:
		Machine&	machine;
	};

	// The second one selects the memory for the video chip, has the serial bus and makes NMIs
	class SystemConnection final : public Cia::Connection
	{
	public:
		explicit SystemConnection ( Machine& _machine ) noexcept : machine ( _machine )	{}

		[[ nodiscard ]] Ports readPorts ( const Ports outputs ) noexcept override	{	return { machine.readSerialPort ( outputs.a ), outputs.b };	}
		void writePortA ( Ports outputs, bool isByDirection ) noexcept override;
		void writePortB ( Ports ) noexcept override						{}
		void setIrq ( bool isActive ) noexcept override;

	private:
		Machine&	machine;
	};

	// $DE00 and $DF00 with a RAM expansion
	class ExpansionPage final : public Bank
	{
	public:
		RamExpansion*	expansion = nullptr;
		Cartridge*		cartridge = nullptr;
		Bank*			openBus = nullptr;

		void poke ( uint16_t address, uint8_t value ) noexcept override;
		[[ nodiscard ]] uint8_t peek ( uint16_t address ) noexcept override;
	};

	EventScheduler	eventScheduler;

	ControlsConnection	controlsConnection { *this };
	SystemConnection	systemConnection { *this };

	Cia		cia1 { eventScheduler, controlsConnection };
	Cia		cia2 { eventScheduler, systemConnection };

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
	Cartridge*			cartridge = nullptr;
	RamExpansion*		ramExpansion = nullptr;
	ExpansionPage		expansionPage;
	SerialDevice*		serialDevice = nullptr;
	TapeDevice*			tapeDevice = nullptr;

	double	clockFrequency;

	CiaModel	ciaModel = CiaModel::mos6526;

	int		numIrqs = 0;	// sources that ask for one
	bool	isBusAvailable = true;
	bool	isDmaActive = false;

	event_clock_t	busTakenCycle = 0;
	bool			isBusLate = false;

	uint16_t		lastIrqCycles = 0;
	event_clock_t	irqStart = 0;

	// Without the time since the last start
	event_clock_t	fastCycles = 0;
	event_clock_t	fastStart = 0;

	void connectBanks () noexcept;
	void connectExpansionPort () noexcept;
};
//-----------------------------------------------------------------------------

}
