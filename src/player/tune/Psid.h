#pragma once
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

#include <cstdint>
#include <span>
#include <string>

#include "PsidInfo.h"
#include "Tune.h"

// PSID and RSID files, see SID_file_format.txt in the HVSC. All their numbers are big endian
namespace libUltra64::player::tune::psid
{

struct Header final
{
	uint32_t	id;				// "PSID" or "RSID"
	uint16_t	version;
	uint16_t	dataOffset;
	uint16_t	loadAddress;	// 0 = in front of the data
	uint16_t	initAddress;
	uint16_t	playAddress;
	uint16_t	numSongs;
	uint16_t	startSong;
	uint32_t	speed;			// one bit per song, 1 = by CIA timer

	psidinfo::Texts	texts;	// title, author and released

	// From version 2 on
	uint16_t	flags;
	uint8_t		relocStartPage;
	uint8_t		relocPages;
	uint8_t		secondSid;		// version 3 and 4
	uint8_t		thirdSid;		// version 4
	uint8_t		multiSidConfig;	// version 5
	uint8_t		sidConfigStart;	// version 5
};
//-----------------------------------------------------------------------------

enum Flags : uint16_t
{
	flagMus			= 1 << 0,		// data for Compute!'s Sidplayer
	flagPlaySid		= 1 << 1,		// PSID only: made for PlaySID
	flagBasic		= 1 << 1,		// RSID only

	flagPal			= 1 << 2,
	flagNtsc		= 1 << 3,
	clockMask		= flagPal | flagNtsc,

	sidMask			= 3 << 4,

	// Version 5 only, the first two take the place of the other chips' models
	panLayoutMask	= 3 << 6,
	panModeMask		= 3 << 8,
	flagSongLengths	= 1 << 10,
	flagOpl			= 1 << 11,
};

static constexpr auto	textsOffset = size_t ( 22 );
static constexpr auto	flagsOffset = size_t ( 118 );
static constexpr auto	headerSize = size_t ( 124 );	// version 1 has 118

//-----------------------------------------------------------------------------

[[ nodiscard ]] bool isPsid ( std::span<const uint8_t> file ) noexcept;
[[ nodiscard ]] Error parse ( std::span<const uint8_t> file, Info& info, Layout& layout );

// Title, author and released of a file that may be cut off behind them
[[ nodiscard ]] psidinfo::Texts readTexts ( uint16_t version, std::span<const uint8_t> file );

// The flags with nothing but models in the bits of the second and third chip
[[ nodiscard ]] uint16_t modelFlags ( uint16_t version, uint16_t flags ) noexcept;

// The header has the two middle digits of an address, 0x42 is $D420
[[ nodiscard ]] bool isExtraSidAddress ( uint8_t headerByte ) noexcept;
[[ nodiscard ]] constexpr uint16_t extraSidAddress ( const uint8_t headerByte ) noexcept	{	return uint16_t ( 0xD000 | headerByte << 4 );	}
//-----------------------------------------------------------------------------

}
