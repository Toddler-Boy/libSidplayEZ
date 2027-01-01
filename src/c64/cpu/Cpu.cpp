/*
* This file is part of libUltra64, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2020 Leandro Nini <drfiemost@users.sourceforge.net>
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

#include "Cpu.h"

#include "../../Endian.h"
#include "Opcodes.h"

namespace libUltra64::c64
{

// What LXA and ANE put into the accumulator first. It's $EE, $EF, $FE or $FF depending on the chip, these are the
// ones VICE's test programs expect
constexpr uint8_t	lxaMagic = 0xEE;
constexpr uint8_t	aneMagic = 0xEF;

// An interrupt has to come this many cycles before the end of an instruction to follow right after it
constexpr auto	interruptDelay = 2;

/**
* A cycle of an instruction. Goes straight on to the next one until another event is due, a loop around it
* would have to return and call for every cycle. Not noexcept, the jump doesn't compile with it
*/
template <void ( Cpu::*function ) ()>
void Cpu::runCycle ( Cpu& self )
{
	( self.*function ) ();

	if ( self.rdy && self.eventScheduler.nextCycle () ) [[ likely ]]
		sidmusttail return cycleTable[ size_t ( self.cycle++ ) ].run ( self );
}
//-----------------------------------------------------------------------------

Cpu::Cpu ( EventScheduler& scheduler, CpuMemory& _memory ) noexcept
	: eventScheduler ( scheduler )
	, cpuMemory ( _memory )
	, bus ( &_memory )
	, noStealEvent ( *this )
	, stealEvent ( *this )
	, fastEvent ( *this )
	, changeSpeedEvent ( *this )
	, removeIrqEvent ( *this )
	, recorder ( _memory )
{
	initialize ();
}
//-----------------------------------------------------------------------------

void Cpu::initialize () noexcept
{
	stackPointer = 0xFF;
	programCounter = 0;
	flags.reset ();

	cycle = firstCycle ( BRKn ) + 6;	// fetchNextOpcode ()

	isIrqAsserted = false;
	isNmiPending = false;
	interruptCycle = noInterrupt;

	rdy = true;
	isHardwareInterrupt = false;
	isOverflowPending = false;
	isStoppedAtRead = false;

	bus = &cpuMemory;
	isFastWanted = false;
	isRunningFast = false;
	isFirstFastCycle = false;
	isBusAvailable = true;
	losesNextHalf = false;
	isDmaActive = false;
	isWaitingForDma = false;
	cyclesUntilIrqRemoval = 0;
	lastFastCycle = -1;
	hiddenCycle = -1;
	busLog.clear ();

	eventScheduler.schedule ( noStealEvent, 0, EVENT_CLOCK_PHI2 );
}
//-----------------------------------------------------------------------------

void Cpu::reset () noexcept
{
	jammed = false;

	initialize ();
	flags.setI ( true );

	setLowByte ( effectiveAddress, cpuRead ( 0xFFFC ) );
	setHighByte ( effectiveAddress, cpuRead ( 0xFFFD ) );
	programCounter = effectiveAddress;
}
//-----------------------------------------------------------------------------

// RDY is high, nothing stops the CPU
void Cpu::eventWithoutSteals () noexcept
{
	cycleTable[ size_t ( cycle++ ) ].run ( *this );
	eventScheduler.schedule ( noStealEvent, 1 );
}
//-----------------------------------------------------------------------------

// RDY is low: writes still get through, the first read has to wait
void Cpu::eventWithSteals () noexcept
{
	if ( cycleTable[ size_t ( cycle ) ].isWrite )
	{
		// The VIC doesn't have the bus yet, a C128's one reads this byte
		bus = &recorder;
		cycleTable[ size_t ( cycle++ ) ].run ( *this );
		bus = &cpuMemory;

		eventScheduler.schedule ( stealEvent, 1 );
	}
	else
	{
		stopAtRead ();
	}
}
//-----------------------------------------------------------------------------

void Cpu::stopAtRead () noexcept
{
	isStoppedAtRead = true;

	switch ( cycle )
	{
		case firstCycle ( CLIn ):
			flags.setI ( false );
			if ( isIrqAsserted && interruptCycle == noInterrupt )
				interruptCycle = earlierInterrupt;
			break;

		case firstCycle ( SEIn ):
			flags.setI ( true );
			if ( ! isNmiPending && cycle <= interruptCycle + interruptDelay )
				interruptCycle = noInterrupt;
			break;

		// Their throw-away reads
		case firstCycle ( SHAiy ) + 3:
		case firstCycle ( SHSay ) + 2:
		case firstCycle ( SHYax ) + 2:
		case firstCycle ( SHXay ) + 2:
		case firstCycle ( SHAay ) + 2:
			wasStoppedOnThrowAwayRead = true;
			break;

		default:
			break;
	}

	// The first cycle of an interrupt's delay passes even now, but only that one
	if ( interruptCycle == cycle )
		interruptCycle--;
}
//-----------------------------------------------------------------------------

void Cpu::setRdy ( const bool newRdy ) noexcept
{
	isBusAvailable = newRdy;

	if ( isRunningFast )
		return;

	rdy = newRdy;
	isStoppedAtRead = false;

	eventScheduler.cancel ( rdy ? static_cast<Event&> ( stealEvent ) : static_cast<Event&> ( noStealEvent ) );
	eventScheduler.schedule ( rdy ? static_cast<Event&> ( noStealEvent ) : static_cast<Event&> ( stealEvent ), 0, EVENT_CLOCK_PHI2 );
}
//-----------------------------------------------------------------------------

void Cpu::triggerNmi () noexcept
{
	isNmiPending = true;
	calculateInterruptTriggerCycle ( getCyclesInThisHalf () );

	// The first cycle of the delay passes in a stopped CPU, too
	if ( isStopped () )
	{
		eventScheduler.cancel ( stealEvent );
		eventScheduler.schedule ( stealEvent, 0, EVENT_CLOCK_PHI2 );
	}
}
//-----------------------------------------------------------------------------

void Cpu::triggerIrq ( const int cyclesAgo ) noexcept
{
	isIrqAsserted = true;
	calculateInterruptTriggerCycle ( cyclesAgo + getCyclesInThisHalf () );

	if ( isStopped () && interruptCycle == cycle )
	{
		eventScheduler.cancel ( stealEvent );
		eventScheduler.schedule ( stealEvent, 0, EVENT_CLOCK_PHI2 );
	}
}
//-----------------------------------------------------------------------------

void Cpu::clearIrq () noexcept
{
	isIrqAsserted = false;

	// The last one can still be on its way
	eventScheduler.cancel ( removeIrqEvent );

	if ( isRunningFast )
	{
		cyclesUntilIrqRemoval = interruptDelay + 1 - getCyclesInThisHalf ();
		return;
	}

	eventScheduler.schedule ( removeIrqEvent, interruptDelay, EVENT_CLOCK_PHI1 );
}
//-----------------------------------------------------------------------------

void Cpu::removeIrq () noexcept
{
	if ( ! isNmiPending && interruptCycle != noInterrupt )
		interruptCycle = noInterrupt;
}
//-----------------------------------------------------------------------------

void Cpu::calculateInterruptTriggerCycle ( const int cyclesAgo ) noexcept
{
	if ( interruptCycle == noInterrupt )
		if ( hasInterrupt () )
			interruptCycle = cycle - cyclesAgo;
}
//-----------------------------------------------------------------------------

void Cpu::interruptsAndNextOpcode () noexcept
{
	if ( cycle > interruptCycle + interruptDelay )
	{
		cpuRead ( programCounter );
		cycle = firstCycle ( BRKn );
		isHardwareInterrupt = true;
		interruptCycle = noInterrupt;
	}
	else
	{
		fetchNextOpcode ();
	}
}
//-----------------------------------------------------------------------------

void Cpu::fetchNextOpcode () noexcept
{
	wasStoppedOnThrowAwayRead = false;

	cycle = firstCycle ( cpuRead ( programCounter ) );
	programCounter++;

	if ( ! hasInterrupt () )
		interruptCycle = noInterrupt;
	else if ( interruptCycle != noInterrupt )
		interruptCycle = earlierInterrupt;

	if ( interruptCycle == noInterrupt && rdy ) [[ likely ]]
		runInstructions<false> ();
}
//-----------------------------------------------------------------------------

void Cpu::fetchLowVector () noexcept
{
	setLowByte ( programCounter, cpuRead ( effectiveAddress ) );
	isHardwareInterrupt = false;
}
//-----------------------------------------------------------------------------

void Cpu::fetchHighVector () noexcept
{
	setHighByte ( programCounter, cpuRead ( effectiveAddress + 1 ) );
	flags.setI ( true );
}
//-----------------------------------------------------------------------------

void Cpu::throwAwayFetch () noexcept
{
	cpuRead ( programCounter );
}
//-----------------------------------------------------------------------------

// Reads before the carry is in the high byte. Some tunes acknowledge the CIA's interrupts with it
void Cpu::throwAwayRead () noexcept
{
	cpuRead ( effectiveAddress );

	if ( isPageCrossed )
		effectiveAddress += 0x100;
}
//-----------------------------------------------------------------------------

// For a cycle whose read has no effect at all
void Cpu::wasteCycle () noexcept
{
}
//-----------------------------------------------------------------------------

void Cpu::readWithoutX () noexcept	{	cpuRead ( uint8_t ( effectiveAddress - x ) );		}
void Cpu::readWithoutY () noexcept	{	cpuRead ( uint8_t ( effectiveAddress - y ) );		}
void Cpu::readStack () noexcept		{	cpuRead ( makeWord ( stackPage, stackPointer ) );	}
//-----------------------------------------------------------------------------

void Cpu::readPointerWithoutX () noexcept
{
	cpuRead ( pointer );
	fetchLowPointerX ();
}
//-----------------------------------------------------------------------------

// The byte after the opcode. An interrupt's BRK leaves the PC where it is
void Cpu::fetchDataByte () noexcept
{
	data = cpuRead ( programCounter );

	if ( ! isHardwareInterrupt )
		programCounter++;
}
//-----------------------------------------------------------------------------

void Cpu::fetchLowAddr () noexcept
{
	effectiveAddress = cpuRead ( programCounter );
	programCounter++;
}
//-----------------------------------------------------------------------------

// The index never leaves the zero page
void Cpu::fetchLowAddrX () noexcept
{
	fetchLowAddr ();
	effectiveAddress = ( effectiveAddress + x ) & 0xFF;
}
//-----------------------------------------------------------------------------

void Cpu::fetchLowAddrY () noexcept
{
	fetchLowAddr ();
	effectiveAddress = ( effectiveAddress + y ) & 0xFF;
}
//-----------------------------------------------------------------------------

void Cpu::fetchHighAddr () noexcept
{
	setHighByte ( effectiveAddress, cpuRead ( programCounter ) );
	programCounter++;
}
//-----------------------------------------------------------------------------

void Cpu::fetchHighAddrX () noexcept
{
	effectiveAddress += x;
	isPageCrossed = effectiveAddress > 0xFF;
	fetchHighAddr ();
}
//-----------------------------------------------------------------------------

// Instructions that only read don't need the throw-away read when the address is right already
void Cpu::fetchHighAddrXForRead () noexcept
{
	fetchHighAddrX ();

	if ( ! isPageCrossed )
		cycle++;
}
//-----------------------------------------------------------------------------

void Cpu::fetchHighAddrY () noexcept
{
	effectiveAddress += y;
	isPageCrossed = effectiveAddress > 0xFF;
	fetchHighAddr ();
}
//-----------------------------------------------------------------------------

void Cpu::fetchHighAddrYForRead () noexcept
{
	fetchHighAddrY ();

	if ( ! isPageCrossed )
		cycle++;
}
//-----------------------------------------------------------------------------

void Cpu::fetchLowPointer () noexcept
{
	pointer = cpuRead ( programCounter );
	programCounter++;
}
//-----------------------------------------------------------------------------

void Cpu::fetchLowPointerX () noexcept
{
	setLowByte ( pointer, ( pointer + x ) & 0xFF );
}
//-----------------------------------------------------------------------------

void Cpu::fetchHighPointer () noexcept
{
	setHighByte ( pointer, cpuRead ( programCounter ) );
	programCounter++;
}
//-----------------------------------------------------------------------------

void Cpu::fetchLowEffAddr () noexcept
{
	effectiveAddress = cpuRead ( pointer );
}
//-----------------------------------------------------------------------------

// The pointer's high byte always comes from the same page
void Cpu::fetchHighEffAddr () noexcept
{
	setLowByte ( pointer, ( pointer + 1 ) & 0xFF );
	setHighByte ( effectiveAddress, cpuRead ( pointer ) );
}
//-----------------------------------------------------------------------------

void Cpu::fetchHighEffAddrY () noexcept
{
	effectiveAddress += y;
	isPageCrossed = effectiveAddress > 0xFF;
	fetchHighEffAddr ();
}
//-----------------------------------------------------------------------------

void Cpu::fetchHighEffAddrYForRead () noexcept
{
	fetchHighEffAddrY ();

	if ( ! isPageCrossed )
		cycle++;
}
//-----------------------------------------------------------------------------

void Cpu::readData () noexcept
{
	data = cpuRead ( effectiveAddress );
}
//-----------------------------------------------------------------------------

void Cpu::writeData () noexcept
{
	cpuWrite ( effectiveAddress, data );
}
//-----------------------------------------------------------------------------

void Cpu::push ( const uint8_t value ) noexcept
{
	cpuWrite ( makeWord ( stackPage, stackPointer ), value );
	stackPointer--;
}
//-----------------------------------------------------------------------------

uint8_t Cpu::pop () noexcept
{
	stackPointer++;
	return cpuRead ( makeWord ( stackPage, stackPointer ) );
}
//-----------------------------------------------------------------------------

void Cpu::pushLowPC () noexcept		{	push ( lowByte ( programCounter ) );				}
void Cpu::pushHighPC () noexcept	{	push ( highByte ( programCounter ) );				}
void Cpu::popLowPC () noexcept		{	setLowByte ( effectiveAddress, pop () );			}
void Cpu::popHighPC () noexcept		{	setHighByte ( effectiveAddress, pop () );			}
//-----------------------------------------------------------------------------

// Bit 4 is the B flag: 0 for interrupts, 1 for BRK and PHP. Bit 5 is always 1
void Cpu::pushSR () noexcept
{
	updateOverflow ( 0 );
	push ( flags.get () | ( isHardwareInterrupt ? 0x20 : 0x30 ) );
}
//-----------------------------------------------------------------------------

void Cpu::popSR () noexcept
{
	flags.set ( pop () );
	calculateInterruptTriggerCycle ();
}
//-----------------------------------------------------------------------------

// An NMI that comes in up to here takes over the BRK or IRQ
void Cpu::brkPushLowPC () noexcept
{
	pushLowPC ();

	effectiveAddress = isNmiPending ? 0xFFFA : 0xFFFE;

	isNmiPending = false;
	calculateInterruptTriggerCycle ();
}
//-----------------------------------------------------------------------------

void Cpu::doAdc () noexcept
{
	const auto	carry = flags.getC () ? 1u : 0u;
	const auto	a = unsigned ( accumulator );
	const auto	value = unsigned ( data );
	const auto	sum = a + value + carry;

	if ( flags.getD () )
	{
		auto	low = ( a & 0x0F ) + ( value & 0x0F ) + carry;
		auto	high = ( a & 0xF0 ) + ( value & 0xF0 );

		if ( low > 0x09 )
			low += 0x06;

		if ( low > 0x0F )
			high += 0x10;

		// Z is the one of the binary sum, N and V come from before the high digit's correction
		flags.setZ ( ! ( sum & 0xFF ) );
		flags.setN ( high & 0x80 );
		flags.setV ( ( ( high ^ a ) & 0x80 ) && ! ( ( a ^ value ) & 0x80 ) );

		if ( high > 0x90 )
			high += 0x60;

		flags.setC ( high > 0xFF );
		accumulator = uint8_t ( high | ( low & 0x0F ) );
	}
	else
	{
		flags.setC ( sum > 0xFF );
		flags.setV ( ( ( sum ^ a ) & 0x80 ) && ! ( ( a ^ value ) & 0x80 ) );
		flags.setNZ ( accumulator = sum & 0xFF );
	}
}
//-----------------------------------------------------------------------------

void Cpu::doSbc () noexcept
{
	const auto	borrow = flags.getC () ? 0u : 1u;
	const auto	a = unsigned ( accumulator );
	const auto	value = unsigned ( data );
	const auto	difference = a - value - borrow;

	// The binary result decides, in decimal mode too
	flags.setC ( difference < 0x100 );
	flags.setV ( ( ( difference ^ a ) & 0x80 ) && ( ( a ^ value ) & 0x80 ) );
	flags.setNZ ( uint8_t ( difference ) );

	if ( flags.getD () )
	{
		auto	low = ( a & 0x0F ) - ( value & 0x0F ) - borrow;
		auto	high = ( a & 0xF0 ) - ( value & 0xF0 );

		if ( low & 0x10 )
		{
			low -= 0x06;
			high -= 0x10;
		}

		if ( high & 0x100 )
			high -= 0x60;

		accumulator = uint8_t ( high | ( low & 0x0F ) );
	}
	else
	{
		accumulator = difference & 0xFF;
	}
}
//-----------------------------------------------------------------------------

void Cpu::compare ( const uint8_t value ) noexcept
{
	const auto	difference = uint16_t ( uint16_t ( value ) - data );

	flags.setNZ ( uint8_t ( difference ) );
	flags.setC ( difference < 0x100 );
	interruptsAndNextOpcode ();
}
//-----------------------------------------------------------------------------

/**
* Not taken, the next opcode follows at once. Taken, the CPU reads it for nothing while it works out the
* target. That's all within a page, into another one fixBranch () needs one more cycle
*/
void Cpu::branch ( const bool condition ) noexcept
{
	if ( condition )
	{
		cpuRead ( programCounter );

		effectiveAddress = lowByte ( programCounter );
		effectiveAddress += data;
		isPageCrossed = ( effectiveAddress > 0xFF ) != ( data > 0x7F );
		setHighByte ( effectiveAddress, highByte ( programCounter ) );

		programCounter = effectiveAddress;

		if ( ! isPageCrossed )
		{
			cycle++;

			// An interrupt that came during this branch has to wait for one more instruction
			if ( interruptCycle >> 3 == cycle >> 3 )
				interruptCycle += 2;
		}
	}
	else
	{
		interruptsAndNextOpcode ();
	}
}
//-----------------------------------------------------------------------------

// Reads from the wrong page, then corrects the high byte
void Cpu::fixBranch () noexcept
{
	cpuRead ( effectiveAddress );
	programCounter += data < 0x80 ? 0x0100 : 0xFF00;
}
//-----------------------------------------------------------------------------

// SHA, SHX, SHY and SHS store their value AND the address's high byte + 1
void Cpu::storeWithHighByte () noexcept
{
	auto	high = highByte ( effectiveAddress );

	// The carry has done the + 1 already. The value then gets into the address, too
	if ( isPageCrossed )
		setHighByte ( effectiveAddress, high & data );
	else
		high++;

	// Without the AND if the VIC has stopped the CPU meanwhile, see http://sourceforge.net/p/vice-emu/bugs/578/
	if ( ! wasStoppedOnThrowAwayRead )
		data &= high;

	writeData ();
}
//-----------------------------------------------------------------------------

void Cpu::lda () noexcept	{	flags.setNZ ( accumulator = data );		interruptsAndNextOpcode ();	}
void Cpu::ldx () noexcept	{	flags.setNZ ( x = data );				interruptsAndNextOpcode ();	}
void Cpu::ldy () noexcept	{	flags.setNZ ( y = data );				interruptsAndNextOpcode ();	}

void Cpu::sta () noexcept	{	data = accumulator;		writeData ();	}
void Cpu::stx () noexcept	{	data = x;				writeData ();	}
void Cpu::sty () noexcept	{	data = y;				writeData ();	}

void Cpu::tax () noexcept	{	flags.setNZ ( x = accumulator );		interruptsAndNextOpcode ();	}
void Cpu::tay () noexcept	{	flags.setNZ ( y = accumulator );		interruptsAndNextOpcode ();	}
void Cpu::tsx () noexcept	{	flags.setNZ ( x = stackPointer );		interruptsAndNextOpcode ();	}
void Cpu::txa () noexcept	{	flags.setNZ ( accumulator = x );		interruptsAndNextOpcode ();	}
void Cpu::txs () noexcept	{	stackPointer = x;						interruptsAndNextOpcode ();	}
void Cpu::tya () noexcept	{	flags.setNZ ( accumulator = y );		interruptsAndNextOpcode ();	}

void Cpu::pha () noexcept	{	push ( accumulator );	}
void Cpu::pla () noexcept	{	flags.setNZ ( accumulator = pop () );	}

void Cpu::adc () noexcept	{	doAdc ();								interruptsAndNextOpcode ();	}
void Cpu::sbc () noexcept	{	doSbc ();								interruptsAndNextOpcode ();	}

void Cpu::andA () noexcept	{	flags.setNZ ( accumulator &= data );	interruptsAndNextOpcode ();	}
void Cpu::eor () noexcept	{	flags.setNZ ( accumulator ^= data );	interruptsAndNextOpcode ();	}
void Cpu::ora () noexcept	{	flags.setNZ ( accumulator |= data );	interruptsAndNextOpcode ();	}

void Cpu::cmp () noexcept	{	compare ( accumulator );	}
void Cpu::cpx () noexcept	{	compare ( x );				}
void Cpu::cpy () noexcept	{	compare ( y );				}

// All instructions that change memory write the old value back first
void Cpu::inc () noexcept	{	writeData ();	flags.setNZ ( ++data );	}
void Cpu::dec () noexcept	{	writeData ();	flags.setNZ ( --data );	}

void Cpu::inx () noexcept	{	flags.setNZ ( ++x );					interruptsAndNextOpcode ();	}
void Cpu::iny () noexcept	{	flags.setNZ ( ++y );					interruptsAndNextOpcode ();	}
void Cpu::dex () noexcept	{	flags.setNZ ( --x );					interruptsAndNextOpcode ();	}
void Cpu::dey () noexcept	{	flags.setNZ ( --y );					interruptsAndNextOpcode ();	}

void Cpu::bcc () noexcept	{	branch ( ! flags.getC () );	}
void Cpu::bcs () noexcept	{	branch ( flags.getC () );	}
void Cpu::beq () noexcept	{	branch ( flags.getZ () );	}
void Cpu::bne () noexcept	{	branch ( ! flags.getZ () );	}
void Cpu::bmi () noexcept	{	branch ( flags.getN () );	}
void Cpu::bpl () noexcept	{	branch ( ! flags.getN () );	}
void Cpu::bvc () noexcept	{	updateOverflow ( 1 );	branch ( ! flags.getV () );	}
void Cpu::bvs () noexcept	{	updateOverflow ( 1 );	branch ( flags.getV () );	}

void Cpu::clc () noexcept	{	flags.setC ( false );					interruptsAndNextOpcode ();	}
void Cpu::sec () noexcept	{	flags.setC ( true );					interruptsAndNextOpcode ();	}
void Cpu::cld () noexcept	{	flags.setD ( false );					interruptsAndNextOpcode ();	}
void Cpu::sed () noexcept	{	flags.setD ( true );					interruptsAndNextOpcode ();	}
void Cpu::clv () noexcept	{	updateOverflow ( 0 );	flags.setV ( false );	interruptsAndNextOpcode ();	}
//-----------------------------------------------------------------------------

void Cpu::cli () noexcept
{
	flags.setI ( false );
	calculateInterruptTriggerCycle ();
	interruptsAndNextOpcode ();
}
//-----------------------------------------------------------------------------

void Cpu::sei () noexcept
{
	flags.setI ( true );
	interruptsAndNextOpcode ();

	if ( ! isNmiPending && interruptCycle != noInterrupt )
		interruptCycle = noInterrupt;
}
//-----------------------------------------------------------------------------

void Cpu::bit () noexcept
{
	flags.setZ ( ( accumulator & data ) == 0 );
	flags.setN ( data & 0x80 );
	flags.setV ( data & 0x40 );
	interruptsAndNextOpcode ();
}
//-----------------------------------------------------------------------------

void Cpu::jump () noexcept
{
	programCounter = effectiveAddress;
	interruptsAndNextOpcode ();
}
//-----------------------------------------------------------------------------

void Cpu::jmp () noexcept
{
	constexpr auto	jmpLength = 3;		// bytes and cycles

	const auto	isLoop = effectiveAddress == uint16_t ( programCounter - jmpLength );

	jump ();

	// JMP to itself: nothing changes until an interrupt comes. Only reading the I/O area could do something
	if ( isLoop && cycle == firstCycle ( JMPw ) && interruptCycle == noInterrupt && ( effectiveAddress & 0xF000 ) != 0xD000 )
		eventScheduler.skipRounds ( jmpLength );
}
//-----------------------------------------------------------------------------

// The I flag is back three cycles before the end, early enough for an interrupt right after RTI
void Cpu::rti () noexcept
{
	programCounter = effectiveAddress;
	interruptsAndNextOpcode ();
}
//-----------------------------------------------------------------------------

void Cpu::rts () noexcept
{
	cpuRead ( effectiveAddress );
	programCounter = effectiveAddress;
	programCounter++;
}
//-----------------------------------------------------------------------------

void Cpu::asl () noexcept
{
	writeData ();
	flags.setC ( data & 0x80 );
	flags.setNZ ( data <<= 1 );
}
//-----------------------------------------------------------------------------

void Cpu::aslA () noexcept
{
	flags.setC ( accumulator & 0x80 );
	flags.setNZ ( accumulator <<= 1 );
	interruptsAndNextOpcode ();
}
//-----------------------------------------------------------------------------

void Cpu::lsr () noexcept
{
	writeData ();
	flags.setC ( data & 0x01 );
	flags.setNZ ( data >>= 1 );
}
//-----------------------------------------------------------------------------

void Cpu::lsrA () noexcept
{
	flags.setC ( accumulator & 0x01 );
	flags.setNZ ( accumulator >>= 1 );
	interruptsAndNextOpcode ();
}
//-----------------------------------------------------------------------------

void Cpu::rol () noexcept
{
	const auto	newC = uint8_t ( data & 0x80 );

	writeData ();
	data <<= 1;

	if ( flags.getC () )
		data |= 0x01;

	flags.setNZ ( data );
	flags.setC ( newC );
}
//-----------------------------------------------------------------------------

void Cpu::rolA () noexcept
{
	const auto	newC = uint8_t ( accumulator & 0x80 );

	accumulator <<= 1;

	if ( flags.getC () )
		accumulator |= 0x01;

	flags.setNZ ( accumulator );
	flags.setC ( newC );
	interruptsAndNextOpcode ();
}
//-----------------------------------------------------------------------------

void Cpu::ror () noexcept
{
	const auto	newC = uint8_t ( data & 0x01 );

	writeData ();
	data >>= 1;

	if ( flags.getC () )
		data |= 0x80;

	flags.setNZ ( data );
	flags.setC ( newC );
}
//-----------------------------------------------------------------------------

void Cpu::rorA () noexcept
{
	const auto	newC = uint8_t ( accumulator & 0x01 );

	accumulator >>= 1;

	if ( flags.getC () )
		accumulator |= 0x80;

	flags.setNZ ( accumulator );
	flags.setC ( newC );
	interruptsAndNextOpcode ();
}
//-----------------------------------------------------------------------------

// AND, then the carry is the same as N
void Cpu::anc () noexcept
{
	flags.setNZ ( accumulator &= data );
	flags.setC ( flags.getN () );
	interruptsAndNextOpcode ();
}
//-----------------------------------------------------------------------------

// A = ( A | magic ) & X & value, also known as XAA. See http://visual6502.org/wiki/index.php?title=6502_Opcode_8B_(XAA,_ANE)
void Cpu::ane () noexcept
{
	flags.setNZ ( accumulator = ( accumulator | aneMagic ) & x & data );
	interruptsAndNextOpcode ();
}
//-----------------------------------------------------------------------------

// AND, then ROR A with its own idea of C and V. Decimal mode corrects the result
void Cpu::arr () noexcept
{
	const auto	value = uint8_t ( data & accumulator );

	accumulator = value >> 1;

	if ( flags.getC () )
		accumulator |= 0x80;

	if ( flags.getD () )
	{
		flags.setN ( flags.getC () );
		flags.setZ ( accumulator == 0 );
		flags.setV ( ( value ^ accumulator ) & 0x40 );

		if ( ( value & 0x0F ) + ( value & 0x01 ) > 5 )
			accumulator = ( accumulator & 0xF0 ) | ( ( accumulator + 6 ) & 0x0F );

		flags.setC ( ( ( value + ( value & 0x10 ) ) & 0x1F0 ) > 0x50 );

		if ( flags.getC () )
			accumulator += 0x60;
	}
	else
	{
		flags.setNZ ( accumulator );
		flags.setC ( accumulator & 0x40 );
		flags.setV ( ( accumulator & 0x40 ) ^ ( ( accumulator & 0x20 ) << 1 ) );
	}

	interruptsAndNextOpcode ();
}
//-----------------------------------------------------------------------------

// AND, then LSR A. Also known as ALR
void Cpu::asr () noexcept
{
	accumulator &= data;
	flags.setC ( accumulator & 0x01 );
	flags.setNZ ( accumulator >>= 1 );
	interruptsAndNextOpcode ();
}
//-----------------------------------------------------------------------------

// DEC, then CMP. Also known as DCM
void Cpu::dcp () noexcept
{
	writeData ();
	data--;

	const auto	difference = uint16_t ( uint16_t ( accumulator ) - data );

	flags.setNZ ( uint8_t ( difference ) );
	flags.setC ( difference < 0x100 );
}
//-----------------------------------------------------------------------------

// INC, then SBC. Also known as INS
void Cpu::isb () noexcept
{
	writeData ();
	data++;
	doSbc ();
}
//-----------------------------------------------------------------------------

// A, X and SP = memory & SP
void Cpu::las () noexcept
{
	flags.setNZ ( data &= stackPointer );
	accumulator = data;
	x = data;
	stackPointer = data;
	interruptsAndNextOpcode ();
}
//-----------------------------------------------------------------------------

// LDA and LDX
void Cpu::lax () noexcept
{
	flags.setNZ ( accumulator = x = data );
	interruptsAndNextOpcode ();
}
//-----------------------------------------------------------------------------

// A and X = ( A | magic ) & value. Also known as OAL
void Cpu::lxa () noexcept
{
	flags.setNZ ( x = ( accumulator = ( data & ( accumulator | lxaMagic ) ) ) );
	interruptsAndNextOpcode ();
}
//-----------------------------------------------------------------------------

// ROL, then AND
void Cpu::rla () noexcept
{
	const auto	newC = uint8_t ( data & 0x80 );

	writeData ();
	data <<= 1;

	if ( flags.getC () )
		data |= 0x01;

	flags.setC ( newC );
	flags.setNZ ( accumulator &= data );
}
//-----------------------------------------------------------------------------

// ROR, then ADC
void Cpu::rra () noexcept
{
	const auto	newC = uint8_t ( data & 0x01 );

	writeData ();
	data >>= 1;

	if ( flags.getC () )
		data |= 0x80;

	flags.setC ( newC );
	doAdc ();
}
//-----------------------------------------------------------------------------

// Stores A & X, leaves the flags alone. Also known as AXS
void Cpu::sax () noexcept
{
	data = accumulator & x;
	writeData ();
}
//-----------------------------------------------------------------------------

// X = ( A & X ) - value, without the carry. Sets the flags like CMP
void Cpu::sbx () noexcept
{
	const auto	difference = unsigned ( ( x & accumulator ) - data );

	flags.setNZ ( x = difference & 0xFF );
	flags.setC ( difference < 0x100 );
	interruptsAndNextOpcode ();
}
//-----------------------------------------------------------------------------

// Stores A & X & ( high byte + 1 ). Also known as AXA
void Cpu::sha () noexcept
{
	data = x & accumulator;
	storeWithHighByte ();
}
//-----------------------------------------------------------------------------

// SP = A & X, then like SHA. Also known as TAS
void Cpu::shs () noexcept
{
	stackPointer = accumulator & x;
	data = stackPointer;
	storeWithHighByte ();
}
//-----------------------------------------------------------------------------

// Stores X & ( high byte + 1 ). Also known as XAS
void Cpu::shx () noexcept
{
	data = x;
	storeWithHighByte ();
}
//-----------------------------------------------------------------------------

// Stores Y & ( high byte + 1 ). Also known as SAY
void Cpu::shy () noexcept
{
	data = y;
	storeWithHighByte ();
}
//-----------------------------------------------------------------------------

// ASL, then ORA. Also known as ASO
void Cpu::slo () noexcept
{
	writeData ();
	flags.setC ( data & 0x80 );
	data <<= 1;
	flags.setNZ ( accumulator |= data );
}
//-----------------------------------------------------------------------------

// LSR, then EOR. Also known as LSE
void Cpu::sre () noexcept
{
	writeData ();
	flags.setC ( data & 0x01 );
	data >>= 1;
	flags.setNZ ( accumulator ^= data );
}
//-----------------------------------------------------------------------------

// Known as HLT or JAM, the real CPU locks up for good. This cycle repeats forever, so ours can't touch anything either
void Cpu::invalidOpcode () noexcept
{
	jammed = true;
	cycle--;
}
//-----------------------------------------------------------------------------

template <void ( Cpu::*function ) ()>
constexpr Cpu::Access Cpu::getAccess () noexcept
{
	auto isOneOf = [] ( const auto... functions )	{	return ( ( function == functions ) || ... );	};

	if ( isOneOf ( &Cpu::pushHighPC, &Cpu::pushLowPC, &Cpu::brkPushLowPC, &Cpu::pushSR, &Cpu::pha,
				   &Cpu::popLowPC, &Cpu::popHighPC, &Cpu::popSR, &Cpu::pla,
				   &Cpu::wasteCycle, &Cpu::fetchLowPointerX, &Cpu::fetchLowVector, &Cpu::fetchHighVector, &Cpu::invalidOpcode ) )
		return Access::memory;

	if ( isOneOf ( &Cpu::sha, &Cpu::shs, &Cpu::shx, &Cpu::shy ) )
		return Access::changedAddress;

	if ( isOneOf ( &Cpu::fetchLowEffAddr, &Cpu::fetchHighEffAddr, &Cpu::fetchHighEffAddrY, &Cpu::fetchHighEffAddrYForRead ) )
		return Access::pointer;

	if ( isOneOf ( &Cpu::throwAwayRead, &Cpu::readData, &Cpu::writeData, &Cpu::fixBranch, &Cpu::jmp, &Cpu::rti, &Cpu::rts,
				   &Cpu::sta, &Cpu::stx, &Cpu::sty, &Cpu::sax,
				   &Cpu::asl, &Cpu::lsr, &Cpu::rol, &Cpu::ror, &Cpu::inc, &Cpu::dec,
				   &Cpu::dcp, &Cpu::isb, &Cpu::rla, &Cpu::rra, &Cpu::slo, &Cpu::sre ) )
		return Access::effectiveAddress;

	return Access::programCounter;
}
//-----------------------------------------------------------------------------

/**
* The CPU reads or writes in every cycle, and RDY only stops it at a read. All instructions start with
* reads, their writes come at the end
*/
constexpr Cpu::Cycles Cpu::buildCycles () noexcept
{
	Cycles	table;

	for ( auto i = 0u; i < 0x100; ++i )
	{
		const auto	opcode = withoutDuplicates ( uint8_t ( i ) );

		auto	next = size_t ( i ) << 3;
		auto	readsData = false;
		auto	hasMode = true;
		auto	hasInstruction = true;

		// The cycles of the addressing mode
		switch ( opcode )
		{
			// Implied, accumulator
			case ASLn: case CLCn: case CLDn: case CLIn: case CLVn: case DEXn: case DEYn: case INXn:
			case INYn: case LSRn: case NOPn: case PHAn: case PHPn: case PLAn: case PLPn: case ROLn:
			case RORn: case SECn: case SEDn: case SEIn: case TAXn: case TAYn: case TSXn: case TXAn:
			case TXSn: case TYAn:
				table[ next++ ] = read<&Cpu::throwAwayFetch> ();
				break;

			// Immediate, relative
			case ADCb: case ANDb: case ANCb: case ANEb: case ASRb: case ARRb: case BCCr: case BCSr:
			case BEQr: case BMIr: case BNEr: case BPLr: case BRKn: case BVCr: case BVSr: case CMPb:
			case CPXb: case CPYb: case EORb: case LDAb: case LDXb: case LDYb: case LXAb: case NOPb:
			case ORAb: case SBCb: case SBXb: case RTIn: case RTSn:
				table[ next++ ] = read<&Cpu::fetchDataByte> ();
				break;

			// Zero page
			case ADCz: case ANDz: case BITz: case CMPz: case CPXz: case CPYz: case EORz: case LAXz:
			case LDAz: case LDXz: case LDYz: case ORAz: case NOPz: case SBCz:
			case ASLz: case DCPz: case DECz: case INCz: case ISBz: case LSRz: case ROLz: case RORz:
			case SREz: case SLOz: case RLAz: case RRAz:
				readsData = true;
				[[ fallthrough ]];
			case SAXz: case STAz: case STXz: case STYz:
				table[ next++ ] = read<&Cpu::fetchLowAddr> ();
				break;

			// Zero page,X. Reads from the address without the index in between
			case ADCzx: case ANDzx: case CMPzx: case EORzx: case LDAzx: case LDYzx: case NOPzx: case ORAzx:
			case SBCzx:
			case ASLzx: case DCPzx: case DECzx: case INCzx: case ISBzx: case LSRzx: case RLAzx: case ROLzx:
			case RORzx: case RRAzx: case SLOzx: case SREzx:
				readsData = true;
				[[ fallthrough ]];
			case STAzx: case STYzx:
				table[ next++ ] = read<&Cpu::fetchLowAddrX> ();
				table[ next++ ] = read<&Cpu::wasteCycle, &Cpu::readWithoutX> ();
				break;

			// Zero page,Y
			case LDXzy: case LAXzy:
				readsData = true;
				[[ fallthrough ]];
			case STXzy: case SAXzy:
				table[ next++ ] = read<&Cpu::fetchLowAddrY> ();
				table[ next++ ] = read<&Cpu::wasteCycle, &Cpu::readWithoutY> ();
				break;

			// Absolute
			case ADCa: case ANDa: case BITa: case CMPa: case CPXa: case CPYa: case EORa: case LAXa:
			case LDAa: case LDXa: case LDYa: case NOPa: case ORAa: case SBCa:
			case ASLa: case DCPa: case DECa: case INCa: case ISBa: case LSRa: case ROLa: case RORa:
			case SLOa: case SREa: case RLAa: case RRAa:
				readsData = true;
				[[ fallthrough ]];
			case JMPw: case SAXa: case STAa: case STXa: case STYa:
				table[ next++ ] = read<&Cpu::fetchLowAddr> ();
				table[ next++ ] = read<&Cpu::fetchHighAddr> ();
				break;

			case JSRw:
				table[ next++ ] = read<&Cpu::fetchLowAddr> ();
				break;

			// Absolute,X. Reading skips throwAwayRead () when the address is right already
			case ADCax: case ANDax: case CMPax: case EORax: case LDAax: case LDYax: case NOPax: case ORAax:
			case SBCax:
				readsData = true;
				table[ next++ ] = read<&Cpu::fetchLowAddr> ();
				table[ next++ ] = read<&Cpu::fetchHighAddrXForRead> ();
				table[ next++ ] = read<&Cpu::throwAwayRead> ();
				break;

			// Writing never does
			case ASLax: case DCPax: case DECax: case INCax: case ISBax: case LSRax: case RLAax: case ROLax:
			case RORax: case RRAax: case SLOax: case SREax:
				readsData = true;
				[[ fallthrough ]];
			case SHYax: case STAax:
				table[ next++ ] = read<&Cpu::fetchLowAddr> ();
				table[ next++ ] = read<&Cpu::fetchHighAddrX> ();
				table[ next++ ] = read<&Cpu::throwAwayRead> ();
				break;

			// Absolute,Y
			case ADCay: case ANDay: case CMPay: case EORay: case LASay: case LAXay: case LDAay: case LDXay:
			case ORAay: case SBCay:
				readsData = true;
				table[ next++ ] = read<&Cpu::fetchLowAddr> ();
				table[ next++ ] = read<&Cpu::fetchHighAddrYForRead> ();
				table[ next++ ] = read<&Cpu::throwAwayRead> ();
				break;

			case DCPay: case ISBay: case RLAay: case RRAay: case SLOay: case SREay:
				readsData = true;
				[[ fallthrough ]];
			case SHAay: case SHSay: case SHXay: case STAay:
				table[ next++ ] = read<&Cpu::fetchLowAddr> ();
				table[ next++ ] = read<&Cpu::fetchHighAddrY> ();
				table[ next++ ] = read<&Cpu::throwAwayRead> ();
				break;

			// Indirect
			case JMPi:
				table[ next++ ] = read<&Cpu::fetchLowPointer> ();
				table[ next++ ] = read<&Cpu::fetchHighPointer> ();
				table[ next++ ] = read<&Cpu::fetchLowEffAddr> ();
				table[ next++ ] = read<&Cpu::fetchHighEffAddr> ();
				break;

			// (Zero page,X)
			case ADCix: case ANDix: case CMPix: case EORix: case LAXix: case LDAix: case ORAix: case SBCix:
			case DCPix: case ISBix: case SLOix: case SREix: case RLAix: case RRAix:
				readsData = true;
				[[ fallthrough ]];
			case SAXix: case STAix:
				table[ next++ ] = read<&Cpu::fetchLowPointer> ();
				table[ next++ ] = read<&Cpu::fetchLowPointerX, &Cpu::readPointerWithoutX> ();
				table[ next++ ] = read<&Cpu::fetchLowEffAddr> ();
				table[ next++ ] = read<&Cpu::fetchHighEffAddr> ();
				break;

			// (Zero page),Y
			case ADCiy: case ANDiy: case CMPiy: case EORiy: case LAXiy: case LDAiy: case ORAiy: case SBCiy:
				readsData = true;
				table[ next++ ] = read<&Cpu::fetchLowPointer> ();
				table[ next++ ] = read<&Cpu::fetchLowEffAddr> ();
				table[ next++ ] = read<&Cpu::fetchHighEffAddrYForRead> ();
				table[ next++ ] = read<&Cpu::throwAwayRead> ();
				break;

			case DCPiy: case ISBiy: case RLAiy: case RRAiy: case SLOiy: case SREiy:
				readsData = true;
				[[ fallthrough ]];
			case SHAiy: case STAiy:
				table[ next++ ] = read<&Cpu::fetchLowPointer> ();
				table[ next++ ] = read<&Cpu::fetchLowEffAddr> ();
				table[ next++ ] = read<&Cpu::fetchHighEffAddrY> ();
				table[ next++ ] = read<&Cpu::throwAwayRead> ();
				break;

			default:
				hasMode = false;
				break;
		}

		if ( readsData )
			table[ next++ ] = read<&Cpu::readData> ();

		// The cycles of the instruction
		switch ( opcode )
		{
			case ADCz: case ADCzx: case ADCa: case ADCax: case ADCay: case ADCix: case ADCiy: case ADCb:
				table[ next++ ] = read<&Cpu::adc> ();
				break;

			case ANCb:
				table[ next++ ] = read<&Cpu::anc> ();
				break;

			case ANDz: case ANDzx: case ANDa: case ANDax: case ANDay: case ANDix: case ANDiy: case ANDb:
				table[ next++ ] = read<&Cpu::andA> ();
				break;

			case ANEb:
				table[ next++ ] = read<&Cpu::ane> ();
				break;

			case ARRb:
				table[ next++ ] = read<&Cpu::arr> ();
				break;

			case ASLn:
				table[ next++ ] = read<&Cpu::aslA> ();
				break;

			case ASLz: case ASLzx: case ASLa: case ASLax:
				table[ next++ ] = write<&Cpu::asl> ();
				table[ next++ ] = write<&Cpu::writeData> ();
				break;

			case ASRb:
				table[ next++ ] = read<&Cpu::asr> ();
				break;

			case BCCr:
				table[ next++ ] = read<&Cpu::bcc> ();
				table[ next++ ] = read<&Cpu::fixBranch> ();
				break;

			case BCSr:
				table[ next++ ] = read<&Cpu::bcs> ();
				table[ next++ ] = read<&Cpu::fixBranch> ();
				break;

			case BEQr:
				table[ next++ ] = read<&Cpu::beq> ();
				table[ next++ ] = read<&Cpu::fixBranch> ();
				break;

			case BITz: case BITa:
				table[ next++ ] = read<&Cpu::bit> ();
				break;

			case BMIr:
				table[ next++ ] = read<&Cpu::bmi> ();
				table[ next++ ] = read<&Cpu::fixBranch> ();
				break;

			case BNEr:
				table[ next++ ] = read<&Cpu::bne> ();
				table[ next++ ] = read<&Cpu::fixBranch> ();
				break;

			case BPLr:
				table[ next++ ] = read<&Cpu::bpl> ();
				table[ next++ ] = read<&Cpu::fixBranch> ();
				break;

			// Also runs for interrupts, and initialize () starts with its last cycle
			case BRKn:
				table[ next++ ] = write<&Cpu::pushHighPC> ();
				table[ next++ ] = write<&Cpu::brkPushLowPC> ();
				table[ next++ ] = write<&Cpu::pushSR> ();
				table[ next++ ] = read<&Cpu::fetchLowVector> ();
				table[ next++ ] = read<&Cpu::fetchHighVector> ();
				table[ next++ ] = read<&Cpu::fetchNextOpcode> ();
				break;

			case BVCr:
				table[ next++ ] = read<&Cpu::bvc> ();
				table[ next++ ] = read<&Cpu::fixBranch> ();
				break;

			case BVSr:
				table[ next++ ] = read<&Cpu::bvs> ();
				table[ next++ ] = read<&Cpu::fixBranch> ();
				break;

			case CLCn:
				table[ next++ ] = read<&Cpu::clc> ();
				break;

			case CLDn:
				table[ next++ ] = read<&Cpu::cld> ();
				break;

			case CLIn:
				table[ next++ ] = read<&Cpu::cli> ();
				break;

			case CLVn:
				table[ next++ ] = read<&Cpu::clv> ();
				break;

			case CMPz: case CMPzx: case CMPa: case CMPax: case CMPay: case CMPix: case CMPiy: case CMPb:
				table[ next++ ] = read<&Cpu::cmp> ();
				break;

			case CPXz: case CPXa: case CPXb:
				table[ next++ ] = read<&Cpu::cpx> ();
				break;

			case CPYz: case CPYa: case CPYb:
				table[ next++ ] = read<&Cpu::cpy> ();
				break;

			case DCPz: case DCPzx: case DCPa: case DCPax: case DCPay: case DCPix: case DCPiy:
				table[ next++ ] = write<&Cpu::dcp> ();
				table[ next++ ] = write<&Cpu::writeData> ();
				break;

			case DECz: case DECzx: case DECa: case DECax:
				table[ next++ ] = write<&Cpu::dec> ();
				table[ next++ ] = write<&Cpu::writeData> ();
				break;

			case DEXn:
				table[ next++ ] = read<&Cpu::dex> ();
				break;

			case DEYn:
				table[ next++ ] = read<&Cpu::dey> ();
				break;

			case EORz: case EORzx: case EORa: case EORax: case EORay: case EORix: case EORiy: case EORb:
				table[ next++ ] = read<&Cpu::eor> ();
				break;

			case INCz: case INCzx: case INCa: case INCax:
				table[ next++ ] = write<&Cpu::inc> ();
				table[ next++ ] = write<&Cpu::writeData> ();
				break;

			case INXn:
				table[ next++ ] = read<&Cpu::inx> ();
				break;

			case INYn:
				table[ next++ ] = read<&Cpu::iny> ();
				break;

			case ISBz: case ISBzx: case ISBa: case ISBax: case ISBay: case ISBix: case ISBiy:
				table[ next++ ] = write<&Cpu::isb> ();
				table[ next++ ] = write<&Cpu::writeData> ();
				break;

			// Reads the target's high byte only when the return address is on the stack
			case JSRw:
				table[ next++ ] = read<&Cpu::wasteCycle, &Cpu::readStack> ();
				table[ next++ ] = write<&Cpu::pushHighPC> ();
				table[ next++ ] = write<&Cpu::pushLowPC> ();
				table[ next++ ] = read<&Cpu::fetchHighAddr> ();
				[[ fallthrough ]];
			case JMPw: case JMPi:
				table[ next++ ] = read<&Cpu::jmp, &Cpu::jump> ();
				break;

			case LASay:
				table[ next++ ] = read<&Cpu::las> ();
				break;

			case LAXz: case LAXzy: case LAXa: case LAXay: case LAXix: case LAXiy:
				table[ next++ ] = read<&Cpu::lax> ();
				break;

			case LDAz: case LDAzx: case LDAa: case LDAax: case LDAay: case LDAix: case LDAiy: case LDAb:
				table[ next++ ] = read<&Cpu::lda> ();
				break;

			case LDXz: case LDXzy: case LDXa: case LDXay: case LDXb:
				table[ next++ ] = read<&Cpu::ldx> ();
				break;

			case LDYz: case LDYzx: case LDYa: case LDYax: case LDYb:
				table[ next++ ] = read<&Cpu::ldy> ();
				break;

			case LSRn:
				table[ next++ ] = read<&Cpu::lsrA> ();
				break;

			case LSRz: case LSRzx: case LSRa: case LSRax:
				table[ next++ ] = write<&Cpu::lsr> ();
				table[ next++ ] = write<&Cpu::writeData> ();
				break;

			case LXAb:
				table[ next++ ] = read<&Cpu::lxa> ();
				break;

			case NOPn: case NOPb: case NOPz: case NOPzx: case NOPa: case NOPax:
				break;

			case ORAz: case ORAzx: case ORAa: case ORAax: case ORAay: case ORAix: case ORAiy: case ORAb:
				table[ next++ ] = read<&Cpu::ora> ();
				break;

			case PHAn:
				table[ next++ ] = write<&Cpu::pha> ();
				break;

			case PHPn:
				table[ next++ ] = write<&Cpu::pushSR> ();
				break;

			// The wasted cycles of the next four read from the stack
			case PLAn:
				table[ next++ ] = read<&Cpu::wasteCycle, &Cpu::readStack> ();
				table[ next++ ] = read<&Cpu::pla> ();
				break;

			case PLPn:
				table[ next++ ] = read<&Cpu::wasteCycle, &Cpu::readStack> ();
				table[ next++ ] = read<&Cpu::popSR> ();
				break;

			case RTIn:
				table[ next++ ] = read<&Cpu::wasteCycle, &Cpu::readStack> ();
				table[ next++ ] = read<&Cpu::popSR> ();
				table[ next++ ] = read<&Cpu::popLowPC> ();
				table[ next++ ] = read<&Cpu::popHighPC> ();
				table[ next++ ] = read<&Cpu::rti> ();
				break;

			case RTSn:
				table[ next++ ] = read<&Cpu::wasteCycle, &Cpu::readStack> ();
				table[ next++ ] = read<&Cpu::popLowPC> ();
				table[ next++ ] = read<&Cpu::popHighPC> ();
				table[ next++ ] = read<&Cpu::rts> ();
				break;

			case RLAz: case RLAzx: case RLAa: case RLAax: case RLAay: case RLAix: case RLAiy:
				table[ next++ ] = write<&Cpu::rla> ();
				table[ next++ ] = write<&Cpu::writeData> ();
				break;

			case ROLn:
				table[ next++ ] = read<&Cpu::rolA> ();
				break;

			case ROLz: case ROLzx: case ROLa: case ROLax:
				table[ next++ ] = write<&Cpu::rol> ();
				table[ next++ ] = write<&Cpu::writeData> ();
				break;

			case RORn:
				table[ next++ ] = read<&Cpu::rorA> ();
				break;

			case RORz: case RORzx: case RORa: case RORax:
				table[ next++ ] = write<&Cpu::ror> ();
				table[ next++ ] = write<&Cpu::writeData> ();
				break;

			case RRAz: case RRAzx: case RRAa: case RRAax: case RRAay: case RRAix: case RRAiy:
				table[ next++ ] = write<&Cpu::rra> ();
				table[ next++ ] = write<&Cpu::writeData> ();
				break;

			case SAXz: case SAXzy: case SAXa: case SAXix:
				table[ next++ ] = write<&Cpu::sax> ();
				break;

			case SBCz: case SBCzx: case SBCa: case SBCax: case SBCay: case SBCix: case SBCiy: case SBCb:
				table[ next++ ] = read<&Cpu::sbc> ();
				break;

			case SBXb:
				table[ next++ ] = read<&Cpu::sbx> ();
				break;

			case SECn:
				table[ next++ ] = read<&Cpu::sec> ();
				break;

			case SEDn:
				table[ next++ ] = read<&Cpu::sed> ();
				break;

			case SEIn:
				table[ next++ ] = read<&Cpu::sei> ();
				break;

			case SHAay: case SHAiy:
				table[ next++ ] = write<&Cpu::sha> ();
				break;

			case SHSay:
				table[ next++ ] = write<&Cpu::shs> ();
				break;

			case SHXay:
				table[ next++ ] = write<&Cpu::shx> ();
				break;

			case SHYax:
				table[ next++ ] = write<&Cpu::shy> ();
				break;

			case SLOz: case SLOzx: case SLOa: case SLOax: case SLOay: case SLOix: case SLOiy:
				table[ next++ ] = write<&Cpu::slo> ();
				table[ next++ ] = write<&Cpu::writeData> ();
				break;

			case SREz: case SREzx: case SREa: case SREax: case SREay: case SREix: case SREiy:
				table[ next++ ] = write<&Cpu::sre> ();
				table[ next++ ] = write<&Cpu::writeData> ();
				break;

			case STAz: case STAzx: case STAa: case STAax: case STAay: case STAix: case STAiy:
				table[ next++ ] = write<&Cpu::sta> ();
				break;

			case STXz: case STXzy: case STXa:
				table[ next++ ] = write<&Cpu::stx> ();
				break;

			case STYz: case STYzx: case STYa:
				table[ next++ ] = write<&Cpu::sty> ();
				break;

			case TAXn:
				table[ next++ ] = read<&Cpu::tax> ();
				break;

			case TAYn:
				table[ next++ ] = read<&Cpu::tay> ();
				break;

			case TSXn:
				table[ next++ ] = read<&Cpu::tsx> ();
				break;

			case TXAn:
				table[ next++ ] = read<&Cpu::txa> ();
				break;

			case TXSn:
				table[ next++ ] = read<&Cpu::txs> ();
				break;

			case TYAn:
				table[ next++ ] = read<&Cpu::tya> ();
				break;

			default:
				hasInstruction = false;
				break;
		}

		if ( ! hasMode || ! hasInstruction )
			table[ next++ ] = read<&Cpu::invalidOpcode> ();

		table[ next ] = read<&Cpu::interruptsAndNextOpcode> ();
	}

	return table;
}
//-----------------------------------------------------------------------------

constexpr Cpu::CycleTable Cpu::buildCycleTable ( const bool isForFast ) noexcept
{
	const auto	cycles = buildCycles ();
	CycleTable	table;

	for ( auto i = size_t ( 0 ); i < table.size (); ++i )
		table[ i ] = isForFast ? cycles[ i ].fast : cycles[ i ].slow;

	return table;
}
//-----------------------------------------------------------------------------

constinit const Cpu::CycleTable	Cpu::cycleTable = buildCycleTable ( false );
constinit const Cpu::CycleTable	Cpu::fastCycleTable = buildCycleTable ( true );
//-----------------------------------------------------------------------------

}
