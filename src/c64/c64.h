#pragma once
/*
* This file is part of libsidplayfp, a SID player engine.
*
* Copyright 2011-2023 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2000 Simon White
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

#include <unordered_map>

#include "Banks/IOBank.h"
#include "Banks/ColorRAMBank.h"
#include "Banks/DisconnectedBusBank.h"
#include "Banks/SidBank.h"
#include "Banks/ExtraSidBank.h"

#include "../EventScheduler.h"
#include "../fm/SoundExpander.h"

#include "c64env.h"
#include "c64cpu.h"
#include "c64cia.h"
#include "c64vic.h"
#include "mmu.h"

#include "CPU/mos6510.h"

namespace libsidplayfp
{

class sidemu;
class sidmemory;

/**
	* Commodore 64 emulation core.
	*
	* It consists of the following chips:
	* - CPU 6510
	* - VIC-II 6567/6569/6572/6573
	* - CIA 6526/8521
	* - SID 6581/8580
	* - PLA 7700/82S100
	* - Color RAM 2114
	* - System RAM 4164-20/50464-150
	* - Character ROM 2332
	* - Basic ROM 2364
	* - Kernal ROM 2364
	*/
class c64 final : private c64env
{
public:
	using model_t = enum
	{
		PAL_B = 0     ///< PAL C64
		, NTSC_M       ///< NTSC C64
		, OLD_NTSC_M   ///< Old NTSC C64
		, PAL_N        ///< C64 Drean
		, PAL_M        ///< C64 Brasil
	};

	using cia_model_t = enum
	{
		OLD = 0     ///< Old CIA
		, NEW        ///< New CIA
		, OLD_4485   ///< Old CIA, special batch labeled 4485
	};

private:
	using sidBankMap_t = std::unordered_map<int, ExtraSidBank*>;

	/// System clock frequency
	double cpuFrequency;

	/// Number of sources asserting IRQ
	int irqCount;

	/// BA state
	bool oldBAState;

	/// System event context
	EventScheduler eventScheduler;

	/// CIA1
	c64cia1 cia1;

	/// CIA2
	c64cia2 cia2;

	/// VIC II
	c64vic vic;

	/// Color RAM
	ColorRAMBank colorRAMBank;

	/// SID
	SidBank sidBank;

	/// Extra SIDs
	sidBankMap_t extraSidBanks;

	/// FM cartridge in I/O Area #2, if the tune wants one
	SoundExpander* soundExpander = nullptr;

	/// I/O Area #1 and #2
	DisconnectedBusBank disconnectedBusBank;

	/// I/O Area
	IOBank ioBank;

	/// MMU chip
	MMU mmu;

	/// CPUBus
	c64cpubus cpubus;

	/// CPU
	MOS6510 cpu;

	uint16_t		irqTime = 0;
	event_clock_t	irqStart = 0;

	static double getCpuFreq ( model_t model ) noexcept;

	/**
	* IRQ trigger signal.
	*
	* Calls permitted any time, but normally originated by chips at PHI1.
	*
	* @param state
	*/
	sidinline void interruptIRQ ( bool state ) noexcept override;

	/**
	* NMI trigger signal.
	*
	* Calls permitted any time, but normally originated by chips at PHI1.
	*/
	sidinline void interruptNMI () noexcept override { cpu.triggerNMI (); }

	/**
	* Reset signal.
	*/
	sidinline void interruptRST () noexcept override { cpu.triggerRST (); }

	/**
	* BA signal.
	*
	* Calls permitted during PHI1.
	*
	* @param state
	*/
	sidinline void setBA ( bool state ) noexcept override;

	/**
	* @param state fire pressed, active low
	*/
	sidinline void lightpen ( bool state ) noexcept override;

	void resetIoBank () noexcept;

public:
	c64 ();
	~c64 ();

	/**
	* Get C64's event scheduler
	*
	* @return the scheduler
	*/
	EventScheduler& getEventScheduler () noexcept { return eventScheduler; }

	uint32_t getTimeMs () const noexcept
	{
		return static_cast<uint32_t>( ( eventScheduler.getTime ( EVENT_CLOCK_PHI1 ) * 1000 ) / cpuFrequency );
	}

	/**
	* Clock the emulation.
	*/
	sidinline void run ( const unsigned int cycles ) noexcept { eventScheduler.run ( cycles ); }
	void setEventCount ( const unsigned int events ) noexcept { eventScheduler.setEventCount ( events ); }
	bool runCounted ( const unsigned int cycles ) noexcept { return eventScheduler.runCounted ( cycles ); }

	/**
	* Check whether an illegal opcode has halted the CPU.
	*/
	[[ nodiscard ]] sidinline bool isJammed () const noexcept { return cpu.isJammed (); }

	void reset () noexcept;
	void resetCpu () noexcept { cpu.reset (); }

	void setModel ( model_t model ) noexcept;
	void setCiaModel ( cia_model_t model ) noexcept;

	// Seed for the CIAs' randomized power-on TOD state (zero = fixed default);
	// the second CIA gets a decorrelated derivative so the two clocks differ
	void setTodPowerOnSeed ( const uint32_t seed ) noexcept
	{
		cia1.setTodPowerOnSeed ( seed );
		cia2.setTodPowerOnSeed ( seed != 0 ? seed * 2654435761u : 0 );
	}

	/**
	* Get the CPU clock speed.
	*
	* @return the speed in Hertz
	*/
	double getMainCpuSpeed () const noexcept { return cpuFrequency; }

	void setBaseSid ( sidemu* s ) noexcept;

	/**
	* Add an extra SID.
	*
	* @param s the sid emu to set
	* @param sidAddress
	*            base address (e.g. 0xd420)
	*
	* @return false if address is unsupported
	*/
	bool addExtraSid ( sidemu* s, uint16_t address ) noexcept;

	/**
	* Plug an FM cartridge into I/O Area #2
	*/
	void setSoundExpander ( SoundExpander* expander ) noexcept;

	[[ nodiscard ]] Bank& getOpenBus () noexcept { return disconnectedBusBank; }

	/**
	* Remove all the SIDs and the FM cartridge.
	*/
	void clearSids () noexcept;

	/**
	* Get the components credits
	*/
	//@{
	const char* cpuCredits () const noexcept { return cpu.credits (); }
	const char* ciaCredits () const noexcept { return cia1.credits (); }
	const char* vicCredits () const noexcept { return vic.credits (); }
	//@}

	sidmemory& getMemInterface () noexcept { return mmu; }

	uint16_t getCia1TimerA () const noexcept { return cia1.getTimerA (); }

	/**
	* Get amount of cycles spent in the last IRQ
	*/
	uint16_t getInterruptCycles () const noexcept { return irqTime; }
};
//-----------------------------------------------------------------------------

void c64::interruptIRQ ( bool state ) noexcept
{
	if ( state )
	{
		if ( irqCount == 0 )
		{
			cpu.triggerIRQ ();

			irqStart = eventScheduler.getTime ( EVENT_CLOCK_PHI2 );
		}

		irqCount++;
	}
	else
	{
		irqCount--;
		if ( irqCount == 0 )
		{
			irqTime = uint16_t ( eventScheduler.getTime ( EVENT_CLOCK_PHI2 ) - irqStart );

			cpu.clearIRQ ();
		}
	}
}
//-----------------------------------------------------------------------------

void c64::setBA ( bool state ) noexcept
{
	// only react to changes in state
	if ( state == oldBAState )
		return;

	oldBAState = state;

	// Signal changes in BA to interested parties
	cpu.setRDY ( state );
}
//-----------------------------------------------------------------------------

void c64::lightpen ( bool state ) noexcept
{
	if ( ! state )
		vic.triggerLightpen ();
	else
		vic.clearLightpen ();
}
//-----------------------------------------------------------------------------

}
