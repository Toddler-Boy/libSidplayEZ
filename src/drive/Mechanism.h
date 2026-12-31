#pragma once
/*
* This file is part of libUltra64, based on VICE's simulation of the 1541's circuits
*
* Copyright 2026 Michael Hartmann
* Copyright Istvan Fabian, VICE Project
* Copyright Benjamin Rosseaux, VICE Project
* Copyright Andreas Boose, VICE Project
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

#include "../Event.h"
#include "../EventCallback.h"
#include "../EventScheduler.h"
#include "GcrDisk.h"

namespace libUltra64::c64 { class Cpu; }

namespace libUltra64::drive
{

/**
* The motor, the heads, and the electronics that make bytes out of the bits below them. It works with a clock of 16 MHz and
* is only as far as somebody has looked. The one thing that can't wait is the signal for a complete byte, the CPU gets
* it at its SO pin. That's why it looks ahead when the next one comes
*/
class Mechanism final
{
public:
	Mechanism ( EventScheduler& scheduler, c64::Cpu& cpu ) noexcept;

	void reset () noexcept;

	/**
	* The drive notices that somebody changes the disk, it takes a moment
	*
	* @param disk nullptr = no disk
	* @param isAtOnce for a drive that has just been turned on
	*/
	void setDisk ( GcrDisk* disk, bool isAtOnce ) noexcept;

	//
	// What VIA 2 is connected to. All of these are for the CPU's half of a cycle
	//

	// Port B: the head's motor in the lowest two bits, the disk's motor, the LED, and the speed zone in bits 5 and 6
	void setControl ( uint8_t value ) noexcept;
	void setWriteByte ( uint8_t value ) noexcept;
	void setByteReadyEnabled ( bool isEnabled ) noexcept;
	void setWriting ( bool isWriting ) noexcept;

	// Only the 1571 has these: a second head, and a CPU with 1 or 2 MHz
	void setSide ( int side ) noexcept;
	void setSpeed ( int megahertz ) noexcept;

	// A new byte is there since the last access to the VIA's ports
	[[ nodiscard ]] bool isByteReady () noexcept;
	[[ nodiscard ]] bool isOnFirstTrack () const noexcept	{	return halfTrack == 0;	}

	[[ nodiscard ]] uint8_t readByte () noexcept;
	[[ nodiscard ]] bool isSync () noexcept;
	[[ nodiscard ]] bool isWriteProtected () noexcept;

	//
	// For the user
	//
	[[ nodiscard ]] bool isMotorOn () const noexcept		{	return ( control & motorBit ) != 0;	}
	[[ nodiscard ]] bool isLedOn () const noexcept			{	return ( control & ledBit ) != 0;	}
	[[ nodiscard ]] int getHalfTrack () const noexcept		{	return halfTrack;	}
	[[ nodiscard ]] int getSide () const noexcept			{	return side;	}

private:
	static constexpr uint8_t	motorBit = 0x04;
	static constexpr uint8_t	ledBit = 0x08;

	// In a microsecond, that's a cycle of the CPU at 1 MHz
	static constexpr auto	ticksPerMicrosecond = 16;

	struct State final
	{
		event_clock_t	time = 0;			// in ticks

		uint32_t	position = 0;			// of the head on the track, in bits
		uint32_t	bitProgress = 0;		// how far the current one has passed

		// A 1 on the disk is a change of the magnetic field. Without one the amplifier finds some in the noise
		uint32_t	random = 0;
		int			ticksToNoise = 0;
		int			ticksSinceChange = 0;
		bool		field = false;
		bool		lastField = false;

		int			bitClock = 0;			// counts to 16, starts at the zone's number
		int			cellClock = 0;			// four per bit

		uint32_t	readBits = 0;			// the last 10
		uint8_t		writeBits = 0;
		int			numBits = 0;
		uint8_t		byte = 0;

		int			ticksToSignal = 0;		// the byte is complete, the signal needs a moment
	};

	EventScheduler&	eventScheduler;
	c64::Cpu&		cpu;

	GcrDisk*	disk = nullptr;
	int			halfTrack = 34;		// 0 is the outermost one, it starts at the directory
	int			side = 0;
	State		state;

	// The CPU's cycles and our ticks, the speed has changed at this place
	int				ticksPerCycle = ticksPerMicrosecond;
	event_clock_t	firstCycle = 0;
	event_clock_t	firstTick = 0;

	uint8_t	control = 0;
	uint8_t	writeByte = 0;
	bool	isByteReadyEnabled = true;
	bool	isWriting = false;
	bool	hasNewByte = false;

	// While somebody changes the disk, in cycles. First the old one leaves, then there's none, then the new one comes in
	event_clock_t	changeStart = 0;
	bool			isChanging = false;

	enum class Slot : uint8_t	{	passing, empty, ready	};
	[[ nodiscard ]] Slot getSlot () noexcept;

	// The next signal, and how it will look then
	State						nextState;
	EventCallback<Mechanism>	byteReadyEvent;
	void onByteReady () noexcept;

	[[ nodiscard ]] event_clock_t getCycle () const noexcept	{	return eventScheduler.getTime ( EVENT_CLOCK_PHI2 );	}

	[[ nodiscard ]] event_clock_t toTicks ( const event_clock_t cycle ) const noexcept	{	return firstTick + ( cycle - firstCycle ) * ticksPerCycle;	}

	// The first cycle that isn't earlier
	[[ nodiscard ]] event_clock_t toCycle ( const event_clock_t ticks ) const noexcept	{	return firstCycle + ( ticks - firstTick + ticksPerCycle - 1 ) / ticksPerCycle;	}

	/**
	* @param isLookingAhead nothing gets written, and it stops at the signal
	* @return it was there
	*/
	template <bool isLookingAhead>
	bool run ( State& s, event_clock_t until ) noexcept;

	void catchUp ( event_clock_t ticks ) noexcept;
	void lookAhead () noexcept;
	void step ( int coils ) noexcept;
	void moveTo ( int newSide, int newHalfTrack ) noexcept;

	[[ nodiscard ]] GcrDisk::Track& getTrack () const noexcept	{	return disk->getTrack ( side, halfTrack );	}

	[[ nodiscard ]] bool readBit ( State& s ) const noexcept;
	void writeBit ( State& s, bool bit ) noexcept;
};
//-----------------------------------------------------------------------------

}
