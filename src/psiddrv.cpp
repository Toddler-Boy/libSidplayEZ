/*
* This file is part of libsidplayfp, a SID player engine.
*
* Copyright 2011-2015 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2001 Simon White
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


// --------------------------------------------------------
// The code here is use to support the PSID Version 2NG
// (proposal B) file format for player relocation support.
// --------------------------------------------------------
#include "psiddrv.h"

#include "sidplayfp/SidTuneInfo.h"

#include "sidendian.h"
#include "sidmemory.h"
#include "reloc65.h"
#include "c64/CPU/mos6510.h"

namespace libsidplayfp
{

const uint8_t PSID_DRIVER[] =
{
	#include "psiddrv.bin"
};

const uint8_t POWERON[] =
{
	#include "poweron.bin"
};

//-----------------------------------------------------------------------------

/**
* Copy in power on settings. These were created by running
* the kernel reset routine and storing the useful values
* from $0000-$03ff. Format is:
* - offset byte (bit 7 indicates presence rle byte)
* - rle count byte (bit 7 indicates compression used)
* - data (single byte) or quantity represented by uncompressed count
* all counts and offsets are 1 less than they should be
*/
void copyPoweronPattern ( sidmemory& mem )
{
	uint16_t	addr = 0;
	for ( auto i = 0u; i < sizeof ( POWERON ); )
	{
		auto	off = POWERON[ i++ ];
		uint8_t	count = 0;
		auto	compressed = false;

		// Determine data count/compression
		if ( off & 0x80 )
		{
			// fixup offset
			off &= 0x7f;
			count = POWERON[ i++ ];
			if ( count & 0x80 )
			{
				// fixup count
				count &= 0x7f;
				compressed = true;
			}
		}

		// Fix count off by ones (see format details)
		count++;
		addr += off;

		if ( compressed )
		{
			// Extract compressed data
			mem.fillRam ( addr, POWERON[ i ], count );
			i++;
		}
		else
		{
			mem.fillRam ( addr, &POWERON[ i ], count );
			i += count;
		}
		addr += count;
	}
}
//-----------------------------------------------------------------------------

static constexpr uint16_t	basicRomStart = 0xa000;

[[ nodiscard ]] static int instructionLength ( const uint8_t opcode )
{
	switch ( opcode )
	{
		case 0x20:									return 3;	// JSR
		case 0x00:	case 0x40:	case 0x60:			return 1;	// BRK, RTI, RTS
		default:									break;
	}

	const auto	column = opcode & 0x1f;

	switch ( column )
	{
		case 0x02:															return opcode >= 0x80 ? 2 : 1;
		case 0x08:	case 0x0a:	case 0x12:	case 0x18:	case 0x1a:			return 1;
		case 0x09:	case 0x0b:												return 2;
		default:															break;
	}

	return column < 0x08 || ( column >= 0x10 && column < 0x18 ) ? 2 : 3;
}
//-----------------------------------------------------------------------------

[[ nodiscard ]] static bool isEndOfCode ( const uint8_t opcode )
{
	// BRK, RTI, JMP, RTS, JMP ()
	return opcode == 0x00 || opcode == 0x40 || opcode == 0x4c || opcode == 0x60 || opcode == 0x6c;
}
//-----------------------------------------------------------------------------

bool psiddrv::isInitRunningIntoBasicRom ( const uint8_t* c64Data ) const
{
	const auto	load = uint32_t ( m_tuneInfo->loadAddr () );
	const auto	end = load + m_tuneInfo->c64dataLen ();
	const auto	init = uint32_t ( m_tuneInfo->initAddr () );

	if ( init < load || init >= basicRomStart || end <= basicRomStart )
		return false;

	auto	addr = init;
	while ( addr < basicRomStart )
	{
		const auto	opcode = c64Data[ addr - load ];

		addr += uint32_t ( instructionLength ( opcode ) );

		if ( isEndOfCode ( opcode ) && addr <= basicRomStart )
			return false;
	}

	return true;
}
//-----------------------------------------------------------------------------

uint8_t psiddrv::iomap ( uint16_t addr ) const
{
	// Force Real C64 Compatibility
	if (	m_tuneInfo->compatibility () == SidTuneInfo::COMPATIBILITY_R64
		||	m_tuneInfo->compatibility () == SidTuneInfo::COMPATIBILITY_BASIC
		||	addr == 0 )
	{
		// Special case, set to 0x37 by the psid driver
		return 0;
	}

	/*
	* $34 for init/play in $d000 - $dfff
	* $35 for init/play in $e000 - $ffff
	* $36 for load end/play in $a000 - $ffff
	* $37 for the rest
	*/
	if ( addr < basicRomStart )	return 0x37;  // Basic-ROM, Kernal-ROM, I/O
	if ( addr < 0xd000 )		return 0x36;  // Kernal-ROM, I/O
	if ( addr >= 0xe000 )		return 0x35;  // I/O only

	return 0x34;  // RAM only
}
//-----------------------------------------------------------------------------

bool psiddrv::drvReloc ()
{
	const int startlp = m_tuneInfo->loadAddr () >> 8;
	const int endlp = ( m_tuneInfo->loadAddr () + ( m_tuneInfo->c64dataLen () - 1 ) ) >> 8;

	auto	relocStartPage = m_tuneInfo->relocStartPage ();
	auto	relocPages = m_tuneInfo->relocPages ();

	if ( m_tuneInfo->compatibility () == SidTuneInfo::COMPATIBILITY_BASIC )
	{
		// The psiddrv is only used for initialization and to
		// autorun basic tunes as running the kernel falls
		// into a manual load/run mode
		relocStartPage = 0x04;
		relocPages = 0x03;
	}

	// Check for free space in tune
	if ( relocStartPage == 0xff )
	{
		relocPages = 0;
	}
	// Check if we need to find the reloc addr
	else if ( relocStartPage == 0 )
	{
		relocPages = 0;
		// find area where to dump the driver in.
		// It's only 1 block long, so any free block we can find
		// between $0400 and $d000 will do.
		for ( auto i = 4; i < 0xd0; i++ )
		{
			if ( i >= startlp && i <= endlp )
				continue;

			if ( i >= 0xa0 && i <= 0xbf )
				continue;

			relocStartPage = uint8_t ( i );
			relocPages = 1;
			break;
		}
	}

	if ( relocPages < 1 )
	{
		m_errorString = "ERROR: No space to install psid driver in C64 ram";
		return false;
	}

	// Place psid driver into ram
	const auto	relocAddr = uint16_t ( relocStartPage << 8 );

	psid_driver.assign ( std::begin ( PSID_DRIVER ), std::end ( PSID_DRIVER ) );
	reloc_driver = psid_driver.data ();
	reloc_size = int ( psid_driver.size () );

	reloc65	relocator ( relocAddr - 10 );
	if ( ! relocator.reloc ( &reloc_driver, &reloc_size ) )
	{
		m_errorString = "ERROR: Failed whilst relocating psid driver";
		return false;
	}

	// Adjust size to not include initialization data
	reloc_size -= 10;

	m_driverAddr = relocAddr;
	m_driverLength = uint16_t ( reloc_size );

	// Round length to end of page
	m_driverLength += 0xff;
	m_driverLength &= 0xff00;

	return true;
}
//-----------------------------------------------------------------------------

void psiddrv::install ( sidmemory& mem, uint8_t video, const uint8_t* c64Data )
{
	mem.fillRam ( 0, uint8_t ( 0 ), 0x3ff );

	if ( m_tuneInfo->compatibility () >= SidTuneInfo::COMPATIBILITY_R64 )
		copyPoweronPattern ( mem );

	// Set PAL/NTSC switch
	mem.writeMemByte ( 0x02a6, video );

	mem.installResetHook ( get_little16 ( reloc_driver ) );

	// If not a basic tune then the psiddrv must install
	// interrupt hooks and trap programs trying to restart basic
	if ( m_tuneInfo->compatibility () == SidTuneInfo::COMPATIBILITY_BASIC )
	{
		// Install hook to set subtune number for basic
		mem.setBasicSubtune ( uint8_t ( m_tuneInfo->currentSong () - 1 ) );
		mem.installBasicTrap ( 0xbf53 );
	}
	else
	{
		// Only install irq handle for RSID tunes
		mem.fillRam ( 0x0314, &reloc_driver[ 2 ], m_tuneInfo->compatibility () == SidTuneInfo::COMPATIBILITY_R64 ? 2 : 6 );

		// Experimental restart basic trap
		const auto	addr = get_little16 ( &reloc_driver[ 8 ] );
		mem.installBasicTrap ( 0xffe1 );
		mem.writeMemWord ( 0x0328, addr );
	}

	auto    pos = m_driverAddr;

	// Install driver to ram
	mem.fillRam ( pos, &reloc_driver[ 10 ], reloc_size );

	// Set song number
	mem.writeMemByte ( pos++, uint8_t ( m_tuneInfo->currentSong () - 1 ) );

	// Set tunes speed (VIC/CIA)
	mem.writeMemByte ( pos++, m_tuneInfo->songSpeed () == SidTuneInfo::SPEED_VBI ? 0 : 1 );

	// Set init address
	mem.writeMemWord ( pos, m_tuneInfo->compatibility () == SidTuneInfo::COMPATIBILITY_BASIC ? 0xbf55 : m_tuneInfo->initAddr () );
	pos += 2;

	// Set play address
	mem.writeMemWord ( pos, m_tuneInfo->playAddr () );
	pos += 2;

	// Set init address io bank value
	mem.writeMemByte ( pos++, iomap ( isInitRunningIntoBasicRom ( c64Data ) ? basicRomStart : m_tuneInfo->initAddr () ) );

	// Set play address io bank value
	mem.writeMemByte ( pos++, iomap ( m_tuneInfo->playAddr () ) );

	// Set PAL/NTSC flag
	mem.writeMemByte ( pos++, video );

	// Set the required tune clock speed
	{
		uint8_t	clockSpeed;

		switch ( m_tuneInfo->clockSpeed () )
		{
			case SidTuneInfo::CLOCK_PAL:		clockSpeed = 1;			break;
			case SidTuneInfo::CLOCK_NTSC:		clockSpeed = 0;			break;
			default:							clockSpeed = video;		break;	// UNKNOWN or ANY
		}

		mem.writeMemByte ( pos++, clockSpeed );
	}

	// Set default processor register flags on calling init
	mem.writeMemByte ( pos++, m_tuneInfo->compatibility () >= SidTuneInfo::COMPATIBILITY_R64 ? 0 : 1 << MOS6510::SR_INTERRUPT );

	// Set the handshake value ( !0 = don't wait for handshake )
	m_handshakeAddr = pos++;
	mem.writeMemByte ( m_handshakeAddr, ( m_tuneInfo->compatibility () == SidTuneInfo::COMPATIBILITY_BASIC || m_tuneInfo->playAddr () == 0 ) ? 1 : 0 );
}
//-----------------------------------------------------------------------------

}
