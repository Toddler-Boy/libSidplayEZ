/*
* This file is part of libUltra64, the disk format is from VICE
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

#include "GcrDisk.h"

#include <algorithm>
#include <numeric>
#include <optional>
#include <string_view>

namespace libUltra64::drive
{

constexpr auto	sectorSize = size_t ( 256 );

constexpr auto	minTracks = 35;
constexpr auto	maxTracks = 42;

constexpr auto	directoryTrack = 18;

//-----------------------------------------------------------------------------

// The outer tracks are longer: there are four zones, the drive writes faster in the outer ones
struct Zone final
{
	int		numSectors;
	int		numBytes;		// all of the track
	int		gap;			// between two sectors
};

[[ nodiscard ]] static constexpr Zone getZone ( const int track ) noexcept
{
	if ( track < 18 )	return { 21, 7692, 8 };
	if ( track < 25 )	return { 19, 7142, 17 };
	if ( track < 31 )	return { 18, 6666, 12 };

	return { 17, 6250, 9 };
}
//-----------------------------------------------------------------------------

// In front of the track on the first side
[[ nodiscard ]] static constexpr size_t countSectors ( const int track ) noexcept
{
	auto	sectors = size_t ( 0 );

	for ( auto i = 1; i < track; ++i )
		sectors += size_t ( getZone ( i ).numSectors );

	return sectors;
}
//-----------------------------------------------------------------------------

//
// The bits on the disk: 5 for every 4, so there are never more than two zeros in a row. Ten ones or more are a sync
//
static constexpr std::array<uint8_t, 16>	gcrCodes = { 0x0A, 0x0B, 0x12, 0x13, 0x0E, 0x0F, 0x16, 0x17, 0x09, 0x19, 0x1A, 0x1B, 0x0D, 0x1D, 0x1E, 0x15 };

constexpr auto	syncSize = 5;
constexpr auto	headerGapSize = 9;
constexpr auto	dataSize = 325;			// 260 bytes

constexpr uint8_t	headerMark = 0x08;
constexpr uint8_t	dataMark = 0x07;
constexpr uint8_t	gapByte = 0x55;

// The codes a .d64 can have for each sector. The drive reports them as 20 to 29
enum SectorError : uint8_t
{
	noError = 1,
	noHeader = 2,
	noSync = 3,
	noData = 4,
	wrongDataChecksum = 5,
	wrongHeaderChecksum = 9,
	wrongId = 11,
};
//-----------------------------------------------------------------------------

static void encode ( const std::span<const uint8_t> source, std::vector<uint8_t>& target )
{
	auto	bits = 0u;
	auto	numBits = 0;

	for ( const auto byte : source )
	{
		bits = bits << 10 | unsigned ( gcrCodes[ byte >> 4 ] ) << 5 | gcrCodes[ byte & 0x0F ];
		numBits += 10;

		for ( ; numBits >= 8; numBits -= 8 )
			target.push_back ( uint8_t ( bits >> ( numBits - 8 ) ) );
	}
}
//-----------------------------------------------------------------------------

struct Address final
{
	uint8_t	track;
	uint8_t	sector;
	uint8_t	id1;
	uint8_t	id2;
};

// The sector as the drive writes it: a header, a gap, the data
static void encodeSector ( const std::span<const uint8_t> data, const Address& address, const uint8_t error, std::vector<uint8_t>& target )
{
	const auto	syncByte = uint8_t ( error == noSync ? gapByte : 0xFF );
	const auto	id1 = uint8_t ( error == wrongId ? ~address.id1 : address.id1 );
	const auto	headerChecksum = uint8_t ( address.sector ^ address.track ^ id1 ^ address.id2 ^ ( error == wrongHeaderChecksum ? 0xFF : 0x00 ) );

	const uint8_t	header[] = { uint8_t ( error == noHeader ? 0xFF : headerMark ), headerChecksum, address.sector, address.track, address.id2, id1, 0x0F, 0x0F };

	auto	block = std::vector<uint8_t> ();
	block.push_back ( error == noData ? 0x00 : dataMark );
	block.insert ( block.end (), data.begin (), data.end () );
	block.push_back ( std::accumulate ( data.begin (), data.end (), uint8_t ( error == wrongDataChecksum ? 0xFF : 0x00 ), [] ( const uint8_t a, const uint8_t b )	{	return uint8_t ( a ^ b );	} ) );
	block.insert ( block.end (), 2, 0x00 );

	target.insert ( target.end (), syncSize, syncByte );
	encode ( header, target );
	target.insert ( target.end (), headerGapSize, gapByte );
	target.insert ( target.end (), syncSize, syncByte );
	encode ( block, target );
}
//-----------------------------------------------------------------------------

// Reads a track bit by bit, it's a circle
class TrackReader final
{
public:
	explicit TrackReader ( const std::vector<uint8_t>& _bytes ) noexcept : bytes ( _bytes )	{}

	// To the first bit after the next sync
	[[ nodiscard ]] bool findSync ( size_t maxBits ) noexcept
	{
		constexpr auto	minOnes = 10;

		for ( auto ones = 0; maxBits; --maxBits )
		{
			if ( readBit () )
			{
				++ones;
				continue;
			}

			if ( ones >= minOnes )
			{
				position = ( position + getNumBits () - 1 ) % getNumBits ();
				return true;
			}

			ones = 0;
		}

		return false;
	}

	// Without a value for wrong codes
	[[ nodiscard ]] std::optional<uint8_t> readByte () noexcept
	{
		const auto	high = readHalf ();
		const auto	low = readHalf ();

		return high < 0 || low < 0 ? std::nullopt : std::optional ( uint8_t ( high << 4 | low ) );
	}

	[[ nodiscard ]] size_t getNumBits () const noexcept	{	return bytes.size () * 8;	}
	[[ nodiscard ]] size_t getNumRead () const noexcept	{	return numRead;	}

private:
	const std::vector<uint8_t>&	bytes;

	size_t	position = 0;
	size_t	numRead = 0;

	[[ nodiscard ]] int readBit () noexcept
	{
		const auto	bit = bytes[ position >> 3 ] >> ( ~position & 7 ) & 1;

		position = ( position + 1 ) % getNumBits ();
		++numRead;

		return bit;
	}

	[[ nodiscard ]] int readHalf () noexcept
	{
		auto	code = 0;

		for ( auto i = 0; i < 5; ++i )
			code = code << 1 | readBit ();

		const auto	found = std::ranges::find ( gcrCodes, code );

		return found == gcrCodes.end () ? -1 : int ( found - gcrCodes.begin () );
	}
};
//-----------------------------------------------------------------------------

/**
* @param target one entry for every sector, the ones without readable data stay empty
*/
static void decodeTrack ( const std::vector<uint8_t>& bytes, std::vector<std::vector<uint8_t>>& target )
{
	constexpr auto	maxBitsToData = 500 * 8;

	TrackReader	reader ( bytes );

	// The first sync could be the one of a data block, the second round finds its header
	while ( reader.getNumRead () < 2 * reader.getNumBits () && reader.findSync ( reader.getNumBits () + maxBitsToData ) )
	{
		if ( reader.readByte () != headerMark )
			continue;

		const auto	checksum = reader.readByte ();
		const auto	sector = reader.readByte ();

		if ( ! checksum || ! sector || *sector >= target.size () || ! target[ *sector ].empty () )
			continue;

		if ( ! reader.findSync ( maxBitsToData ) || reader.readByte () != dataMark )
			continue;

		auto	data = std::vector<uint8_t> ();
		auto	sum = uint8_t ( 0 );

		for ( auto i = size_t ( 0 ); i <= sectorSize; ++i )
		{
			const auto	byte = reader.readByte ();

			if ( ! byte )
				break;

			sum ^= *byte;
			data.push_back ( *byte );
		}

		if ( data.size () != sectorSize + 1 || sum )
			continue;

		data.pop_back ();
		target[ *sector ] = std::move ( data );
	}
}
//-----------------------------------------------------------------------------

//
// .g64 and .g71
//
static constexpr std::string_view	bitsMagic = "GCR-1541";
static constexpr std::string_view	doubleSidedBitsMagic = "GCR-1571";

constexpr auto	bitsHeaderSize = size_t ( 12 );

[[ nodiscard ]] static size_t readLittle ( const std::span<const uint8_t> bytes ) noexcept
{
	return std::accumulate ( bytes.rbegin (), bytes.rend (), size_t ( 0 ), [] ( const size_t value, const uint8_t byte )	{	return value << 8 | byte;	} );
}
//-----------------------------------------------------------------------------

std::string GcrDisk::load ( const std::span<const uint8_t> content )
{
	file.assign ( content.begin (), content.end () );

	auto isMagic = [ this ] ( const std::string_view magic )	{	return file.size () >= magic.size () && std::ranges::equal ( std::span ( file ).first ( magic.size () ), magic );	};

	const auto	isDoubleSidedBits = isMagic ( doubleSidedBitsMagic );

	isBits = isMagic ( bitsMagic ) || isDoubleSidedBits;
	isDoubleSided = isDoubleSidedBits;

	for ( auto side = 0; side < numSides; ++side )
	{
		for ( auto i = 0; i < numHalfTracks; ++i )
		{
			const auto	isFormatted = side == 0 && ( isBits || ( i & 1 ) == 0 );

			getTrack ( side, i ) = { std::vector<uint8_t> ( size_t ( getZone ( i / 2 + 1 ).numBytes ), isFormatted ? gapByte : 0x00 ) };
		}
	}

	return isBits ? loadBits () : loadSectors ();
}
//-----------------------------------------------------------------------------

std::string GcrDisk::loadBits ()
{
	const auto	bytes = std::span<const uint8_t> ( file );

	if ( bytes.size () < bitsHeaderSize )
		return "The disk file is too short";

	const auto	numTracks = size_t ( bytes[ 9 ] );

	if ( bytes.size () < bitsHeaderSize + numTracks * 4 )
		return "The disk file is too short";

	const auto	maxTracksInFile = size_t ( ( isDoubleSided ? numSides : 1 ) * numHalfTracks );

	for ( auto i = size_t ( 0 ); i < std::min ( numTracks, maxTracksInFile ); ++i )
	{
		const auto	place = readLittle ( bytes.subspan ( bitsHeaderSize + i * 4, 4 ) );

		if ( ! place )
			continue;

		if ( place + 2 > bytes.size () )
			return "The disk file is too short";

		const auto	size = readLittle ( bytes.subspan ( place, 2 ) );

		if ( place + 2 + size > bytes.size () )
			return "The disk file is too short";

		if ( size )
			tracks[ i / numHalfTracks ][ i % numHalfTracks ].bytes.assign ( bytes.begin () + ptrdiff_t ( place + 2 ), bytes.begin () + ptrdiff_t ( place + 2 + size ) );
	}

	return {};
}
//-----------------------------------------------------------------------------

// Some have a byte with an error code for every sector behind them
std::string GcrDisk::loadSectors ()
{
	auto	numTracks = minTracks;
	auto	numSectors = size_t ( 0 );
	auto	hasErrors = false;

	auto fits = [ & ] ( const size_t count )
	{
		numSectors = count;
		hasErrors = file.size () == count * ( sectorSize + 1 );

		return hasErrors || file.size () == count * sectorSize;
	};

	isDoubleSided = fits ( numSides * countSectors ( minTracks + 1 ) );

	if ( ! isDoubleSided )
	{
		while ( numTracks <= maxTracks && ! fits ( countSectors ( numTracks + 1 ) ) )
			++numTracks;

		if ( numTracks > maxTracks )
			return "This isn't a disk file for the 1541, the 1571 or the 1581";
	}

	const auto	bytes = std::span<const uint8_t> ( file );
	const auto	sideSize = countSectors ( minTracks + 1 );

	auto getSector = [ bytes ] ( const size_t number )	{	return bytes.subspan ( number * sectorSize, sectorSize );	};

	const auto	header = getSector ( countSectors ( directoryTrack ) );

	// Without this flag both sides were formatted one after the other in a 1541, so the second one has numbers of its own
	const auto	hasOwnSecondSide = isDoubleSided && ( header[ 3 ] & 0x80 ) == 0;

	// Where the first sector of a track is, compared to the one before. It's what formatting leaves behind
	auto	start = size_t ( 0 );

	for ( auto side = 0; side < ( isDoubleSided ? numSides : 1 ); ++side )
	{
		const auto	isOwnSide = side && hasOwnSecondSide;
		const auto	firstOnSide = side ? sideSize : 0;
		const auto	ids = ( isOwnSide ? getSector ( firstOnSide + countSectors ( directoryTrack ) ) : header ).subspan ( 0xA2, 2 );

		for ( auto track = 1; track <= numTracks; ++track )
		{
			const auto	zone = getZone ( track );
			const auto	size = size_t ( zone.numBytes );
			const auto	first = firstOnSide + countSectors ( track );
			const auto	number = side && ! isOwnSide ? track + minTracks : track;

			auto	written = std::vector<uint8_t> ();
			written.reserve ( size + dataSize );

			for ( auto i = 0; i < zone.numSectors; ++i )
			{
				const auto	place = first + size_t ( i );
				const auto	error = hasErrors ? bytes[ numSectors * sectorSize + place ] : uint8_t ( noError );

				encodeSector ( getSector ( place ), { uint8_t ( number ), uint8_t ( i ), ids[ 0 ], ids[ 1 ] }, error, written );
				written.insert ( written.end (), size_t ( zone.gap ), gapByte );
			}

			start = ( start + written.size () - size_t ( zone.gap ) + size * 100 / 270 ) % size;

			written.resize ( size, gapByte );
			std::ranges::rotate ( written, written.end () - ptrdiff_t ( start ) );

			getTrack ( side, ( track - 1 ) * 2 ).bytes = std::move ( written );
		}
	}

	return {};
}
//-----------------------------------------------------------------------------

bool GcrDisk::hasChanged () const noexcept
{
	return std::ranges::any_of ( tracks, [] ( const auto& side )	{	return std::ranges::any_of ( side, &Track::hasChanged );	} );
}
//-----------------------------------------------------------------------------

std::span<const uint8_t> GcrDisk::save ()
{
	for ( auto side = 0; side < numSides; ++side )
	{
		for ( auto i = 0; i < numHalfTracks; ++i )
		{
			if ( ! std::exchange ( getTrack ( side, i ).hasChanged, false ) || ( side && ! isDoubleSided ) )
				continue;

			if ( isBits )
				saveBits ( side, i );
			else if ( ( i & 1 ) == 0 )
				saveSectors ( side, i / 2 + 1 );
		}
	}

	return file;
}
//-----------------------------------------------------------------------------

void GcrDisk::saveBits ( const int side, const int halfTrack )
{
	const auto	numTracks = int ( file[ 9 ] );
	const auto	number = side * numHalfTracks + halfTrack;

	if ( number >= numTracks )
		return;

	const auto&	bytes = getTrack ( side, halfTrack ).bytes;
	const auto	maxSize = readLittle ( std::span ( file ).subspan ( 10, 2 ) );
	const auto	entry = bitsHeaderSize + size_t ( number ) * 4;

	auto	place = readLittle ( std::span ( file ).subspan ( entry, 4 ) );

	// It wasn't formatted before
	if ( ! place )
	{
		place = file.size ();
		file.resize ( place + 2 + std::max ( maxSize, bytes.size () ), 0 );

		const auto	speeds = bitsHeaderSize + size_t ( numTracks ) * 4;
		const auto	speed = halfTrack < 34 ? 3 : halfTrack < 48 ? 2 : halfTrack < 60 ? 1 : 0;

		for ( auto i = size_t ( 0 ); i < 4; ++i )
		{
			file[ entry + i ] = uint8_t ( place >> ( i * 8 ) );
			file[ speeds + size_t ( number ) * 4 + i ] = uint8_t ( i ? 0 : speed );
		}
	}

	file[ place ] = uint8_t ( bytes.size () );
	file[ place + 1 ] = uint8_t ( bytes.size () >> 8 );
	std::ranges::copy ( bytes, file.begin () + ptrdiff_t ( place + 2 ) );
}
//-----------------------------------------------------------------------------

void GcrDisk::saveSectors ( const int side, const int track )
{
	auto	sectors = std::vector<std::vector<uint8_t>> ( size_t ( getZone ( track ).numSectors ) );
	decodeTrack ( getTrack ( side, ( track - 1 ) * 2 ).bytes, sectors );

	const auto	first = ( side ? countSectors ( minTracks + 1 ) : 0 ) + countSectors ( track );

	auto	numTracks = minTracks;
	while ( ! isDoubleSided && numTracks < maxTracks && file.size () >= countSectors ( numTracks + 2 ) * sectorSize )
		++numTracks;

	const auto	errors = countSectors ( numTracks + 1 ) * sectorSize * ( isDoubleSided ? numSides : 1 );
	const auto	hasErrors = file.size () > errors;

	// A program has formatted more tracks than there were
	if ( track > numTracks )
	{
		if ( isDoubleSided || hasErrors || std::ranges::all_of ( sectors, &std::vector<uint8_t>::empty ) )
			return;

		file.resize ( countSectors ( ( track <= 40 ? 40 : maxTracks ) + 1 ) * sectorSize, 0 );
	}

	for ( auto i = size_t ( 0 ); i < sectors.size (); ++i )
	{
		if ( sectors[ i ].empty () )
			continue;

		std::ranges::copy ( sectors[ i ], file.begin () + ptrdiff_t ( ( first + i ) * sectorSize ) );

		if ( hasErrors )
			file[ errors + first + i ] = noError;
	}
}
//-----------------------------------------------------------------------------

std::string GcrDisk::getName () const
{
	constexpr auto	nameStart = size_t ( 0x90 );
	constexpr auto	nameSize = size_t ( 16 );

	auto	sectors = std::vector<std::vector<uint8_t>> ( size_t ( getZone ( directoryTrack ).numSectors ) );
	decodeTrack ( tracks[ 0 ][ ( directoryTrack - 1 ) * 2 ].bytes, sectors );

	return sectors[ 0 ].empty () ? std::string () : toText ( std::span ( sectors[ 0 ] ).subspan ( nameStart, nameSize ) );
}
//-----------------------------------------------------------------------------

}
