/*
* This file is part of libUltra64, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2012-2021 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2010 Antti Lankila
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

#include "Mmu.h"

#include <bit>
#include <utility>

#include "expansion/RamExpansion.h"
#include "IoArea.h"

namespace libUltra64::c64
{

// The REU can wait for a write to this one
constexpr uint16_t	triggerAddress = 0xFF00;

//-----------------------------------------------------------------------------

Mmu::Mmu ( EventScheduler& scheduler, IoArea& io ) noexcept
	: eventScheduler ( scheduler )
	, ioArea ( io )
{
	mapChunks ( 0, unsigned ( ram.size () ), ram.data () );

	updateVideoMap ();

	for ( auto page = size_t ( 0 ); page < writeMap.size (); ++page )
		updateWriteMap ( page );
}
//-----------------------------------------------------------------------------

void Mmu::reset () noexcept
{
	// The pattern after power-on: 2 bytes, 4 inverted ones, 2 bytes, and the other way round in every other 16k
	for ( auto i = size_t ( 0 ); i < ram.size (); ++i )
		ram[ i ] = ( ( ( i + 2 ) & 4 ) != 0 ) != ( ( i & 0x4000 ) != 0 ) ? 0xFF : 0x00;

	kernal.reset ();
	basic.reset ();

	cpuPort.reset ();
	updateMaps ();
	updateTapeLines ();
}
//-----------------------------------------------------------------------------

void Mmu::writeRam ( const uint16_t address, const uint8_t value ) noexcept
{
	if ( isWatched ( address >> 8 ) )
		changeRam ( address, value );
	else
		ram[ address ] = value;
}
//-----------------------------------------------------------------------------

void Mmu::writeRamWord ( const uint16_t address, const uint16_t value ) noexcept
{
	writeRam ( address, uint8_t ( value ) );
	writeRam ( uint16_t ( address + 1 ), uint8_t ( value >> 8 ) );
}
//-----------------------------------------------------------------------------

void Mmu::fillRam ( const uint16_t start, const uint8_t value, const size_t size ) noexcept
{
	for ( auto i = size_t ( 0 ); i < size; ++i )
		writeRam ( uint16_t ( start + i ), value );
}
//-----------------------------------------------------------------------------

void Mmu::copyToRam ( const uint16_t start, const uint8_t* const source, const size_t size ) noexcept
{
	for ( auto i = size_t ( 0 ); i < size; ++i )
		writeRam ( uint16_t ( start + i ), source[ i ] );
}
//-----------------------------------------------------------------------------

uint8_t Mmu::readOther ( const uint16_t address ) noexcept
{
	switch ( address )
	{
		case 0:		return cpuPort.readDirection ();
		case 1:		return cpuPort.readData ( eventScheduler.getTime ( EVENT_CLOCK_PHI2 ), tapeDevice && tapeDevice->isButtonDown () );
		default:	break;
	}

	if ( address >> 12 == 0xD )
		return ioArea.peek ( address );

	return cartridge && ( isLowRom ( address ) || isHighRom ( address ) ) ? cartridge->readRom ( address ) : getLastReadByte ();
}
//-----------------------------------------------------------------------------

bool Mmu::isHighRom ( const size_t address ) const noexcept
{
	switch ( slot.mode )
	{
		case Cartridge::Mode::rom16k:	return address >> 13 == 5;
		case Cartridge::Mode::ultimax:	return address >> 13 == 7;
		default:						return false;
	}
}
//-----------------------------------------------------------------------------

void Mmu::writeOther ( const uint16_t address, const uint8_t value ) noexcept
{
	if ( address == triggerAddress && trigger != Trigger::off )
	{
		// Some instructions write twice, but by then the CPU has lost the bus
		if ( trigger == Trigger::fired )
			return;

		// It only looks at the bus in the second half of a cycle, at 2 MHz the CPU can also write in the first one
		if ( eventScheduler.phase () == EVENT_CLOCK_PHI2 )
			ramExpansion->trigger ();
	}

	if ( isIoVisible () && address >> 12 == 0xD )
	{
		ioArea.poke ( address, value );
		return;
	}

	if ( ! isPort ( address ) )
	{
		const auto	isRam = ! isUltimax () || address < 0x1000;

		if ( isRam ? slot.wantsWrites && isLowRom ( address ) : isLowRom ( address ) || isHighRom ( address ) )
			cartridge->writeRom ( address, value );

		if ( ! isRam )
			return;

		changeRam ( address, value );
		return;
	}

	const auto	now = eventScheduler.getTime ( EVENT_CLOCK_PHI2 );

	if ( address == 0 )
		cpuPort.writeDirection ( value, now );
	else
		cpuPort.writeData ( value, now );

	updateMaps ();
	updateTapeLines ();

	// The CPU keeps the value to itself, the RAM gets what's on the bus
	changeRam ( address, getLastReadByte () );
}
//-----------------------------------------------------------------------------

void Mmu::changeRam ( const uint16_t address, const uint8_t value ) noexcept
{
	if ( ram[ address ] == value )
		return;

	videoChip->beforeWrite ( address, value );
	ram[ address ] = value;
}
//-----------------------------------------------------------------------------

void Mmu::writeDma ( const uint16_t address, const uint8_t value ) noexcept
{
	if ( isPort ( address ) || address == triggerAddress )
		changeRam ( address, value );
	else
		cpuWrite ( address, value );
}
//-----------------------------------------------------------------------------

void Mmu::setTrigger ( const Trigger state ) noexcept
{
	if ( std::exchange ( trigger, state ) != state )
		updateWriteMap ( triggerAddress >> 8 );
}
//-----------------------------------------------------------------------------

void Mmu::updateTapeLines () noexcept
{
	if ( ! tapeDevice )
		return;

	tapeDevice->setMotor ( cpuPort.isTapeMotorOn () );
	tapeDevice->setWriteLine ( cpuPort.isTapeWriteLineHigh () );
}
//-----------------------------------------------------------------------------

void Mmu::mapChunks ( const unsigned start, const unsigned size, const uint8_t* const source ) noexcept
{
	for ( auto offset = 0u; offset < size; offset += chunkSize )
		readMap[ ( start + offset ) >> chunkBits ] = source ? source + offset : nullptr;
}
//-----------------------------------------------------------------------------

void Mmu::updateMaps () noexcept
{
	const auto	lines = cpuPort.getMemoryLines ();
	const auto	loram = ( lines & 1 ) != 0;
	const auto	hiram = ( lines & 2 ) != 0;
	const auto	charen = ( lines & 4 ) != 0;

	const auto	is16k = slot.mode == Cartridge::Mode::rom16k;
	const auto	hasLowRom = is16k || slot.mode == Cartridge::Mode::rom8k;

	const auto	wasIoVisible = isIoVisible ();

	const auto	low = slot.isLowPlain ? slot.low : nullptr;
	const auto	high = slot.isHighPlain ? slot.high : nullptr;

	if ( isUltimax () )
	{
		mapChunks ( 0x1000, 0xF000, nullptr );
		mapChunks ( 0x8000, 0x2000, low );
		mapChunks ( 0xE000, 0x2000, high );
	}
	else
	{
		// Only a cartridge changes these
		if ( hasSlotChanged )
			mapChunks ( 0x1000, 0xC000, &ram[ 0x1000 ] );

		mapChunks ( 0x8000, 0x2000, hasLowRom && loram && hiram ? low : &ram[ 0x8000 ] );
		mapChunks ( 0xA000, 0x2000, is16k && hiram ? high : loram && hiram ? basic.at ( 0xA000 ) : &ram[ 0xA000 ] );
		mapChunks ( 0xE000, 0x2000, hiram ? kernal.at ( 0xE000 ) : &ram[ 0xE000 ] );

		if ( charen && ( loram || hiram ) )
			mapChunks ( 0xD000, 0x1000, nullptr );
		else
			mapChunks ( 0xD000, 0x1000, hiram || ( loram && ! is16k ) ? characters.at ( 0xD000 ) : &ram[ 0xD000 ] );
	}

	hasSlotChanged = false;

	if ( isIoVisible () != wasIoVisible )
		for ( auto page = size_t ( 0xD0 ); page < 0xE0; ++page )
			updateWriteMap ( page );
}
//-----------------------------------------------------------------------------

void Mmu::updateWriteMap ( const size_t page ) noexcept
{
	const auto	isIo = isIoVisible () && page >> 4 == 0xD;
	const auto	isCartridge = isUltimax () ? page >= 0x10 : slot.wantsWrites && isLowRom ( page << 8 );

	const auto	isTrigger = trigger != Trigger::off && page == triggerAddress >> 8;

	writeMap[ page ] = isIo || isCartridge || isTrigger || isWatched ( page ) ? nullptr : &ram[ page << 8 ];
}
//-----------------------------------------------------------------------------

// The character ROM is in the first and the third bank. In Ultimax mode every bank ends with the cartridge
void Mmu::updateVideoMap () noexcept
{
	for ( auto i = size_t ( 0 ); i < videoMap.size (); ++i )
		videoMap[ i ] = &ram[ i << 12 ];

	if ( isUltimaxVideo () )
	{
		if ( slot.high )
			for ( auto i = size_t ( 0x3 ); i < videoMap.size (); i += 4 )
				videoMap[ i ] = slot.high + 0x1000;
	}
	else
	{
		videoMap[ 0x1 ] = videoMap[ 0x9 ] = characters.at ( 0 );
	}
}
//-----------------------------------------------------------------------------

void Mmu::setCartridge ( Cartridge* const newCartridge ) noexcept
{
	cartridge = newCartridge;
	mapCartridge ( {} );
}
//-----------------------------------------------------------------------------

void Mmu::mapCartridge ( const Cartridge::Mapping& mapping ) noexcept
{
	const auto	wasUltimax = isUltimax ();
	const auto	wasUltimaxVideo = isUltimaxVideo ();
	const auto	hadWrites = slot.wantsWrites;

	const auto	isUltimaxVideoNext = mapping.mode == Cartridge::Mode::ultimax && ! mapping.isHiddenFromVideo;

	if ( videoChip && ( wasUltimaxVideo || isUltimaxVideoNext ) )
		videoChip->catchUp ();

	slot = mapping;
	hasSlotChanged = true;
	updateMaps ();

	if ( isUltimax () != wasUltimax || slot.wantsWrites != hadWrites )
		for ( auto page = size_t ( 0x10 ); page < writeMap.size (); ++page )
			updateWriteMap ( page );

	if ( wasUltimaxVideo || isUltimaxVideo () )
		updateVideoMap ();

	if ( videoChip && ( wasUltimaxVideo || isUltimaxVideo () ) )
		videoChip->memoryChanged ();
}
//-----------------------------------------------------------------------------

void Mmu::setWatchedPages ( const PageSet& pages ) noexcept
{
	for ( auto i = size_t ( 0 ); i < pages.size (); ++i )
	{
		auto	changed = std::exchange ( watchedPages[ i ], pages[ i ] ) ^ pages[ i ];

		for ( ; changed; changed &= changed - 1 )
			updateWriteMap ( i << 6 | size_t ( std::countr_zero ( changed ) ) );
	}
}
//-----------------------------------------------------------------------------

}
