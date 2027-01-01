#pragma once
/*
* This file is part of libUltra64, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2019 Leandro Nini <drfiemost@users.sourceforge.net>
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

#include <array>
#include <cstdint>
#include <optional>

#include "../../EventCallback.h"
#include "../../EventScheduler.h"
#include "BusLog.h"
#include "BusRecorder.h"
#include "CpuMemory.h"
#include "Flags.h"

namespace libUltra64::c64
{

/**
* The 6510, and the 6502 in a disk drive. Every cycle of an instruction is a function of its own, they're chained in a table. As long
* as nothing can interrupt them, runInstructions () does whole instructions instead.
*
* As the 8502 of a C128 it can also run at 2 MHz. Then it works in both halves of a cycle, one by one and without the chain
*/
class Cpu final
{
public:
	// The I flag's bit in the status register
	static constexpr int	interruptFlagBit = 2;

	Cpu ( EventScheduler& scheduler, CpuMemory& memory ) noexcept;

	void reset () noexcept;

	// The RDY pin: false stops the CPU at its next read
	void setRdy ( bool newRdy ) noexcept;

	void triggerNmi () noexcept;

	/**
	* @param cyclesAgo when it really happened
	*/
	void triggerIrq ( int cyclesAgo = 0 ) noexcept;
	void clearIrq () noexcept;

	/**
	* The 6502's SO pin, it sets the V flag
	*
	* @param time in cycles, not later than the next one
	*/
	void triggerOverflow ( const event_clock_t time ) noexcept	{	isOverflowPending = true;	overflowTime = time;	}

	// An illegal opcode has halted the CPU, only a reset gets it going again
	[[ nodiscard ]] sidinline bool isJammed () const noexcept	{	return jammed;	}

	[[ nodiscard ]] uint16_t getProgramCounter () const noexcept	{	return programCounter;	}

	/**
	* 2 MHz or back to 1, from the next cycle on. The RAM still needs its refresh, so there the CPU only has the second half
	*
	* @param cyclesSinceRefresh how long ago the last line's refresh has started
	*/
	void setFast ( bool shouldBeFast, unsigned cyclesSinceRefresh, unsigned cyclesPerLine ) noexcept;
	[[ nodiscard ]] bool isFast () const noexcept	{	return isFastWanted;	}

	// A RAM expansion takes the bus. At 2 MHz that's the only one who stops the CPU, and RDY doesn't
	void setDma ( bool isActive ) noexcept;

	// At 2 MHz, nothing = it didn't have the bus then
	[[ nodiscard ]] std::optional<uint8_t> getFastByte ( const event_clock_t halfCycle ) const noexcept	{	return busLog.find ( halfCycle );	}

	// At 1 MHz it's the one from the last cycle. In a stopped CPU, the one it wants to read
	[[ nodiscard ]] uint8_t getBusByte () const noexcept;

private:
	// Where a cycle reads or writes. At 2 MHz the CPU has to know that before, because the chips make it wait
	enum class Access : uint8_t
	{
		memory,				// the zero page, the stack or a vector
		programCounter,
		effectiveAddress,
		changedAddress,		// almost the one above, the value gets into it
		pointer,
	};

	struct TableEntry
	{
		void ( *run ) ( Cpu& ) = nullptr;
		bool	isWrite = false;
		Access	access = Access::memory;
	};

	// Each opcode has 8 entries for its cycles
	using CycleTable = std::array<TableEntry, 0x100 << 3>;
	static const CycleTable	cycleTable;

	// The same for 2 MHz. The VIC sees every byte there, so cycles that are for nothing have to read the right one
	static const CycleTable	fastCycleTable;

	// For both tables
	struct Cycle
	{
		TableEntry	slow;
		TableEntry	fast;
	};

	using Cycles = std::array<Cycle, 0x100 << 3>;

	// For interruptCycle, further away than any cycle of the table
	static constexpr int	noInterrupt = 65536;
	static constexpr int	earlierInterrupt = -noInterrupt;	// it came during a previous instruction

	static constexpr uint8_t	stackPage = 0x01;

	EventScheduler&	eventScheduler;
	CpuMemory&		cpuMemory;

	// That memory or the recorder in front of it
	CpuMemory*		bus;

	// The next cycle's entry in the table
	int		cycle;

	// The entry at which an interrupt came, or one of the two values above
	int		interruptCycle;

	bool	isIrqAsserted;
	bool	isNmiPending;
	bool	rdy;

	// Adding the index carried into the address's high byte
	bool	isPageCrossed = false;

	// BRK's cycles run because of an interrupt, not because of the opcode
	bool	isHardwareInterrupt;

	// The VIC had stopped the CPU before the last throw-away read
	bool	wasStoppedOnThrowAwayRead = false;

	bool	jammed = false;

	Flags	flags;

	// The SO pin was active and the V flag doesn't know it yet
	bool			isOverflowPending = false;
	event_clock_t	overflowTime = 0;

	uint16_t	programCounter;
	uint16_t	effectiveAddress = 0;
	uint16_t	pointer = 0;

	uint8_t		data = 0;
	uint8_t		stackPointer;
	uint8_t		accumulator = 0;
	uint8_t		x = 0;
	uint8_t		y = 0;

	// RDY has stopped it at a read
	bool		isStoppedAtRead = false;

	bool		isBusAvailable = true;		// RDY as it really is, a fast CPU only looks at it again when it gets slow
	bool		isRunningFast = false;		// stays for the last half of a cycle

	void eventWithoutSteals () noexcept;
	void eventWithSteals () noexcept;
	void eventFast () noexcept;
	void changeSpeed () noexcept;
	void removeIrq () noexcept;

	// Only one of the first three is scheduled at a time, it depends on RDY and the speed
	FastEventCallback<Cpu, &Cpu::eventWithoutSteals>	noStealEvent;
	FastEventCallback<Cpu, &Cpu::eventWithSteals>		stealEvent;
	FastEventCallback<Cpu, &Cpu::eventFast>				fastEvent;
	FastEventCallback<Cpu, &Cpu::changeSpeed>			changeSpeedEvent;
	FastEventCallback<Cpu, &Cpu::removeIrq>				removeIrqEvent;

	//
	// Only for 2 MHz, and behind everything else because the log is large
	//
	bool	isFastWanted = false;
	bool	isFirstFastCycle = false;
	bool	losesNextHalf = false;

	bool	isDmaActive = false;
	bool	isWaitingForDma = false;

	// 0 = there's nothing to remove
	int		cyclesUntilIrqRemoval = 0;

	// All in half cycles
	event_clock_t	lastFastCycle = -1;
	event_clock_t	hiddenCycle = -1;		// the VIC still had the bus there
	event_clock_t	refreshStart = 0;
	event_clock_t	refreshPeriod = 0;

	BusRecorder	recorder;
	BusLog		busLog;

	template <void ( Cpu::*function ) ()>
	static void runCycle ( Cpu& self );

	template <void ( Cpu::*function ) ()>
	static void runOnlyCycle ( Cpu& self )		{	( self.*function ) ();	}

	template <void ( Cpu::*function ) ()>
	[[ nodiscard ]] static constexpr Access getAccess () noexcept;

	/**
	* @tparam fastFunction what it does at 2 MHz, if that's something else
	*/
	template <void ( Cpu::*function ) (), void ( Cpu::*fastFunction ) () = function>
	[[ nodiscard ]] static constexpr Cycle read () noexcept
	{
		constexpr auto	access = getAccess<function> ();

		return { { &runCycle<function>, false, access }, { &runOnlyCycle<fastFunction>, false, access } };
	}

	template <void ( Cpu::*function ) ()>
	[[ nodiscard ]] static constexpr Cycle write () noexcept
	{
		constexpr auto	access = getAccess<function> ();

		return { { &runCycle<function>, true, access }, { &runOnlyCycle<function>, true, access } };
	}

	[[ nodiscard ]] static constexpr int firstCycle ( const int opcode ) noexcept	{	return opcode << 3;	}
	[[ nodiscard ]] static constexpr Cycles buildCycles () noexcept;
	[[ nodiscard ]] static constexpr CycleTable buildCycleTable ( bool isForFast ) noexcept;

	sidinline void initialize () noexcept;

	template <bool isFast>
	void runInstructions () noexcept;

	sidinline uint8_t cpuRead ( const uint16_t address ) noexcept						{	return bus->cpuRead ( address );	}
	sidinline void cpuWrite ( const uint16_t address, const uint8_t value ) noexcept	{	bus->cpuWrite ( address, value );	}

	void stopAtRead () noexcept;
	[[ nodiscard ]] bool isStopped () const noexcept	{	return ! rdy && ! isRunningFast;	}

	// 2 MHz
	[[ nodiscard ]] static constexpr bool isFirstHalf ( const event_clock_t halfCycle ) noexcept	{	return ( halfCycle & 1 ) == 0;	}
	[[ nodiscard ]] bool isRefreshing ( event_clock_t halfCycle ) noexcept;
	[[ nodiscard ]] bool isIoAccess ( const TableEntry& entry ) const noexcept;
	[[ nodiscard ]] std::optional<uint16_t> getAddress ( Access access ) const noexcept;
	[[ nodiscard ]] int getFreeHalfCycles () noexcept;
	[[ nodiscard ]] int getCyclesInThisHalf () const noexcept;
	void runFastCycle () noexcept;
	[[ nodiscard ]] bool goToNextFastCycle () noexcept;
	void leaveFast () noexcept;

	// Interrupts
	[[ nodiscard ]] sidinline bool hasInterrupt () const noexcept	{	return isNmiPending || ( isIrqAsserted && ! flags.getI () );	}

	sidinline void calculateInterruptTriggerCycle ( int cyclesAgo = 0 ) noexcept;

	/**
	* @param minAge in cycles, branches decide a bit before they end
	*/
	sidinline void updateOverflow ( const int minAge ) noexcept
	{
		if ( isOverflowPending && eventScheduler.getTime ( EVENT_CLOCK_PHI2 ) >= overflowTime + minAge ) [[ unlikely ]]
		{
			isOverflowPending = false;
			flags.setV ( true );
		}
	}
	sidinline void interruptsAndNextOpcode () noexcept;
	sidinline void fetchNextOpcode () noexcept;
	sidinline void fetchLowVector () noexcept;
	sidinline void fetchHighVector () noexcept;

	// Addressing modes
	sidinline void throwAwayFetch () noexcept;
	sidinline void throwAwayRead () noexcept;
	sidinline void wasteCycle () noexcept;

	// What cycles without any effect really read
	void readWithoutX () noexcept;
	void readWithoutY () noexcept;
	void readStack () noexcept;
	void readPointerWithoutX () noexcept;

	sidinline void fetchDataByte () noexcept;
	sidinline void fetchLowAddr () noexcept;
	sidinline void fetchLowAddrX () noexcept;
	sidinline void fetchLowAddrY () noexcept;
	sidinline void fetchHighAddr () noexcept;
	sidinline void fetchHighAddrX () noexcept;
	sidinline void fetchHighAddrXForRead () noexcept;
	sidinline void fetchHighAddrY () noexcept;
	sidinline void fetchHighAddrYForRead () noexcept;
	sidinline void fetchLowPointer () noexcept;
	sidinline void fetchLowPointerX () noexcept;
	sidinline void fetchHighPointer () noexcept;
	sidinline void fetchLowEffAddr () noexcept;
	sidinline void fetchHighEffAddr () noexcept;
	sidinline void fetchHighEffAddrY () noexcept;
	sidinline void fetchHighEffAddrYForRead () noexcept;

	// At the effective address
	sidinline void readData () noexcept;
	sidinline void writeData () noexcept;

	// Stack
	sidinline void push ( uint8_t value ) noexcept;
	[[ nodiscard ]] sidinline uint8_t pop () noexcept;
	sidinline void pushLowPC () noexcept;
	sidinline void pushHighPC () noexcept;
	sidinline void pushSR () noexcept;
	sidinline void popLowPC () noexcept;
	sidinline void popHighPC () noexcept;
	sidinline void popSR () noexcept;
	sidinline void brkPushLowPC () noexcept;

	// What several instructions have in common
	sidinline void doAdc () noexcept;
	sidinline void doSbc () noexcept;
	sidinline void compare ( uint8_t value ) noexcept;
	sidinline void branch ( bool condition ) noexcept;
	sidinline void fixBranch () noexcept;
	sidinline void storeWithHighByte () noexcept;

	// The instructions, an A at the end = on the accumulator
	sidinline void adc () noexcept;
	sidinline void andA () noexcept;
	sidinline void asl () noexcept;
	sidinline void aslA () noexcept;
	sidinline void bcc () noexcept;
	sidinline void bcs () noexcept;
	sidinline void beq () noexcept;
	sidinline void bit () noexcept;
	sidinline void bmi () noexcept;
	sidinline void bne () noexcept;
	sidinline void bpl () noexcept;
	sidinline void bvc () noexcept;
	sidinline void bvs () noexcept;
	sidinline void clc () noexcept;
	sidinline void cld () noexcept;
	sidinline void cli () noexcept;
	sidinline void clv () noexcept;
	sidinline void cmp () noexcept;
	sidinline void cpx () noexcept;
	sidinline void cpy () noexcept;
	sidinline void dec () noexcept;
	sidinline void dex () noexcept;
	sidinline void dey () noexcept;
	sidinline void eor () noexcept;
	sidinline void inc () noexcept;
	sidinline void inx () noexcept;
	sidinline void iny () noexcept;
	sidinline void jmp () noexcept;
	sidinline void jump () noexcept;
	sidinline void lda () noexcept;
	sidinline void ldx () noexcept;
	sidinline void ldy () noexcept;
	sidinline void lsr () noexcept;
	sidinline void lsrA () noexcept;
	sidinline void ora () noexcept;
	sidinline void pha () noexcept;
	sidinline void pla () noexcept;
	sidinline void rol () noexcept;
	sidinline void rolA () noexcept;
	sidinline void ror () noexcept;
	sidinline void rorA () noexcept;
	sidinline void rti () noexcept;
	sidinline void rts () noexcept;
	sidinline void sbc () noexcept;
	sidinline void sec () noexcept;
	sidinline void sed () noexcept;
	sidinline void sei () noexcept;
	sidinline void sta () noexcept;
	sidinline void stx () noexcept;
	sidinline void sty () noexcept;
	sidinline void tax () noexcept;
	sidinline void tay () noexcept;
	sidinline void tsx () noexcept;
	sidinline void txa () noexcept;
	sidinline void txs () noexcept;
	sidinline void tya () noexcept;

	// The undocumented ones
	sidinline void anc () noexcept;
	sidinline void ane () noexcept;
	sidinline void arr () noexcept;
	sidinline void asr () noexcept;
	sidinline void dcp () noexcept;
	sidinline void isb () noexcept;
	sidinline void las () noexcept;
	sidinline void lax () noexcept;
	sidinline void lxa () noexcept;
	sidinline void rla () noexcept;
	sidinline void rra () noexcept;
	sidinline void sax () noexcept;
	sidinline void sbx () noexcept;
	sidinline void sha () noexcept;
	sidinline void shs () noexcept;
	sidinline void shx () noexcept;
	sidinline void shy () noexcept;
	sidinline void slo () noexcept;
	sidinline void sre () noexcept;

	void invalidOpcode () noexcept;
};
//-----------------------------------------------------------------------------

}
