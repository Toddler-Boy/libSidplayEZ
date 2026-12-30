/*
* This file is part of libsidplayfp, a SID player engine.
*
* Copyright 2011-2021 Leandro Nini <drfiemost@users.sourceforge.net>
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

#include "mmu.h"

#include "Banks/IOBank.h"

namespace libsidplayfp
{

MMU::MMU ( EventScheduler& scheduler, IOBank* _ioBank )
	: eventScheduler ( scheduler )
	, ioBank ( _ioBank )
	, zeroRAMBank ( *this, ramBank )
{
	for ( auto i = 0; i < 16; i++ )
		cpuReadMap[ i ] = cpuWriteMap[ i ] = ramBank.ram + ( i << 12 );
}
//-----------------------------------------------------------------------------

uint8_t MMU::readChip ( const uint16_t addr ) noexcept
{
	return isCpuPort ( addr ) ? zeroRAMBank.peek ( addr ) : ioBank->peek ( addr );
}
//-----------------------------------------------------------------------------

void MMU::writeChip ( const uint16_t addr, const uint8_t data ) noexcept
{
	if ( isCpuPort ( addr ) )
		zeroRAMBank.poke ( addr, data );
	else
		ioBank->poke ( addr, data );
}
//-----------------------------------------------------------------------------

void MMU::setCpuPort ( uint8_t state ) noexcept
{
	loram = ( state & 1 ) != 0;
	hiram = ( state & 2 ) != 0;
	charen = ( state & 4 ) != 0;

	updateMappingPHI2 ();
}
//-----------------------------------------------------------------------------

void MMU::updateMappingPHI2 () noexcept
{
	auto map = [ this ] ( const uint16_t addr, const uint8_t* rom ) { cpuReadMap[ addr >> 12 ] = rom ? rom : ramBank.ram + addr; };

	const auto	hasBasic = loram && hiram;
	map ( 0xa000, hasBasic ? basicRomBank.getPtr ( 0xa000 ) : nullptr );
	map ( 0xb000, hasBasic ? basicRomBank.getPtr ( 0xb000 ) : nullptr );
	map ( 0xe000, hiram ? kernalRomBank.getPtr ( 0xe000 ) : nullptr );
	map ( 0xf000, hiram ? kernalRomBank.getPtr ( 0xf000 ) : nullptr );

	if ( charen && ( loram || hiram ) )
	{
		cpuReadMap[ 0xd ] = cpuWriteMap[ 0xd ] = nullptr;
	}
	else
	{
		map ( 0xd000, loram || hiram ? characterRomBank.getPtr ( 0xd000 ) : nullptr );
		cpuWriteMap[ 0xd ] = ramBank.ram + 0xd000;
	}
}
//-----------------------------------------------------------------------------

void MMU::reset () noexcept
{
	ramBank.reset ();
	zeroRAMBank.reset ();

	// Reset the ROMs to undo the hacks applied
	kernalRomBank.reset ();
	basicRomBank.reset ();

	loram = false;
	hiram = false;
	charen = false;

	updateMappingPHI2 ();
}
//-----------------------------------------------------------------------------

/*
* This should actually return last byte read from VIC
* but since the VIC emulation currently does not fetch
* any value from memory we return a pseudo random value.
*/
uint8_t MMU::getLastReadByte () const noexcept
{
	// LCG
	seed = seed * 1664525 + 1013904223;
	return uint8_t ( seed );
}
//-----------------------------------------------------------------------------

}
