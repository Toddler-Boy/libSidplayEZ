#pragma once
/*
* This file is part of libUltra64, based on VICE
*
* Copyright 2026 Michael Hartmann
* Copyright Andre Fachat, VICE Project
* Copyright Andreas Boose, VICE Project
* Copyright Olaf Seibert, VICE Project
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

namespace libUltra64::drive
{

// The 6522: two ports, two timers and a shift register. There are two of them in a disk drive
class Via final
{
public:
	// What its pins are connected to
	class Connection
	{
	public:
		// The levels at the inputs, what it says for the outputs doesn't matter
		[[ nodiscard ]] virtual uint8_t readPortA () noexcept = 0;
		[[ nodiscard ]] virtual uint8_t readPortB () noexcept = 0;

		// Inputs are high
		virtual void writePortA ( uint8_t pins ) noexcept = 0;
		virtual void writePortB ( uint8_t pins ) noexcept = 0;

		virtual void setCa2 ( bool isHigh ) noexcept = 0;
		virtual void setCb2 ( bool isHigh ) noexcept = 0;

		/**
		* @param cyclesAgo when it really happened
		*/
		virtual void setIrq ( bool isActive, int cyclesAgo ) noexcept = 0;

	protected:
		~Connection () = default;
	};

	Via ( EventScheduler& scheduler, Connection& connection ) noexcept;

	void reset () noexcept;

	[[ nodiscard ]] uint8_t read ( uint16_t address ) noexcept;
	void write ( uint16_t address, uint8_t value ) noexcept;

	// The CA1 pin has changed
	void setCa1 ( bool isHigh ) noexcept;

private:
	enum Register : uint8_t
	{
		portB,
		portA,
		directionB,
		directionA,
		timer1Low,
		timer1High,
		timer1LatchLow,
		timer1LatchHigh,
		timer2Low,
		timer2High,
		shifter,
		auxControl,
		peripheralControl,
		interruptFlags,
		interruptEnable,
		portAWithoutHandshake,
	};

	enum Interrupt : uint8_t
	{
		irqCa2 = 0x01,
		irqCa1 = 0x02,
		irqShifter = 0x04,
		irqCb2 = 0x08,
		irqCb1 = 0x10,
		irqTimer2 = 0x20,
		irqTimer1 = 0x40,
	};

	EventScheduler&	eventScheduler;
	Connection&		connection;

	uint8_t	outputB = 0;
	uint8_t	outputA = 0;
	uint8_t	ddrB = 0;
	uint8_t	ddrA = 0;
	uint8_t	shiftRegister = 0;
	uint8_t	acr = 0;
	uint8_t	pcr = 0;
	uint8_t	flags = 0;
	uint8_t	enabled = 0;

	bool	isIrqActive = false;
	bool	ca2 = true;
	bool	cb2 = true;

	//
	// The timers aren't counted, their values come from the times when they're at certain points. All times are in
	// cycles, and what happens in a cycle comes after the CPU's access in it
	//
	uint16_t		latch1 = 0xFFFF;
	event_clock_t	reload1 = 0;		// it's back at the latch's value
	event_clock_t	zero1 = 0;
	bool			timer1Pin = true;	// PB7

	uint8_t			latch2 = 0xFF;		// only the low byte
	uint8_t			counter2Low = 0xFF;
	uint8_t			counter2High = 0xFF;
	event_clock_t	zero2 = 0;			// of the low byte
	bool			isHighSeparate = false;		// the high byte doesn't come from the time
	bool			canTimer2Interrupt = false;

	// Two steps for each bit
	static constexpr auto	shiftDone = 16;
	int		shiftStep = shiftDone;

	EventCallback<Via>	zero1Event;
	EventCallback<Via>	zero2Event;
	EventCallback<Via>	underflow2Event;
	EventCallback<Via>	shift2Event;
	EventCallback<Via>	shiftEvent;

	void onZero1 () noexcept;
	void onZero2 () noexcept;
	void onUnderflow2 () noexcept;
	void onShift () noexcept;

	[[ nodiscard ]] event_clock_t getClock () const noexcept;
	void scheduleAt ( Event& event, event_clock_t time ) noexcept;

	void updateIrq ( event_clock_t time ) noexcept;
	void setFlags ( int mask, event_clock_t time ) noexcept;
	void clearFlags ( int mask ) noexcept;

	[[ nodiscard ]] uint16_t getTimer1 ( event_clock_t time ) const noexcept;
	[[ nodiscard ]] uint16_t getTimer2 ( event_clock_t time ) const noexcept;
	void setLatch1 ( uint16_t value ) noexcept;
	void startLow2 ( event_clock_t time ) noexcept;

	[[ nodiscard ]] int getShiftMode () const noexcept		{	return acr >> 2 & 7;	}
	void startShifting () noexcept;
	void shift () noexcept;

	void setCa2 ( bool isHigh ) noexcept;
	void setCb2 ( bool isHigh ) noexcept;
	void setCb2FromControl () noexcept;
	void accessPortA () noexcept;
	void updatePortB () noexcept;
	void writeAuxControl ( uint8_t value ) noexcept;
};
//-----------------------------------------------------------------------------

}
