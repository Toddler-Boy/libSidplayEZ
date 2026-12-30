/*
* This file is part of libUltra64, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2017 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2000-2004 Simon White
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

#include "PsidDriver.h"

#include "../../c64/cpu/Cpu.h"
#include "../../c64/Mmu.h"
#include "../../Endian.h"
#include "../tune/Info.h"
#include "Reloc65.h"

namespace libUltra64::player::driver
{

using Environment = tune::Environment;

static constexpr uint8_t	driverImage[] =
{
	#include "psiddrv.bin"
};

static constexpr uint8_t	powerOnPattern[] =
{
	#include "poweron.bin"
};

static constexpr uint16_t	basicRomStart = 0xA000;
static constexpr uint16_t	basicRomEnd = 0xC000;

//-----------------------------------------------------------------------------

/**
* What the Kernal's reset leaves in $0000-$03FF. Each entry: how many bytes to skip, a repeat count if
* bit 7 of that was set, and the data, a single byte if bit 7 of the count was set. The numbers are
* one less than they should be
*/
static void copyPowerOnPattern ( c64::Mmu& memory )
{
	std::span<const uint8_t>	source = powerOnPattern;
	auto	address = 0;

	auto next = [ &source ]
	{
		const auto	value = source.front ();
		source = source.subspan ( 1 );
		return value;
	};

	while ( ! source.empty () )
	{
		const auto	skip = next ();
		const auto	count = skip & 0x80 ? next () : uint8_t ( 0 );
		const auto	length = size_t ( ( count & 0x7F ) + 1 );

		address += skip & 0x7F;

		if ( count & 0x80 )
		{
			memory.fillRam ( uint16_t ( address ), next (), length );
		}
		else
		{
			memory.copyToRam ( uint16_t ( address ), source.data (), length );
			source = source.subspan ( length );
		}

		address += int ( length );
	}
}
//-----------------------------------------------------------------------------

// 0 = nowhere
int PsidDriver::findPage () const noexcept
{
	if ( tune.environment == Environment::basic )
		return 0x04;

	// The tune can say where, or that there's no room
	if ( tune.relocStartPage == 0xFF )
		return 0;

	if ( tune.relocStartPage != 0 )
		return tune.relocPages > 0 ? tune.relocStartPage : 0;

	// A single page is enough
	const auto	firstPage = tune.loadAddress >> 8;
	const auto	lastPage = int ( ( tune.loadAddress + tune.dataLength - 1 ) >> 8 );

	for ( auto page = 0x04; page < 0xD0; ++page )
	{
		const auto	isTune = page >= firstPage && page <= lastPage;
		const auto	isBasicRom = page >= basicRomStart >> 8 && page < basicRomEnd >> 8;

		if ( ! isTune && ! isBasicRom )
			return page;
	}

	return 0;
}
//-----------------------------------------------------------------------------

bool PsidDriver::relocate ()
{
	constexpr auto	headerSize = 10;

	const auto	page = findPage ();
	if ( page == 0 )
		return false;

	address = uint16_t ( page << 8 );
	image.assign ( std::begin ( driverImage ), std::end ( driverImage ) );

	const auto	program = relocate65 ( image, address - headerSize );
	if ( program.empty () )
		return false;

	header = program.first ( headerSize );
	code = program.subspan ( headerSize );

	return true;
}
//-----------------------------------------------------------------------------

bool PsidDriver::isDataUnderBasicRom () const noexcept
{
	return tune.loadAddress < basicRomEnd && tune.loadAddress + tune.dataLength > basicRomStart;
}
//-----------------------------------------------------------------------------

// The CPU port a routine needs, 0 = the driver leaves it alone
uint8_t PsidDriver::bankFor ( uint16_t routine ) const noexcept
{
	if ( tune.environment >= Environment::rsid || routine == 0 )
		return 0;

	// Code below the Basic ROM may still run into the tune's data under it, or need that
	if ( routine < basicRomStart && isDataUnderBasicRom () )
		routine = basicRomStart;

	if ( routine < basicRomStart )	return 0x37;	// Basic, Kernal, I/O
	if ( routine < 0xD000 )			return 0x36;	// Kernal, I/O
	if ( routine >= 0xE000 )		return 0x35;	// I/O

	return 0x34;	// only RAM
}
//-----------------------------------------------------------------------------

void PsidDriver::install ( c64::Mmu& memory, const bool isPal )
{
	const auto	isBasic = tune.environment == Environment::basic;
	const auto	isRsid = tune.environment >= Environment::rsid;

	memory.fillRam ( 0, 0, 0x3FF );

	if ( isRsid )
		copyPowerOnPattern ( memory );

	memory.writeRam ( 0x02A6, isPal );

	memory.installResetHook ( readWord ( &header[ 0 ] ) );

	if ( isBasic )
	{
		memory.setBasicSubtune ( uint8_t ( tune.currentSong - 1 ) );
		memory.installBasicTrap ( 0xBF53 );
	}
	else
	{
		// Interrupt vectors, an RSID only gets the IRQ
		memory.copyToRam ( 0x0314, &header[ 2 ], tune.environment == Environment::rsid ? 2 : 6 );

		// Catches programs that try to start Basic again
		memory.installBasicTrap ( 0xFFE1 );
		memory.writeRamWord ( 0x0328, readWord ( &header[ 8 ] ) );
	}

	memory.copyToRam ( address, code.data (), code.size () );

	// The driver's parameters are at its start
	auto	next = address;
	auto putByte = [ &memory, &next ] ( const int value )		{	memory.writeRam ( next++, uint8_t ( value ) );	};
	auto putWord = [ &memory, &next ] ( const uint16_t value )	{	memory.writeRamWord ( next, value );	next += 2;	};

	putByte ( int ( tune.currentSong ) - 1 );
	putByte ( tune.isTimerDriven );
	putWord ( isBasic ? uint16_t ( 0xBF55 ) : tune.initAddress );
	putWord ( tune.playAddress );
	putByte ( bankFor ( tune.initAddress ) );
	putByte ( bankFor ( tune.playAddress ) );

	// The machine's video standard and the one the tune was made for
	putByte ( isPal );
	putByte ( tune.header.clock == tune::Clock::pal ? true : tune.header.clock == tune::Clock::ntsc ? false : isPal );

	// The status register for the init routine
	putByte ( isRsid ? 0 : 1 << c64::Cpu::interruptFlagBit );

	// Tunes whose init routine never returns have no handshake
	handshakeAddress = next;
	putByte ( isBasic || tune.playAddress == 0 );
}
//-----------------------------------------------------------------------------

}
