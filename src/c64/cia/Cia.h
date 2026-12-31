#pragma once
/*
* This file is part of libUltra64, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2021 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2009-2014 VICE Project
* Copyright 2007-2010 Antti Lankila
* Copyright 2001-2004 Simon White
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

#include "../../EventCallback.h"
#include "../../EventScheduler.h"
#include "../Bank.h"
#include "CiaModel.h"
#include "InterruptSource.h"
#include "SerialPort.h"
#include "Timer.h"
#include "Tod.h"

namespace libUltra64::c64
{

/**
* The 6526: two ports, two timers, a clock and a serial port. Based on VICE, the serial port on Denise
*/
class Cia final : public Bank
{
public:
	// What its pins are connected to
	class Connection
	{
	public:
		// The levels of the lines
		struct Ports final
		{
			uint8_t	a;
			uint8_t	b;
		};

		// What it reads while it puts these levels on the lines. Its inputs are high in there
		[[ nodiscard ]] virtual Ports readPorts ( Ports outputs ) noexcept = 0;

		/**
		* @param isByDirection it has changed the direction and not the value
		*/
		virtual void writePortA ( Ports outputs, bool isByDirection ) noexcept = 0;
		virtual void writePortB ( Ports outputs ) noexcept = 0;

		virtual void setIrq ( bool isActive ) noexcept = 0;

	protected:
		~Connection () = default;
	};

	Cia ( EventScheduler& scheduler, Connection& connection ) noexcept;

	void setModel ( CiaModel model ) noexcept;
	void reset () noexcept;

	// Cycles from one tick of the power line to the next, the clock counts them
	void setPowerLineCycles ( const unsigned cycles ) noexcept	{	tod.setPeriod ( cycles );	}

	void setTodPowerOnSeed ( const uint32_t seed ) noexcept		{	tod.setPowerOnSeed ( seed );	}

	// The FLAG pin has gone low
	void setFlag () noexcept	{	interruptSource.trigger ( InterruptSource::flag );	}

	// Nobody has read the register since the last one
	[[ nodiscard ]] bool isFlagSet () const noexcept	{	return interruptSource.isSet ( InterruptSource::flag );	}

	// The levels it puts on the lines
	[[ nodiscard ]] Connection::Ports getOutputs () const noexcept	{	return { getPortA (), getPortB () };	}

	void poke ( uint16_t address, uint8_t value ) noexcept override;
	[[ nodiscard ]] uint8_t peek ( uint16_t address ) noexcept override;

	// The timer's last value after a write to it, 0 = none so far
	[[ nodiscard ]] uint16_t getWrittenTimerA () const noexcept	{	return writtenTimerA;	}

private:
	friend class InterruptSource;
	friend class SerialPort;
	friend class Timer;
	friend class Tod;

	enum Register : uint8_t
	{
		PRA,		// ports
		PRB,
		DDRA,
		DDRB,
		TAL,		// timers
		TAH,
		TBL,
		TBH,
		TOD_TEN,	// clock
		TOD_SEC,
		TOD_MIN,
		TOD_HR,
		SDR,		// serial port
		ICR,		// interrupts
		CRA,		// control
		CRB
	};

	EventScheduler&	eventScheduler;
	Connection&		connection;

	std::array<uint8_t, 0x10>	regs;

	Timer			timerA;
	Timer			timerB;
	InterruptSource	interruptSource;
	Tod				tod;
	SerialPort		serialPort;

	uint16_t		writtenTimerA = 0;

	/**
	* Timer A counts timer B in PHI2: events in the same phase have no order, and B has to run
	* once before its value changes
	*/
	EventCallback<Cia>	countTimerBEvent;
	void countTimerB () noexcept	{	timerB.count ();	}

	// What the parts report
	void interrupt ( bool state ) noexcept;
	void timerUnderflow ( Timer::Name timer ) noexcept;
	void todAlarm () noexcept;
	void serialPortDone () noexcept;

	[[ nodiscard ]] uint8_t getPortA () const noexcept	{	return uint8_t ( regs[ PRA ] | ~regs[ DDRA ] );	}
	[[ nodiscard ]] uint8_t getPortB () const noexcept;

	[[ nodiscard ]] uint8_t read ( uint8_t reg ) noexcept;
	void write ( uint8_t reg, uint8_t value ) noexcept;
};
//-----------------------------------------------------------------------------

}
