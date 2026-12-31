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

#include "FiveInchDrive.h"

namespace libUltra64::drive
{

FiveInchDrive::FiveInchDrive ( const Model _model, const std::span<const uint8_t> _rom )
	: Drive ( _model, memory, _rom )
	, is1571 ( _model == Model::cbm1571 )
	, memory ( *this )
{
	memory.map ();
	memory.reset ();
	cia.setPowerLineCycles ( powerLineCycles );
}
//-----------------------------------------------------------------------------

// The 1541 has less in its lower half, and there it's four times. The 1571 has its RAM twice
void FiveInchDrive::Memory::map () noexcept
{
	readMap.fill ( nullptr );
	writeMap.fill ( nullptr );

	for ( const auto start : { 0, ramSize } )
	{
		if ( start && ! drive.is1571 )
			break;

		readMap[ size_t ( start >> chunkBits ) ] = ram.data ();

		for ( auto offset = 0; offset < ramSize; offset += 0x100 )
			writeMap[ size_t ( ( start + offset ) >> 8 ) ] = &ram[ size_t ( offset ) ];
	}

	for ( auto address = size_t ( 0x8000 ); address < 0x10000; address += chunkSize )
		readMap[ address >> chunkBits ] = &drive.rom[ address & ( drive.rom.size () - 1 ) ];
}
//-----------------------------------------------------------------------------

uint8_t FiveInchDrive::Memory::readOther ( const uint16_t address ) noexcept
{
	if ( drive.is1571 && address >= 0x2000 )
	{
		if ( address >= 0x4000 )
			return drive.cia.peek ( address );

		return address < 0x3000 ? drive.controller.read ( address ) : uint8_t ( address >> 8 );
	}

	switch ( address >> 10 & 7 )
	{
		case 0:
		case 1:		return ram[ address & ( ramSize - 1 ) ];
		case 6:		return drive.via1.read ( address );
		case 7:		return drive.via2.read ( address );

		// The last byte on the bus, in most cases that's the high one of the address
		default:	return uint8_t ( address >> 8 );
	}
}
//-----------------------------------------------------------------------------

void FiveInchDrive::Memory::writeOther ( const uint16_t address, const uint8_t value ) noexcept
{
	if ( address >= 0x8000 )
		return;

	if ( drive.is1571 && address >= 0x2000 )
	{
		if ( address >= 0x4000 )
			drive.cia.poke ( address, value );
		else if ( address < 0x3000 )
			drive.controller.write ( address, value );

		return;
	}

	switch ( address >> 10 & 7 )
	{
		case 0:
		case 1:		ram[ address & ( ramSize - 1 ) ] = value;	break;
		case 6:		drive.via1.write ( address, value );		break;
		case 7:		drive.via2.write ( address, value );		break;
		default:	break;
	}
}
//-----------------------------------------------------------------------------

void FiveInchDrive::resetChips () noexcept
{
	memory.reset ();
	mechanism.reset ();
	via1.reset ();
	via2.reset ();

	if ( is1571 )
	{
		cia.reset ();
		controller.reset ();
	}
}
//-----------------------------------------------------------------------------

void FiveInchDrive::diskChanged ( Disk* const newDisk, const bool isAtOnce ) noexcept
{
	mechanism.setDisk ( static_cast<GcrDisk*> ( newDisk ), isAtOnce );
}
//-----------------------------------------------------------------------------

float FiveInchDrive::getTrack () const noexcept
{
	return float ( mechanism.getHalfTrack () ) / 2.0f + 1.0f + float ( mechanism.getSide () ) * 35.0f;
}
//-----------------------------------------------------------------------------

/**
* Bit 1 of the port pulls the data line down, bit 3 the clock. There's also a circuit that pulls the data line down when
* attention and bit 4 are different, that's how a drive answers even when its CPU is busy
*/
Drive::Lines FiveInchDrive::toLines ( const uint8_t pins ) const noexcept
{
	const auto	isAcknowledged = ( pins & 0x10 ) != 0;

	return { .attention = true, .clock = ( pins & 0x08 ) == 0, .data = ( pins & 0x02 ) == 0 && isAcknowledged != isAttentionHigh () };
}
//-----------------------------------------------------------------------------

// There's an inverter in between
void FiveInchDrive::attentionChanged ( const bool isHigh ) noexcept
{
	via1.setCa1 ( ! isHigh );
}
//-----------------------------------------------------------------------------

// A 1541 has nothing there
uint8_t FiveInchDrive::BusConnection::readPortA () noexcept
{
	if ( ! drive.is1571 )
		return 0xFF;

	return uint8_t ( 0x7E | ( drive.mechanism.isOnFirstTrack () ? 0 : 0x01 ) | ( drive.mechanism.isByteReady () ? 0 : 0x80 ) );
}
//-----------------------------------------------------------------------------

void FiveInchDrive::DiskConnection::writePortB ( const uint8_t pins ) noexcept
{
	// Where the ROM waits for something to do, there it also blinks. The same in a 1541 and a 1571
	constexpr auto	afterBlinking = 0xEC9B;

	const auto	oldHalfTrack = drive.mechanism.getHalfTrack ();

	if ( const auto direction = drive.mechanism.setControl ( pins ); direction != 0 )
	{
		constexpr auto	lastHalfTrack = 34.0f * 2.0f;

		const auto	halfTrack = drive.mechanism.getHalfTrack ();
		drive.reportHead ( drive.eventScheduler.getTime ( EVENT_CLOCK_PHI2 ), direction > 0, halfTrack == oldHalfTrack, float ( halfTrack ) / lastHalfTrack );
	}

	drive.setLed ( ( pins & 0x08 ) != 0, drive.cpu.getProgramCounter () == afterBlinking && drive.hasError () );
}
//-----------------------------------------------------------------------------

void FiveInchDrive::BusConnection::writePortA ( const uint8_t pins ) noexcept
{
	if ( ! drive.is1571 )
		return;

	const auto	megahertz = pins & 0x20 ? 2 : 1;

	drive.mechanism.setSide ( pins >> 2 & 1 );
	drive.mechanism.setSpeed ( megahertz );
	drive.setSpeed ( megahertz );
}
//-----------------------------------------------------------------------------

// All lines come in inverted. The jumpers for the number are at bits 5 and 6
uint8_t FiveInchDrive::BusConnection::readPortB () noexcept
{
	const auto	lines = drive.getBusLines ();

	return uint8_t ( ( lines.data ? 0 : 0x01 ) | ( lines.clock ? 0 : 0x04 ) | ( lines.attention ? 0 : 0x80 ) | ( drive.number - 8 ) << 5 | 0x1A );
}
//-----------------------------------------------------------------------------

uint8_t FiveInchDrive::DiskConnection::readPortB () noexcept
{
	return uint8_t ( 0x6F | ( drive.mechanism.isSync () ? 0 : 0x80 ) | ( drive.mechanism.isWriteProtected () ? 0 : 0x10 ) );
}
//-----------------------------------------------------------------------------

}
