/*
* This file is part of libUltra64, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2024 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2000-2001 Simon White
* Copyright 1999-2002 Michael Schwendt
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

#include "Tune.h"

#include <algorithm>
#include <fstream>
#include <utility>

#include "../../c64/Mmu.h"
#include "../../Endian.h"
#include "Md5.h"
#include "Program.h"
#include "Psid.h"

namespace libUltra64::player::tune
{

static constexpr auto	memorySize = size_t ( 0x10000 );

// All of the memory, the load address, the header and the song lengths
static constexpr auto	maxFileSize = memorySize + 2 + psid::headerSize + Tune::maxSongs * 4;

static constexpr Error	truncated = "The file is cut off";
static constexpr Error	noData = "The file is empty";
static constexpr Error	tooLong = "The file is too large for a C64 tune";

//-----------------------------------------------------------------------------

Error Tune::load ( const std::string& filename )
{
	*this = {};

	std::ifstream	input ( filename, std::ios::binary | std::ios::ate );
	if ( ! input )
		return "The file can't be opened";

	const auto	size = std::streamoff ( input.tellg () );
	if ( size <= 0 )
		return noData;

	if ( size > std::streamoff ( maxFileSize ) )
		return tooLong;

	std::vector<uint8_t>	bytes ( static_cast<size_t> ( size ) );
	input.seekg ( 0 );

	if ( ! input.read ( reinterpret_cast<char*> ( bytes.data () ), size ) )
		return "The file can't be read";

	return load ( filename, std::move ( bytes ) );
}
//-----------------------------------------------------------------------------

Error Tune::load ( const std::string& filename, std::vector<uint8_t> newFile )
{
	*this = {};

	file = std::move ( newFile );
	info.filename = filename;

	const auto	error = parse ();
	if ( error )
		*this = {};

	return error;
}
//-----------------------------------------------------------------------------

Error Tune::parse ()
{
	const auto	error = psid::isPsid ( file ) ? psid::parse ( file, info, layout )
						: program::isP00 ( file, info.filename ) ? program::parseP00 ( file, info.filename, info, layout )
						: program::isPrg ( info.filename ) ? program::parsePrg ( file, info )
						: "It's neither a SID file nor a C64 program";
	if ( error )
		return error;

	info.numSongs = std::clamp ( info.numSongs, 1u, maxSongs );

	if ( info.header.startSong == 0 || info.header.startSong > info.numSongs )
		info.header.startSong = 1;

	info.startSong = info.header.startSong;

	if ( file.size () <= layout.dataStart + layout.trailerSize )
		return truncated;

	info.dataLength = uint32_t ( file.size () - layout.dataStart - layout.trailerSize );

	if ( const auto addressError = resolveAddresses () )
		return addressError;

	if ( ! hasValidRelocation () )
		return "The memory it has for the driver isn't free";

	if ( info.environment == Environment::rsid && ! runsOnRealC64 () )
		return "Its addresses don't work on a real C64";

	if ( info.dataLength > memorySize )
		return "The tune is larger than the C64's memory";

	if ( info.dataLength == 0 )
		return noData;

	if ( psid::isPsid ( file ) )
		info.md5 = md5 ( file );

	return nullptr;
}
//-----------------------------------------------------------------------------

Error Tune::resolveAddresses ()
{
	// Once meant for a format like RSID, now reserved
	if ( info.playAddress == 0xFFFF )
		info.playAddress = 0;

	// Without a load address it's in front of the data, like in a program on a disk
	if ( info.loadAddress == 0 )
	{
		if ( info.dataLength < 2 )
			return truncated;

		info.loadAddress = readWord ( &file[ layout.dataStart ] );
		info.dataLength -= 2;
		layout.dataStart += 2;
	}

	if ( info.environment == Environment::basic )
		return info.initAddress != 0 ? "A Basic program can't have an init address" : nullptr;

	if ( info.initAddress == 0 )
		info.initAddress = info.loadAddress;

	return nullptr;
}
//-----------------------------------------------------------------------------

bool Tune::hasValidRelocation ()
{
	if ( info.relocStartPage == 0xFF )
	{
		info.relocPages = 0;
		return true;
	}

	if ( info.relocPages == 0 )
	{
		info.relocStartPage = 0;
		return true;
	}

	const auto	first = int ( info.relocStartPage );
	const auto	last = first + info.relocPages - 1;

	const auto	firstOfTune = info.loadAddress >> 8;
	const auto	lastOfTune = firstOfTune + int ( ( ( info.dataLength - 1 ) >> 8 ) & 0xFF );

	auto contains = [ first, last ] ( const int page )	{	return page >= first && page <= last;	};
	auto isInRom = [] ( const int page )				{	return ( page >= 0xA0 && page <= 0xBF ) || page >= 0xD0;	};

	return last <= 0xFF && ! contains ( firstOfTune ) && ! contains ( lastOfTune ) && first >= 0x04 && ! isInRom ( first ) && ! isInRom ( last );
}
//-----------------------------------------------------------------------------

bool Tune::runsOnRealC64 () const
{
	// Everything below is in use when a program gets loaded
	constexpr auto	minLoadAddress = 0x07E8;

	const auto	init = info.initAddress;
	const auto	isInRom = ( init >= 0xA000 && init < 0xC000 ) || init >= 0xD000;

	return ! isInRom && init >= info.loadAddress && init < info.loadAddress + info.dataLength && info.loadAddress >= minLoadAddress;
}
//-----------------------------------------------------------------------------

void Tune::selectSong ( const unsigned song ) noexcept
{
	if ( ! isLoaded () )
		return;

	info.currentSong = song == 0 || song > info.numSongs ? info.startSong : song;

	// PlaySID starts from the front again after 32 songs
	const auto	index = info.currentSong - 1;
	const auto	bit = info.environment == Environment::psid ? index % 32 : std::min ( index, 31u );

	info.isTimerDriven = info.environment == Environment::rsid || ( layout.timerDrivenSongs >> bit & 1 );
}
//-----------------------------------------------------------------------------

void Tune::copyTo ( c64::Mmu& memory ) const noexcept
{
	const auto	start = info.loadAddress;
	const auto	size = std::min ( memorySize - start, size_t ( info.dataLength ) );
	const auto	end = uint16_t ( start + size );

	// Where Basic's variables, arrays and strings start, and the addresses of the last file
	for ( const auto address : { uint16_t ( 0x2D ), uint16_t ( 0x2F ), uint16_t ( 0x31 ) } )
		memory.writeRamWord ( address, end );

	memory.writeRamWord ( 0xAC, start );
	memory.writeRamWord ( 0xAE, end );

	memory.copyToRam ( start, &file[ layout.dataStart ], size );
}
//-----------------------------------------------------------------------------

}
