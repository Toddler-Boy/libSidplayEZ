/*
* This file is part of libUltra64
*
* Copyright 2026 Michael Hartmann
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

#include "Reu.h"

#include <algorithm>
#include <bit>
#include <cassert>
#include <utility>

#include "../Machine.h"

namespace libUltra64::c64
{

// Status
constexpr uint8_t	interruptPending = 0x80;
constexpr uint8_t	endOfBlock = 0x40;
constexpr uint8_t	verifyError = 0x20;
constexpr uint8_t	bigChips = 0x10;		// 256k and more

// Command
constexpr uint8_t	executeCommand = 0x80;
constexpr uint8_t	autoload = 0x20;
constexpr uint8_t	withoutTrigger = 0x10;	// right away, not after a write to $FF00

// Address control
constexpr uint8_t	fixedC64Address = 0x80;
constexpr uint8_t	fixedReuAddress = 0x40;

// Registers
enum ReuRegister : uint8_t
{
	statusRegister,
	commandRegister,
	c64AddressLow,
	c64AddressHigh,
	reuAddressLow,
	reuAddressHigh,
	reuAddressBank,
	lengthLow,
	lengthHigh,
	interruptMaskRegister,
	addressControlRegister,
};

constexpr uint16_t	registerMask = 0x1F;

// The chip only counts up to 512k by itself
constexpr auto	smallestCounter = size_t ( 512 ) << 10;

//-----------------------------------------------------------------------------

Reu::Reu ( Machine& _machine, const size_t size )
	: machine ( _machine )
	, memory ( size )
	, startEvent ( *this, &Reu::begin )
	, transferEvent ( *this, &Reu::transfer )
	, endEvent ( *this, &Reu::end )
{
	assert ( std::has_single_bit ( size ) && size <= maxSize );
}
//-----------------------------------------------------------------------------

void Reu::reset () noexcept
{
	std::ranges::fill ( memory, uint8_t ( 0 ) );

	counters = {};
	start = {};

	status = memory.size () >= size_t ( 256 ) << 10 ? bigChips : 0;
	command = withoutTrigger;
	interruptMask = 0;
	addressControl = 0;

	isActive = false;
	isIrqActive = false;
	isSwapRead = false;
	hasFailed = false;
	wasWriting = false;
	isReadLate = false;
	isFinishing = false;

	machine.getMemory ().setTrigger ( Mmu::Trigger::off );
}
//-----------------------------------------------------------------------------

// The registers show up again and again in the page, but a cartridge needs some room for its own things
bool Reu::answers ( const uint16_t address, const bool hasCartridge ) const noexcept
{
	return address >> 8 == 0xDF && ( ! hasCartridge || ( address & 0xFF ) <= registerMask );
}
//-----------------------------------------------------------------------------

uint8_t Reu::peek ( const uint16_t address ) noexcept
{
	switch ( address & registerMask )
	{
		case statusRegister:
		{
			const auto	value = status;

			status &= bigChips;
			updateIrq ();

			return value;
		}

		case commandRegister:			return command;
		case c64AddressLow:				return uint8_t ( counters.c64Address );
		case c64AddressHigh:			return uint8_t ( counters.c64Address >> 8 );
		case reuAddressLow:				return uint8_t ( counters.reuAddress );
		case reuAddressHigh:			return uint8_t ( counters.reuAddress >> 8 );

		// Bits without a line read as 1
		case reuAddressBank:			return uint8_t ( counters.reuAddress >> 16 | ~( ( std::max ( memory.size (), smallestCounter ) - 1 ) >> 16 ) );
		case lengthLow:					return uint8_t ( counters.length );
		case lengthHigh:				return uint8_t ( counters.length >> 8 );
		case interruptMaskRegister:		return interruptMask | 0x1F;
		case addressControlRegister:	return addressControl | 0x3F;
		default:						return 0xFF;
	}
}
//-----------------------------------------------------------------------------

// One half of an address or a length also brings back the other one from the start
void Reu::poke ( const uint16_t address, const uint8_t value ) noexcept
{
	if ( address >> 8 != 0xDF || isActive )
		return;

	auto setLow = [ value ] ( const uint16_t old )	{	return uint16_t ( ( old & 0xFF00 ) | value );	};
	auto setHigh = [ value ] ( const uint16_t old )	{	return uint16_t ( ( old & 0x00FF ) | value << 8 );	};

	auto setReuAddress = [ this ] ( const uint16_t low )
	{
		start.reuAddress = ( start.reuAddress & 0xFF0000 ) | low;
		counters.reuAddress = ( counters.reuAddress & 0xFF0000 ) | low;
	};

	switch ( address & registerMask )
	{
		case commandRegister:
			command = value;

			if ( ( command & executeCommand ) && ( command & withoutTrigger ) )
				execute ();
			else
				machine.getMemory ().setTrigger ( ( command & executeCommand ) ? Mmu::Trigger::armed : Mmu::Trigger::off );
			break;

		case c64AddressLow:		counters.c64Address = start.c64Address = setLow ( start.c64Address );		break;
		case c64AddressHigh:	counters.c64Address = start.c64Address = setHigh ( start.c64Address );		break;
		case reuAddressLow:		setReuAddress ( setLow ( uint16_t ( start.reuAddress ) ) );					break;
		case reuAddressHigh:	setReuAddress ( setHigh ( uint16_t ( start.reuAddress ) ) );				break;

		case reuAddressBank:
			start.reuAddress = ( start.reuAddress & 0xFFFF ) | uint32_t ( value ) << 16;
			counters.reuAddress = ( counters.reuAddress & 0xFFFF ) | uint32_t ( value ) << 16;
			break;

		case lengthLow:			counters.length = start.length = setLow ( start.length );					break;
		case lengthHigh:		counters.length = start.length = setHigh ( start.length );					break;

		case interruptMaskRegister:
			interruptMask = value & 0xE0;
			updateIrq ();
			break;

		case addressControlRegister:	addressControl = value & 0xC0;	break;
		default:						break;
	}
}
//-----------------------------------------------------------------------------

void Reu::trigger () noexcept
{
	if ( ! isActive )
		execute ();
}
//-----------------------------------------------------------------------------

void Reu::execute () noexcept
{
	isActive = true;

	command = uint8_t ( ( command & ~executeCommand ) | withoutTrigger );
	machine.getMemory ().setTrigger ( Mmu::Trigger::fired );

	// The CPU is still in the middle of its write
	machine.announceDma ();
	machine.getScheduler ().schedule ( startEvent, 0, EVENT_CLOCK_PHI1 );
}
//-----------------------------------------------------------------------------

void Reu::begin () noexcept
{
	machine.setDma ( true );
	isSwapRead = false;
	hasFailed = false;
	wasWriting = true;			// that was the CPU
	isReadLate = false;
	isFinishing = false;
	machine.getScheduler ().schedule ( transferEvent, 0, EVENT_CLOCK_PHI2 );
}
//-----------------------------------------------------------------------------

/**
* The video chip comes first. But in the cycle in which it asks for the bus, somebody who has just been writing goes on
*
* @return false = the REU has to wait
*/
bool Reu::hasBus () noexcept
{
	const auto	goesOn = std::exchange ( wasWriting, false );
	const auto	age = machine.getBusTakenAge () - ( machine.isBusTakenLate () ? 1 : 0 );

	isBusLate = goesOn && age == 0;

	return age < 0 || isBusLate || std::exchange ( isFinishing, false );
}
//-----------------------------------------------------------------------------

void Reu::transfer () noexcept
{
	// The video chip gives the others three more cycles
	constexpr auto	cyclesUntilTaken = 3;

	machine.getScheduler ().schedule ( transferEvent, 1 );

	auto&	mmu = machine.getMemory ();

	if ( ! hasBus () )
	{
		// The first half of a swap: it goes on until the video chip really takes the bus, or starts again after that
		if ( isSwapRead && machine.getBusTakenAge () < cyclesUntilTaken )
		{
			if ( isReadLate )
				swapC64 = read ( counters.c64Address );
			else
				isSwapRead = false;
		}
		return;
	}

	auto&	reuByte = memory[ counters.reuAddress & ( memory.size () - 1 ) ];

	const auto	address = counters.c64Address;
	const auto	isLast = counters.length == 1;

	switch ( getTransfer () )
	{
		case Transfer::toReu:
			reuByte = read ( address );
			break;

		case Transfer::toC64:
			// It doesn't work for the last one, that has to wait
			if ( isLast && isBusLate )
				return;

			mmu.writeDma ( address, reuByte );
			wasWriting = true;
			break;

		case Transfer::swap:
			if ( ! isSwapRead )
			{
				swapC64 = read ( address );
				swapReu = reuByte;
				isSwapRead = true;
				isReadLate = machine.getBusTakenAge () >= 0;

				// The last byte still gets through as a whole
				isFinishing = isLast && isReadLate;
				return;
			}

			mmu.writeDma ( address, swapReu );
			reuByte = swapC64;
			isSwapRead = false;
			wasWriting = true;
			break;

		case Transfer::verify:
		{
			const auto	isSame = read ( address ) == reuByte;

			// It notices an error too late, and has already looked at the next byte
			if ( hasFailed )
			{
				finish ( isLast && isSame ? verifyError | endOfBlock : verifyError );
				return;
			}

			if ( ! isSame )
			{
				countOn ();

				if ( isLast )
					finish ( verifyError | endOfBlock );
				else
					hasFailed = true;

				return;
			}
			break;
		}
	}

	countOn ();

	if ( isLast )
		finish ( endOfBlock );
}
//-----------------------------------------------------------------------------

// When the video chip is already asking for the bus, the chips in a C64C don't answer anymore
uint8_t Reu::read ( const uint16_t address ) const noexcept
{
	auto&	mmu = machine.getMemory ();

	return machine.getBusTakenAge () >= 0 && machine.isC64C () ? mmu.readRamBelowIo ( address ) : mmu.readDma ( address );
}
//-----------------------------------------------------------------------------

void Reu::countOn () noexcept
{
	if ( ! ( addressControl & fixedC64Address ) )
		++counters.c64Address;

	if ( ! ( addressControl & fixedReuAddress ) )
	{
		// Without the bits for that, it's back at the beginning
		const auto	mask = uint32_t ( std::max ( memory.size (), smallestCounter ) - 1 );
		counters.reuAddress = ( counters.reuAddress & ~mask ) | ( ( counters.reuAddress + 1 ) & mask );
	}

	// It stops at 1
	if ( counters.length != 1 )
		--counters.length;
}
//-----------------------------------------------------------------------------

void Reu::finish ( const uint8_t newStatus ) noexcept
{
	auto&	scheduler = machine.getScheduler ();

	scheduler.cancel ( transferEvent );
	scheduler.schedule ( endEvent, 0, EVENT_CLOCK_PHI1 );

	status |= newStatus;

	if ( command & autoload )
		counters = start;
}
//-----------------------------------------------------------------------------

void Reu::end () noexcept
{
	isActive = false;
	machine.getMemory ().setTrigger ( Mmu::Trigger::off );
	machine.setDma ( false );
	updateIrq ();
}
//-----------------------------------------------------------------------------

void Reu::updateIrq () noexcept
{
	const auto	isWanted = ( interruptMask & 0x80 ) && ( status & interruptMask & ( endOfBlock | verifyError ) );

	if ( isWanted )
		status |= interruptPending;

	if ( isWanted != isIrqActive )
	{
		isIrqActive = isWanted;
		machine.setIrq ( isIrqActive );
	}
}
//-----------------------------------------------------------------------------

}
