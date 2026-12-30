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
#include "../Controls.h"
#include "CiaModel.h"
#include "InterruptSource.h"
#include "SerialPort.h"
#include "Timer.h"
#include "Tod.h"

namespace libUltra64::c64
{

class Machine;

/**
* Based on VICE, the serial port on Denise. The first CIA is at $DC00 and makes IRQs, the second
* one at $DD00 and makes NMIs
*/
class Cia final : public Bank
{
public:
	Cia ( Machine& machine, EventScheduler& scheduler, bool isFirst ) noexcept;

	void setModel ( CiaModel model ) noexcept;
	void reset () noexcept;

	// Cycles from one tick of the power line to the next, the clock counts them
	void setPowerLineCycles ( const unsigned cycles ) noexcept	{	tod.setPeriod ( cycles );	}

	void setTodPowerOnSeed ( const uint32_t seed ) noexcept		{	tod.setPowerOnSeed ( seed );	}

	// A key or a joystick has been pressed or released
	void controlsChanged () noexcept;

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

	Machine&		machine;
	EventScheduler&	eventScheduler;
	const bool		isFirst;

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

	// Something's pressed on the keyboard or the joysticks, only ever on the first CIA
	bool			hasControls = false;

	// The levels that the CIA puts on the ports' lines, and with the keyboard and the joysticks on them
	[[ nodiscard ]] uint8_t getPortA () const noexcept	{	return uint8_t ( regs[ PRA ] | ~regs[ DDRA ] );	}
	[[ nodiscard ]] uint8_t getPortB () const noexcept;
	[[ nodiscard ]] sidnoinline Controls::Ports readControls () const noexcept;

	void updateLightpen () noexcept;
	[[ nodiscard ]] uint8_t read ( uint8_t reg ) noexcept;
	void write ( uint8_t reg, uint8_t value ) noexcept;
};
//-----------------------------------------------------------------------------

}
