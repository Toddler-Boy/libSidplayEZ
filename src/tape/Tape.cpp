/*
* This file is part of libUltra64
*
* Copyright 2026 Michael Hartmann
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

#include "Tape.h"

#include <algorithm>
#include <array>
#include <numeric>
#include <optional>
#include <string_view>

#include "../Endian.h"
#include "T64.h"

namespace libUltra64::tape
{

constexpr std::string_view	tapMagic = "C64-TAPE-RAW";
constexpr std::string_view	tapMagicC16 = "C16-TAPE-RAW";
constexpr auto	tapHeaderSize = size_t ( 20 );

// The first version only has a zero for all pulses that are too long for a byte. That's what most programs that
// made these files meant with it
constexpr auto	tapUnknownLength = 2'500u;

constexpr auto	palClock = 985'248.0;

//-----------------------------------------------------------------------------

/**
* @param computer 0 = C64, 1 = VIC-20
* @param videoStandard 1 = NTSC
*/
[[ nodiscard ]] static double getTapClock ( const int computer, const int videoStandard ) noexcept
{
	const auto	isNtsc = videoStandard == 1;

	if ( computer == 1 )
		return isNtsc ? 1'022'727.0 : 1'108'405.0;

	return isNtsc ? 1'022'730.0 : palClock;
}
//-----------------------------------------------------------------------------

Tape::Loaded Tape::load ( const std::span<const uint8_t> content )
{
	if ( content.size () < tapHeaderSize )
		return { nullptr, "This isn't a TAP file" };

	const auto	magic = content.first ( tapMagic.size () );

	if ( std::ranges::equal ( magic, tapMagicC16 ) )
		return { nullptr, "This tape is for a C16 or a Plus/4" };

	if ( ! std::ranges::equal ( magic, tapMagic ) )
		return { nullptr, "This isn't a TAP file" };

	auto	tape = std::make_unique<Tape> ();

	const auto	version = content[ 12 ];
	tape->computer = content[ 13 ];
	tape->videoStandard = content[ 14 ];
	tape->clockFrequency = getTapClock ( tape->computer, tape->videoStandard );

	const auto	data = content.subspan ( tapHeaderSize );

	tape->pulses.reserve ( data.size () );

	for ( auto i = size_t ( 0 ); i < data.size (); ++i )
	{
		if ( data[ i ] )
		{
			tape->pulses.push_back ( data[ i ] * 8u );
			continue;
		}

		auto	length = 0u;

		if ( version > 0 )
		{
			if ( i + 3 >= data.size () )
				break;

			length = data[ i + 1 ] | uint32_t ( data[ i + 2 ] ) << 8 | uint32_t ( data[ i + 3 ] ) << 16;
			i += 3;
		}

		tape->pulses.push_back ( length ? length : tapUnknownLength );
	}

	// This one has both halves of every pulse
	if ( version == 2 )
	{
		auto&	p = tape->pulses;

		for ( auto i = size_t ( 0 ); i + 1 < p.size (); i += 2 )
			p[ i / 2 ] = p[ i ] + p[ i + 1 ];

		p.resize ( p.size () / 2 );
	}

	if ( tape->pulses.empty () )
		return { nullptr, "This tape is empty" };

	return { std::move ( tape ), {} };
}
//-----------------------------------------------------------------------------

std::vector<uint8_t> Tape::save ()
{
	constexpr auto	unit = 8u;
	constexpr auto	maxShort = 0xFFu * unit + unit - 1;
	constexpr auto	maxLong = 0xFF'FFFFu;

	std::vector<uint8_t>	content ( tapMagic.begin (), tapMagic.end () );
	content.insert ( content.end (), { 1, computer, videoStandard, 0, 0, 0, 0, 0 } );

	// What doesn't fit into a pulse goes to the next one, so the tape keeps its length
	auto	rest = 0u;

	for ( const auto pulse : pulses )
	{
		auto	length = pulse + rest;
		rest = 0;

		for ( ; length > maxLong; length -= maxLong )
			content.insert ( content.end (), { 0, 0xFF, 0xFF, 0xFF } );

		if ( length > maxShort )
		{
			content.insert ( content.end (), { 0, uint8_t ( length ), uint8_t ( length >> 8 ), uint8_t ( length >> 16 ) } );
			continue;
		}

		rest = length % unit;

		if ( length >= unit )
			content.push_back ( uint8_t ( length / unit ) );
	}

	const auto	size = uint32_t ( content.size () - tapHeaderSize );

	for ( auto i = 0; i < 4; ++i )
		content[ size_t ( 16 + i ) ] = uint8_t ( size >> ( i * 8 ) );

	isChanged = false;

	return content;
}
//-----------------------------------------------------------------------------

double Tape::getSeconds () const noexcept
{
	return std::accumulate ( pulses.begin (), pulses.end (), 0.0 ) / clockFrequency;
}
//-----------------------------------------------------------------------------

namespace
{
	// Reads the headers the Kernal writes in front of every file
	class HeaderReader final
	{
	public:
		HeaderReader ( const std::vector<uint32_t>& _pulses, const double clockFrequency ) noexcept
			: pulses ( _pulses )
			, minMedium ( uint32_t ( 456.0 * clockFrequency / palClock ) )
			, minLong ( uint32_t ( 616.0 * clockFrequency / palClock ) )
			, maxLong ( uint32_t ( 920.0 * clockFrequency / palClock ) )
		{
		}

		/**
		* @param pulse where its first byte would start
		* @return the file's name, empty = there's no header
		*/
		[[ nodiscard ]] std::optional<std::string> read ( size_t pulse ) const
		{
			constexpr auto	firstCount = 0x89;		// down to 0x81, the second copy has other numbers
			constexpr auto	numCounts = 9;
			constexpr auto	addressesSize = 4;
			constexpr auto	nameSize = 16;

			for ( auto i = 0; i < numCounts; ++i )
				if ( readByte ( pulse ) != firstCount - i )
					return std::nullopt;

			if ( const auto type = readByte ( pulse ); type != relocatable && type != fixedAddress && type != dataFile )
				return std::nullopt;

			for ( auto i = 0; i < addressesSize; ++i )
				( void ) readByte ( pulse );

			std::string	name;

			for ( auto i = 0; i < nameSize; ++i )
			{
				const auto	character = readByte ( pulse );

				if ( ! character )
					return std::nullopt;

				name.push_back ( char ( *character ) );
			}

			return name;
		}

		// A byte starts with a long and a medium one
		[[ nodiscard ]] bool canBeByte ( const size_t pulse ) const noexcept	{	return isLong ( pulse ) && isMedium ( pulse + 1 );	}

		// In front of a header
		[[ nodiscard ]] size_t findLeader ( size_t pulse ) const noexcept
		{
			while ( pulse > 0 && isShort ( pulse - 1 ) )
				--pulse;

			return pulse;
		}

	private:
		static constexpr auto	relocatable = 1;
		static constexpr auto	fixedAddress = 3;
		static constexpr auto	dataFile = 4;

		const std::vector<uint32_t>&	pulses;

		const uint32_t	minMedium;
		const uint32_t	minLong;
		const uint32_t	maxLong;

		[[ nodiscard ]] bool isShort ( const size_t i ) const noexcept	{	return i < pulses.size () && pulses[ i ] < minMedium;	}
		[[ nodiscard ]] bool isMedium ( const size_t i ) const noexcept	{	return i < pulses.size () && pulses[ i ] >= minMedium && pulses[ i ] < minLong;	}
		[[ nodiscard ]] bool isLong ( const size_t i ) const noexcept	{	return i < pulses.size () && pulses[ i ] >= minLong && pulses[ i ] < maxLong;	}

		/**
		* A bit is a short and a medium pulse, the other way round it's a one. The last one is for the parity
		*
		* @param pulse is behind it then
		*/
		[[ nodiscard ]] std::optional<uint8_t> readByte ( size_t& pulse ) const noexcept
		{
			constexpr auto	numBits = 9;

			if ( ! canBeByte ( pulse ) )
				return std::nullopt;

			pulse += 2;

			auto	bits = 0u;

			for ( auto bit = 0; bit < numBits; ++bit, pulse += 2 )
			{
				if ( isMedium ( pulse ) && isShort ( pulse + 1 ) )
					bits |= 1u << bit;
				else if ( ! isShort ( pulse ) || ! isMedium ( pulse + 1 ) )
					return std::nullopt;
			}

			return uint8_t ( bits );
		}
	};
}
//-----------------------------------------------------------------------------

std::vector<Tape::Part> Tape::findParts () const
{
	// All in seconds. Data has much shorter pulses, and a bit of noise doesn't end the silence
	constexpr auto	silentPulse = 0.01;
	constexpr auto	minSilence = 2.0;
	constexpr auto	minData = 0.5;

	const HeaderReader	headers ( pulses, clockFrequency );

	std::vector<Part>	parts ( 1 );

	auto	now = 0.0;
	auto	silence = 0.0;
	auto	data = 0.0;
	auto	start = Part {};
	auto	hasData = false;		// the silence in front of the first one doesn't make a part

	for ( auto i = size_t ( 0 ); i < pulses.size (); ++i )
	{
		const auto	length = pulses[ i ] / clockFrequency;

		if ( headers.canBeByte ( i ) )
			if ( const auto name = headers.read ( i ) )
			{
				const auto	leader = headers.findLeader ( i );
				const auto	leaderSeconds = std::accumulate ( pulses.begin () + std::ptrdiff_t ( leader ), pulses.begin () + std::ptrdiff_t ( i ), 0.0 ) / clockFrequency;

				// It's the first thing in the part, or the next file
				if ( const auto hasOther = now - leaderSeconds - parts.back ().seconds > minData && hasData; hasOther && leader > parts.back ().pulse )
					parts.push_back ( { leader, now - leaderSeconds, *name } );
				else if ( parts.back ().name.empty () )
					parts.back ().name = *name;

				parts.back ().name.erase ( parts.back ().name.find_last_not_of ( ' ' ) + 1 );
				silence = 0.0;
			}

		now += length;

		if ( length >= silentPulse )
		{
			silence = length + ( data < minData ? silence + data : 0.0 );
			data = 0.0;
			start = { i + 1, now, {} };
			continue;
		}

		data += length;

		if ( data < minData )
			continue;

		if ( silence >= minSilence && hasData )
			parts.push_back ( start );

		silence = 0.0;
		hasData = true;
	}

	return parts;
}
//-----------------------------------------------------------------------------

void Tape::replacePulses ( const size_t first, const size_t numOld, const std::span<const uint32_t> newPulses )
{
	const auto	start = pulses.begin () + std::ptrdiff_t ( first );
	const auto	end = start + std::ptrdiff_t ( std::min ( numOld, pulses.size () - first ) );

	pulses.insert ( pulses.erase ( start, end ), newPulses.begin (), newPulses.end () );
	isChanged = true;
}
//-----------------------------------------------------------------------------

namespace
{
	// Makes the same pulses as the Kernal
	class KernalWriter final
	{
	public:
		explicit KernalWriter ( std::vector<uint32_t>& _pulses ) noexcept : pulses ( _pulses )	{}

		void write ( const ProgramFile& program )
		{
			constexpr auto	basicStart = 0x0801;
			constexpr auto	headerSize = size_t ( 192 );

			const auto	end = uint16_t ( program.address + program.bytes.size () );

			std::vector<uint8_t>	header	{	uint8_t ( program.address == basicStart ? relocatable : fixedAddress ),
												lowByte ( program.address ), highByte ( program.address ), lowByte ( end ), highByte ( end ) };

			header.insert ( header.end (), program.name.begin (), program.name.end () );
			header.resize ( headerSize, ' ' );

			writeBlock ( header, headerLeader );
			pulses.push_back ( silence );

			writeBlock ( program.bytes, dataLeader );
			pulses.push_back ( silence );
		}

	private:
		static constexpr auto	relocatable = 1;
		static constexpr auto	fixedAddress = 3;

		// What SAVE makes on average
		static constexpr auto	shortPulse = 382u;
		static constexpr auto	mediumPulse = 532u;
		static constexpr auto	longPulse = 702u;
		static constexpr auto	silence = 330'000u;

		// How many short ones there are in front of a block, the header's gives the motor some time
		static constexpr auto	headerLeader = 0x6A00;
		static constexpr auto	dataLeader = 0x1A00;
		static constexpr auto	betweenCopies = 0x4F;
		static constexpr auto	trailer = 0x4E;

		std::vector<uint32_t>&	pulses;

		void writeShort ( const int num )						{	pulses.insert ( pulses.end (), size_t ( num ), shortPulse );	}
		void writePair ( const uint32_t a, const uint32_t b )	{	pulses.push_back ( a );	pulses.push_back ( b );					}

		void writeBit ( const bool bit )
		{
			if ( bit )
				writePair ( mediumPulse, shortPulse );
			else
				writePair ( shortPulse, mediumPulse );
		}

		void writeByte ( const uint8_t byte )
		{
			auto	parity = true;

			writePair ( longPulse, mediumPulse );

			for ( auto i = 0; i < 8; ++i )
			{
				const auto	bit = ( byte >> i & 1 ) != 0;

				writeBit ( bit );
				parity ^= bit;
			}

			writeBit ( parity );
		}

		void writeCopy ( const std::span<const uint8_t> bytes, const int countdown )
		{
			for ( auto i = 9; i > 0; --i )
				writeByte ( uint8_t ( countdown | i ) );

			auto	checksum = uint8_t ( 0 );

			for ( const auto byte : bytes )
			{
				writeByte ( byte );
				checksum ^= byte;
			}

			writeByte ( checksum );
			writePair ( longPulse, shortPulse );
		}

		// Everything is there twice, in case some of it can't be read
		void writeBlock ( const std::span<const uint8_t> bytes, const int leader )
		{
			writeShort ( leader );
			writeCopy ( bytes, 0x80 );
			writeShort ( betweenCopies );
			writeCopy ( bytes, 0x00 );
			writeShort ( trailer );
		}
	};
}
//-----------------------------------------------------------------------------

std::unique_ptr<Tape> Tape::record ( const std::span<const ProgramFile> programs )
{
	auto	tape = std::make_unique<Tape> ();

	tape->clockFrequency = palClock;
	tape->isWriteProtected = true;

	KernalWriter	writer ( tape->pulses );

	for ( const auto& program : programs )
	{
		tape->programStarts.push_back ( tape->pulses.size () );
		writer.write ( program );
	}

	return tape;
}
//-----------------------------------------------------------------------------

}
