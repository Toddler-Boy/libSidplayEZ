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

#include "Psid.h"

#include <algorithm>

#include "../StringUtils.h"
#include "PsidV5.h"

namespace libUltra64::player::tune::psid
{

static constexpr uint32_t	psidId = 0x50534944;
static constexpr uint32_t	rsidId = 0x52534944;

static constexpr Error	truncated = "The file is cut off";

//-----------------------------------------------------------------------------

[[ nodiscard ]] static uint16_t read16 ( const std::span<const uint8_t> file, const size_t offset ) noexcept
{
	return uint16_t ( file[ offset ] << 8 | file[ offset + 1 ] );
}
//-----------------------------------------------------------------------------

[[ nodiscard ]] static uint32_t read32 ( const std::span<const uint8_t> file, const size_t offset ) noexcept
{
	return uint32_t ( read16 ( file, offset ) ) << 16 | read16 ( file, offset + 2 );
}
//-----------------------------------------------------------------------------

bool isPsid ( const std::span<const uint8_t> file ) noexcept
{
	if ( file.size () < 4 )
		return false;

	const auto	id = read32 ( file, 0 );

	return id == psidId || id == rsidId;
}
//-----------------------------------------------------------------------------

bool isExtraSidAddress ( const uint8_t headerByte ) noexcept
{
	// Even ones in $D420-$D7E0 and $DE00-$DFE0
	return ! ( headerByte & 1 ) && ( ( headerByte > 0x41 && headerByte < 0x80 ) || headerByte > 0xDF );
}
//-----------------------------------------------------------------------------

psidinfo::Texts readTexts ( const uint16_t version, const std::span<const uint8_t> file )
{
	return psidinfo::read ( version, file.size () > textsOffset ? file.subspan ( textsOffset ) : std::span<const uint8_t> () );
}
//-----------------------------------------------------------------------------

uint16_t modelFlags ( const uint16_t version, const uint16_t flags ) noexcept
{
	return version == 5 ? uint16_t ( flags & ~( panLayoutMask | panModeMask ) ) : flags;
}
//-----------------------------------------------------------------------------

[[ nodiscard ]] static Error readHeader ( const std::span<const uint8_t> file, Header& header )
{
	// The smallest header, and a load address behind it
	if ( file.size () < flagsOffset + 2 )
		return truncated;

	header = {};
	header.id = read32 ( file, 0 );
	header.version = read16 ( file, 4 );
	header.dataOffset = read16 ( file, 6 );
	header.loadAddress = read16 ( file, 8 );
	header.initAddress = read16 ( file, 10 );
	header.playAddress = read16 ( file, 12 );
	header.numSongs = read16 ( file, 14 );
	header.startSong = read16 ( file, 16 );
	header.speed = read32 ( file, 18 );
	header.texts = readTexts ( header.version, file );

	if ( header.version < 2 )
		return nullptr;

	if ( file.size () < headerSize + 2 )
		return truncated;

	header.flags = read16 ( file, flagsOffset );
	header.relocStartPage = file[ 120 ];
	header.relocPages = file[ 121 ];

	if ( header.version == 5 )
	{
		header.multiSidConfig = file[ 122 ];
		header.sidConfigStart = file[ 123 ];
	}
	else
	{
		header.secondSid = file[ 122 ];
		header.thirdSid = file[ 123 ];
	}

	return nullptr;
}
//-----------------------------------------------------------------------------

[[ nodiscard ]] static RequestedSid requestedSid ( const int flags ) noexcept
{
	constexpr RequestedSid	sids[] = { RequestedSid::unknown, RequestedSid::mos6581, RequestedSid::mos8580, RequestedSid::any };

	return sids[ flags & 3 ];
}
//-----------------------------------------------------------------------------

[[ nodiscard ]] static Clock requestedClock ( const uint16_t flags ) noexcept
{
	// Sidplayer data runs at any speed
	if ( flags & flagMus )
		return Clock::any;

	switch ( flags & clockMask )
	{
		case clockMask:	return Clock::any;
		case flagPal:	return Clock::pal;
		case flagNtsc:	return Clock::ntsc;
		default:		return Clock::unknown;
	}
}
//-----------------------------------------------------------------------------

[[ nodiscard ]] static Error placeChips ( const Header& header, Info& info, Layout& layout )
{
	const auto	flags = header.flags;
	const auto	firstSid = requestedSid ( flags >> 4 );
	auto&		sids = info.header.sids;

	sids = { firstSid };

	if ( header.version == 5 )
	{
		info.usesFm = ( flags & flagOpl ) != 0;

		if ( const auto error = psidv5::placeSids ( header.multiSidConfig, header.sidConfigStart, info.usesFm, info.addresses ) )
			return error;

		const auto	numChips = info.addresses.size ();
		sids.assign ( numChips, firstSid );

		if ( numChips > 1 )
			info.channels = psidv5::sidChannels ( psidv5::PanLayout ( ( flags & panLayoutMask ) >> 6 ), psidv5::PanMode ( ( flags & panModeMask ) >> 8 ), int ( numChips ) );

		// 4 bytes for every song
		if ( flags & flagSongLengths )
			layout.trailerSize = std::max<size_t> ( header.numSongs, 1 ) * 4;

		return nullptr;
	}

	auto addChip = [ & ] ( const uint8_t headerByte, const int modelBits )
	{
		if ( ! isExtraSidAddress ( headerByte ) )
			return;

		info.addresses.push_back ( extraSidAddress ( headerByte ) );
		sids.push_back ( requestedSid ( modelBits ) );
	};

	if ( header.version >= 3 )
		addChip ( header.secondSid, flags >> 6 );

	if ( header.version >= 4 && header.thirdSid != header.secondSid )
		addChip ( header.thirdSid, flags >> 8 );

	return nullptr;
}
//-----------------------------------------------------------------------------

Error parse ( const std::span<const uint8_t> file, Info& info, Layout& layout )
{
	Header	header;
	if ( const auto error = readHeader ( file, header ) )
		return error;

	const auto	isRsid = header.id == rsidId;

	if ( header.version > 5 || header.version < ( isRsid ? 2 : 1 ) )
		return "This version of the SID format isn't supported";

	info.environment = isRsid ? ( header.flags & flagBasic ? Environment::basic : Environment::rsid )
							  : ( header.version == 1 || ( header.flags & flagPlaySid ) ? Environment::psid : Environment::c64 );

	info.loadAddress = header.loadAddress;
	info.initAddress = header.initAddress;
	info.playAddress = header.playAddress;
	info.numSongs = header.numSongs;
	info.relocStartPage = header.relocStartPage;
	info.relocPages = header.relocPages;
	info.header.startSong = header.startSong;
	info.header.clock = requestedClock ( header.flags );

	layout.dataStart = header.dataOffset;
	layout.timerDrivenSongs = isRsid ? ~0u : header.speed;

	if ( header.version >= 2 )
		if ( const auto error = placeChips ( header, info, layout ) )
			return error;

	// All reserved in an RSID
	if ( isRsid && ( header.loadAddress || header.playAddress || header.speed ) )
		return "An RSID file can't have a load address, a play address or a speed";

	if ( header.flags & flagMus )
		return "Compute!'s Sidplayer files aren't supported";

	info.title = stringutils::latin1ToUtf8 ( header.texts[ 0 ] );
	info.author = stringutils::latin1ToUtf8 ( header.texts[ 1 ] );
	info.released = stringutils::latin1ToUtf8 ( header.texts[ 2 ] );

	return nullptr;
}
//-----------------------------------------------------------------------------

}
