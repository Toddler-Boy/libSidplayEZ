/*
* This file is part of libUltra64, the disk formats are from VICE
*
* Copyright 2026 Michael Hartmann
* Copyright Andreas Boose, VICE Project
* Copyright Daniel Sladic, VICE Project
* Copyright Kajtar Zsolt, VICE Project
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

#include "MfmDisk.h"

#include <algorithm>
#include <optional>
#include <utility>

namespace libUltra64::drive
{

bool MfmDisk::isSize ( const size_t size ) noexcept
{
	for ( auto count = size_t ( minTracks ); count <= maxTracks; ++count )
		if ( size == count * bytesPerTrack || size == count * ( bytesPerTrack + errorsPerTrack ) )
			return true;

	return false;
}
//-----------------------------------------------------------------------------

uint16_t MfmDisk::addToChecksum ( const uint16_t checksum, const uint8_t byte ) noexcept
{
	static constexpr auto	table = []
	{
		std::array<uint16_t, 256>	values = {};

		for ( auto i = 0u; i < values.size (); ++i )
		{
			auto	value = i << 8;

			for ( auto bit = 0; bit < 8; ++bit )
				value = value & 0x8000 ? value << 1 ^ 0x1021 : value << 1;

			values[ i ] = uint16_t ( value );
		}

		return values;
	} ();

	return uint16_t ( table[ ( checksum >> 8 ) ^ byte ] ^ checksum << 8 );
}
//-----------------------------------------------------------------------------

size_t MfmDisk::getPlace ( const int side, const int track, const int sector ) noexcept
{
	return size_t ( ( track * numSides + side ) * sectorsPerTrack + sector ) * sectorSize;
}
//-----------------------------------------------------------------------------

std::string MfmDisk::load ( const std::span<const uint8_t> content )
{
	constexpr auto	firstGap = 32;
	constexpr auto	headerGap = 22;
	constexpr auto	dataGap = 35;
	constexpr auto	numZeros = 12;
	constexpr auto	numMarks = 3;

	if ( ! isSize ( content.size () ) )
		return "This isn't a disk file for the 1581";

	file.assign ( content.begin (), content.end () );
	numTracks = int ( file.size () / bytesPerTrack );

	for ( auto side = 0; side < numSides; ++side )
	{
		for ( auto track = 0; track < maxTracks; ++track )
		{
			auto&	bytes = getTrack ( side, track ).bytes;

			bytes.assign ( firstGap, gapByte );
			bytes.reserve ( trackSize );

			auto addWithChecksum = [ &bytes ] ( const std::span<const uint8_t> data, uint16_t checksum )
			{
				for ( const auto byte : data )
				{
					bytes.push_back ( byte );
					checksum = addToChecksum ( checksum, byte );
				}

				bytes.push_back ( checksum >> 8 );
				bytes.push_back ( checksum & 0xFF );
			};

			auto addMark = [ & ] ( const uint8_t type )
			{
				bytes.insert ( bytes.end (), numZeros, 0 );
				bytes.insert ( bytes.end (), numMarks, syncMark );
				bytes.push_back ( type );
			};

			for ( auto sector = 0; track < numTracks && sector < sectorsPerTrack; ++sector )
			{
				addMark ( headerByte );
				addWithChecksum ( std::array { uint8_t ( track ), uint8_t ( side ), uint8_t ( sector + 1 ), uint8_t ( sectorSizeCode ) }, headerChecksum );
				bytes.insert ( bytes.end (), headerGap, gapByte );

				addMark ( dataByte );
				addWithChecksum ( std::span ( file ).subspan ( getPlace ( side, track, sector ), sectorSize ), dataChecksum );
				bytes.insert ( bytes.end (), dataGap, gapByte );
			}

			bytes.resize ( trackSize, gapByte );
		}
	}

	return {};
}
//-----------------------------------------------------------------------------

bool MfmDisk::hasChanged () const noexcept
{
	return std::ranges::any_of ( tracks, [] ( const auto& side )	{	return std::ranges::any_of ( side, &Track::hasChanged );	} );
}
//-----------------------------------------------------------------------------

std::span<const uint8_t> MfmDisk::save ()
{
	for ( auto side = 0; side < numSides; ++side )
		for ( auto track = 0; track < maxTracks; ++track )
			if ( std::exchange ( getTrack ( side, track ).hasChanged, false ) && track < numTracks )
				saveTrack ( side, track );

	return file;
}
//-----------------------------------------------------------------------------

// Goes around twice, the first header could be in front of the last data
void MfmDisk::saveTrack ( const int side, const int track )
{
	constexpr auto	maxBytesToData = 60;

	const auto&	bytes = getTrack ( side, track ).bytes;

	auto	position = size_t ( 0 );
	auto next = [ & ]	{	return bytes[ position++ % trackSize ];	};

	// Without a value if the checksum is wrong
	auto read = [ & ] ( const int size, uint16_t checksum ) -> std::optional<std::vector<uint8_t>>
	{
		auto	data = std::vector<uint8_t> ();

		for ( auto i = 0; i < size + 2; ++i )
		{
			data.push_back ( uint8_t ( next () ) );
			checksum = addToChecksum ( checksum, data.back () );
		}

		data.resize ( size_t ( size ) );
		return checksum ? std::nullopt : std::optional ( std::move ( data ) );
	};

	// To the byte behind the marks
	auto findMark = [ & ] ( const uint8_t type, const size_t end )
	{
		for ( auto isAfterMark = false; position < end; )
		{
			const auto	byte = next ();

			if ( isAfterMark && byte == type )
				return true;

			isAfterMark = byte == syncMark;
		}

		return false;
	};

	while ( findMark ( headerByte, 2 * trackSize ) )
	{
		const auto	header = read ( 4, headerChecksum );

		if ( ! header || header->at ( 0 ) != track || header->at ( 1 ) != side || header->at ( 3 ) != sectorSizeCode )
			continue;

		const auto	sector = header->at ( 2 ) - 1;

		if ( sector < 0 || sector >= sectorsPerTrack || ! findMark ( dataByte, position + maxBytesToData ) )
			continue;

		if ( const auto data = read ( sectorSize, dataChecksum ) )
			std::ranges::copy ( *data, file.begin () + ptrdiff_t ( getPlace ( side, track, sector ) ) );
	}
}
//-----------------------------------------------------------------------------

std::string MfmDisk::getName () const
{
	constexpr auto	nameStart = size_t ( 4 );
	constexpr auto	nameSize = size_t ( 16 );
	constexpr auto	directoryTrack = 40;

	return toText ( std::span ( file ).subspan ( getPlace ( 0, directoryTrack - 1, 0 ) + nameStart, nameSize ) );
}
//-----------------------------------------------------------------------------

}
