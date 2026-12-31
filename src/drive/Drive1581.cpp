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

#include "Drive1581.h"

namespace libUltra64::drive
{

Drive1581::Drive1581 ( const std::span<const uint8_t> _rom )
	: Drive ( Model::cbm1581, memory, _rom )
	, memory ( *this )
{
	memory.map ();
	memory.reset ();
	cia.setPowerLineCycles ( powerLineCycles );
}
//-----------------------------------------------------------------------------

void Drive1581::Memory::map () noexcept
{
	readMap.fill ( nullptr );
	writeMap.fill ( nullptr );

	for ( auto offset = size_t ( 0 ); offset < ramSize; offset += chunkSize )
		readMap[ offset >> chunkBits ] = &ram[ offset ];

	for ( auto offset = size_t ( 0 ); offset < ramSize; offset += 0x100 )
		writeMap[ offset >> 8 ] = &ram[ offset ];

	for ( auto offset = size_t ( 0 ); offset < romSize; offset += chunkSize )
		readMap[ ( 0x8000 + offset ) >> chunkBits ] = &drive.rom[ offset ];
}
//-----------------------------------------------------------------------------

uint8_t Drive1581::Memory::readOther ( const uint16_t address ) noexcept
{
	switch ( address >> 13 )
	{
		case 0:		return ram[ address ];
		case 2:		return drive.cia.peek ( address );
		case 3:		return drive.controller.read ( address );
		default:	return uint8_t ( address >> 8 );
	}
}
//-----------------------------------------------------------------------------

void Drive1581::Memory::writeOther ( const uint16_t address, const uint8_t value ) noexcept
{
	switch ( address >> 13 )
	{
		case 0:		ram[ address ] = value;						break;
		case 2:		drive.cia.poke ( address, value );			break;
		case 3:		drive.controller.write ( address, value );	break;
		default:	break;
	}
}
//-----------------------------------------------------------------------------

void Drive1581::resetChips () noexcept
{
	setSpeed ( 2 );

	memory.reset ();
	cia.reset ();
	controller.reset ();

	// All lines are inputs
	ciaConnection.writePortA ( { 0xFF, 0xFF }, false );
	ciaConnection.writePortB ( { 0xFF, 0xFF } );
}
//-----------------------------------------------------------------------------

void Drive1581::diskChanged ( Disk* const newDisk, bool ) noexcept
{
	controller.setDisk ( static_cast<MfmDisk*> ( newDisk ) );
}
//-----------------------------------------------------------------------------

// Bit 1 of the port pulls the data line down, bit 3 the clock. Bit 4 answers every attention without the CPU
Drive::Lines Drive1581::toLines ( const uint8_t pins ) const noexcept
{
	const auto	answers = ( pins & 0x10 ) != 0 && ! isAttentionHigh ();

	return { .attention = true, .clock = ( pins & 0x08 ) == 0, .data = ( pins & 0x02 ) == 0 && ! answers };
}
//-----------------------------------------------------------------------------

void Drive1581::attentionChanged ( const bool isHigh ) noexcept
{
	if ( ! isHigh )
		cia.setFlag ();
}
//-----------------------------------------------------------------------------

/**
* Port A: bit 1 is low when a disk turns, bits 3 and 4 have the drive's number, and bit 7 is low after somebody has changed
* the disk. On port B the bus comes in inverted, bit 6 is low for a write protected disk
*/
c64::Cia::Connection::Ports Drive1581::CiaConnection::readPorts ( const Ports outputs ) noexcept
{
	const auto	lines = drive.getBusLines ();
	const auto	disk = drive.getDisk ();
	const auto	isWritable = disk && ! disk->isWriteProtected;

	const auto	isReady = disk && drive.controller.isMotorOn ();

	const auto	a = ( outputs.a & 0x65 ) | ( isReady ? 0 : 0x02 ) | ( drive.number - 8 ) << 3 | ( drive.controller.isDiskChanged () ? 0 : 0x80 );
	const auto	b = ( outputs.b & 0x3A ) | ( lines.data ? 0 : 0x01 ) | ( lines.clock ? 0 : 0x04 ) | ( lines.attention ? 0 : 0x80 ) | ( isWritable ? 0x40 : 0 );

	return { uint8_t ( a ), uint8_t ( b ) };
}
//-----------------------------------------------------------------------------

// The motor is on when its line is low. Bit 6 has the LED, bit 5 a second one for the power. Only that one blinks after an
// error, so its pauses count too. The ROM can leave it off when the error is gone
void Drive1581::CiaConnection::writePortA ( const Ports outputs, bool ) noexcept
{
	drive.controller.setSide ( outputs.a & 0x01 );
	drive.controller.setMotor ( ( outputs.a & 0x04 ) == 0 );

	const auto	isBlinking = ( outputs.a & 0x20 ) == 0 && drive.hasError ();
	drive.setLed ( ( outputs.a & 0x40 ) != 0 || isBlinking, isBlinking );
}
//-----------------------------------------------------------------------------

}
