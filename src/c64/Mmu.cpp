/*
* This file is part of libUltraSID, based on libsidplayfp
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

#include "IoArea.h"

namespace libUltraSID::c64
{

Mmu::Mmu ( EventScheduler& scheduler, IoArea& io ) noexcept
	: eventScheduler ( scheduler )
	, ioArea ( io )
{
	for ( auto i = size_t ( 0 ); i < readMap.size (); ++i )
		readMap[ i ] = writeMap[ i ] = &ram[ i << 12 ];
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
}
//-----------------------------------------------------------------------------

uint8_t Mmu::readChip ( const uint16_t address ) noexcept
{
	switch ( address )
	{
		case 0:		return cpuPort.readDirection ();
		case 1:		return cpuPort.readData ( eventScheduler.getTime ( EVENT_CLOCK_PHI2 ) );
		default:	return ioArea.peek ( address );
	}
}
//-----------------------------------------------------------------------------

void Mmu::writeChip ( const uint16_t address, const uint8_t value ) noexcept
{
	if ( ! isCpuPort ( address ) )
	{
		ioArea.poke ( address, value );
		return;
	}

	const auto	now = eventScheduler.getTime ( EVENT_CLOCK_PHI2 );

	if ( address == 0 )
		cpuPort.writeDirection ( value, now );
	else
		cpuPort.writeData ( value, now );

	updateMaps ();

	// The CPU keeps the value to itself, the RAM gets what's on the bus
	ram[ address ] = getLastReadByte ();
}
//-----------------------------------------------------------------------------

void Mmu::updateMaps () noexcept
{
	const auto	lines = cpuPort.getMemoryLines ();
	const auto	loram = ( lines & 1 ) != 0;
	const auto	hiram = ( lines & 2 ) != 0;
	const auto	charen = ( lines & 4 ) != 0;

	auto map = [ this ] ( const uint16_t address, const uint8_t* const rom )	{	readMap[ address >> 12 ] = rom ? rom : &ram[ address ];	};

	for ( const auto address : { uint16_t ( 0xA000 ), uint16_t ( 0xB000 ) } )
		map ( address, loram && hiram ? basic.at ( address ) : nullptr );

	for ( const auto address : { uint16_t ( 0xE000 ), uint16_t ( 0xF000 ) } )
		map ( address, hiram ? kernal.at ( address ) : nullptr );

	if ( charen && ( loram || hiram ) )
	{
		readMap[ 0xD ] = writeMap[ 0xD ] = nullptr;
	}
	else
	{
		map ( 0xD000, loram || hiram ? characters.at ( 0xD000 ) : nullptr );
		writeMap[ 0xD ] = &ram[ 0xD000 ];
	}
}
//-----------------------------------------------------------------------------

}
