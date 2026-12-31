#pragma once
/*
* This file is part of libUltra64, based on VICE
*
* Copyright 2026 Michael Hartmann
* Copyright Andreas Boose, VICE Project
* Copyright Ettore Perazzoli, VICE Project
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
#include <memory>
#include <span>
#include <vector>

#include "../c64/cpu/Cpu.h"
#include "../c64/cpu/CpuMemory.h"
#include "../c64/SerialDevice.h"
#include "../EventCallback.h"
#include "../EventScheduler.h"
#include "Disk.h"

namespace libUltra64::drive
{

// A disk drive, a computer of its own with a 6502. It needs a SerialBus
class Drive
{
public:
	enum class Model : uint8_t
	{
		cbm1541,
		cbm1571,
		cbm1581,
	};

	struct Status final
	{
		bool	isMotorOn = false;
		float	track = 0.0f;		// they start at 1, there are also ones in between

		// The time, and for how much of it the LED has been on. It can be too short to see it in between
		event_clock_t	ticks = 0;
		event_clock_t	ledTicks = 0;

		bool	isError = false;	// it's blinking because of one, not because the drive is busy
	};

	// Hears every step of the head, while the drive runs
	class HeadListener
	{
	public:
		/**
		* @param ticks when it happens
		* @param isInwards to a higher track
		* @param hasHitStop it wants to go further than it can
		* @param depth where it is, 0 = on the outermost track, 1 = on the innermost one with data
		*/
		virtual void headMoved ( event_clock_t ticks, bool isInwards, bool hasHitStop, float depth ) noexcept = 0;

	protected:
		~HeadListener () = default;
	};

	using Lines = c64::SerialDevice::Lines;

	// All drives count the time in the cycles of the fastest one
	static constexpr auto	ticksPerSecond = 2'000'000;

	// The other end of the cable
	class Bus
	{
	public:
		// The levels at that time, with everybody who's connected
		[[ nodiscard ]] virtual Lines getLinesAt ( event_clock_t ticks ) noexcept = 0;

	protected:
		~Bus () = default;
	};

	/**
	* @param rom all of it, the drive makes a copy
	* @return nullptr = the ROM has the wrong size
	*/
	[[ nodiscard ]] static std::unique_ptr<Drive> create ( Model model, std::span<const uint8_t> rom );

	// Can it read this kind of disk?
	[[ nodiscard ]] static bool fits ( Model model, Disk::Kind kind ) noexcept;

	virtual ~Drive () = default;

	[[ nodiscard ]] Model getModel () const noexcept	{	return model;	}

	/**
	* @param newDisk nullptr = only takes the old one out. It has to fit
	* @return the old one, nullptr = there was none
	*/
	std::unique_ptr<Disk> changeDisk ( std::unique_ptr<Disk> newDisk ) noexcept;
	[[ nodiscard ]] Disk* getDisk () const noexcept		{	return disk.get ();	}

	[[ nodiscard ]] Status getStatus () const noexcept;

	/**
	* @param newListener nullptr = nobody
	*/
	void setHeadListener ( HeadListener* newListener ) noexcept	{	headListener = newListener;	}

	//
	// For the bus
	//

	/**
	* @param number the address on the bus, 8 to 11. It takes a reset until the drive knows it
	*/
	void connect ( Bus& newBus, int newNumber ) noexcept	{	bus = &newBus;	number = newNumber;	}

	/**
	* @param ticks when that happens
	* @param isAttentionHigh the line at that time
	*/
	void reset ( event_clock_t ticks, bool isAttentionHigh ) noexcept;

	// Does nothing when it's already there, or on its way
	void runUntil ( event_clock_t ticks ) noexcept;

	// The C64 has changed the line, all drives have to be at that time
	void setAttention ( bool isHigh ) noexcept;

	// What the drive does to the lines, at a time that can be before now. The first one for as long as nobody has forgotten it
	[[ nodiscard ]] Lines getLinesAt ( event_clock_t ticks ) const noexcept;
	void forgetOldLines () noexcept;

protected:
	// For a CIA's clock, at 1 MHz
	static constexpr auto	powerLineCycles = 20'000u;

	const Model					model;
	const std::vector<uint8_t>	rom;
	int							number = 8;

	EventScheduler	eventScheduler;
	c64::Cpu		cpu;

	Drive ( Model model, c64::CpuMemory& memory, std::span<const uint8_t> rom );

	// Everything but the CPU
	virtual void resetChips () noexcept = 0;

	/**
	* @param isAtOnce the drive has just been turned on
	*/
	virtual void diskChanged ( Disk* newDisk, bool isAtOnce ) noexcept = 0;

	virtual void attentionChanged ( bool isHigh ) noexcept = 0;

	[[ nodiscard ]] virtual bool isMotorOn () const noexcept = 0;
	[[ nodiscard ]] virtual float getTrack () const noexcept = 0;

	// The ROM has one that nobody has asked for yet. Only right while no other program runs in the drive
	[[ nodiscard ]] virtual bool hasError () const noexcept = 0;

	// How the port pulls the lines down
	[[ nodiscard ]] virtual Lines toLines ( uint8_t pins ) const noexcept = 0;

	[[ nodiscard ]] bool isAttentionHigh () const noexcept	{	return isAttention;	}
	void setBusPins ( uint8_t pins ) noexcept;

	/**
	* @param isBlinking the ROM does that because of an error
	*/
	void setLed ( bool isOn, bool isBlinking ) noexcept;

	void reportHead ( event_clock_t cycle, bool isInwards, bool hasHitStop, float depth ) noexcept;

	// The levels in this cycle, with everybody else
	[[ nodiscard ]] Lines getBusLines () noexcept	{	return bus->getLinesAt ( toTicks ( eventScheduler.getTime ( EVENT_CLOCK_PHI2 ) ) );	}

	/**
	* @param cyclesAgo when it really happened
	*/
	void setIrq ( bool isActive, int cyclesAgo ) noexcept;

	// 1 or 2 MHz, from the next cycle on
	void setSpeed ( int megahertz ) noexcept;

private:
	Bus*					bus = nullptr;
	std::unique_ptr<Disk>	disk;
	HeadListener*			headListener = nullptr;

	// The CPU looks at the event after its own, so there always has to be one
	EventCallback<Drive>	idleEvent { *this, &Drive::idle };
	void idle () noexcept;

	int		numIrqs = 0;
	bool	isAttention = true;

	// The port with the bus, and since when it's like that
	struct BusPins final
	{
		event_clock_t	ticks = 0;
		uint8_t			pins = 0xFF;
	};

	std::vector<BusPins>	busPins;

	// The speed has changed at this place
	int				ticksPerCycle = 2;
	event_clock_t	firstCycle = 0;
	event_clock_t	firstTicks = 0;

	event_clock_t	startTicks = 0;
	event_clock_t	endTicks = 0;		// of what it has done, or is doing right now

	bool			isLedOn = false;
	bool			isLedBlinking = false;	// when it went on the last time
	event_clock_t	ledStart = 0;		// since then
	event_clock_t	ledTicks = 0;		// all the times before

	// When a port changes its pins, from the next cycle on
	[[ nodiscard ]] event_clock_t getPortTicks () const noexcept;

	[[ nodiscard ]] event_clock_t toTicks ( const event_clock_t cycle ) const noexcept	{	return firstTicks + ( cycle - firstCycle ) * ticksPerCycle;	}
	[[ nodiscard ]] event_clock_t toCycle ( const event_clock_t ticks ) const noexcept	{	return firstCycle + ( ticks - firstTicks ) / ticksPerCycle;	}
};
//-----------------------------------------------------------------------------

}
