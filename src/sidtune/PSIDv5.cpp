/*
* This file is part of libsidplayEZ, a SID player engine.
*
*  Copyright 2026 Michael Hartmann
*
*  This program is free software; you can redistribute it and/or modify
*  it under the terms of the GNU General Public License as published by
*  the Free Software Foundation; either version 2 of the License, or
*  (at your option) any later version.
*
*  This program is distributed in the hope that it will be useful,
*  but WITHOUT ANY WARRANTY; without even the implied warranty of
*  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
*  GNU General Public License for more details.
*
*  You should have received a copy of the GNU General Public License
*  along with this program; if not, write to the Free Software
*  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
*/

#include "PSIDv5.h"

#include <algorithm>
#include <array>

#include "PSID.h"

namespace libsidplayfp::psidv5
{

//-----------------------------------------------------------------------------

std::vector<uint16_t> sidAddresses ( const uint8_t multiSidConfig, const uint8_t configStart, const bool usesOpl )
{
	// Distances between neighboring chips, applied in turns
	static constexpr std::array<std::array<uint16_t, 2>, 7>	configSteps = { {
		{ 0x020, 0x020 },
		{ 0x040, 0x040 },
		{ 0x080, 0x080 },
		{ 0x100, 0x100 },
		{ 0x020, 0x060 },
		{ 0x020, 0x0E0 },
		{ 0x100, 0x300 },
	} };

	// Chips fit into $D400-$D7FF and $DE00-$DFFF
	constexpr auto	gapStart = 0xD800;
	constexpr auto	gapEnd = 0xDE00;
	constexpr auto	oplStart = 0xDF00;
	constexpr auto	ioEnd = 0xE000;

	std::vector<uint16_t>	addresses = { 0xD400 };

	const auto	numChips = size_t ( multiSidConfig & 0x0F );
	if ( numChips < 2 )
		return addresses;

	const auto	config = size_t ( multiSidConfig >> 4 );
	if ( config >= configSteps.size () )
		throw loadError ( "Reserved SID address configuration" );

	if ( isExtraSidAddress ( configStart ) )
		addresses.push_back ( extraSidAddress ( configStart ) );

	for ( size_t step = 0; addresses.size () < numChips; ++step )
	{
		auto	address = addresses.back () + configSteps[ config ][ step % 2 ];

		if ( address >= gapStart && address < gapEnd )
			address += gapEnd - gapStart;

		if ( address >= ioEnd )
			throw loadError ( "More SIDs than the address configuration has room for" );

		addresses.push_back ( uint16_t ( address ) );
	}

	if ( usesOpl && addresses.back () >= oplStart )
		throw loadError ( "SID address overlaps the FM chip" );

	return addresses;
}
//-----------------------------------------------------------------------------

std::vector<SidTuneInfo::channel_t> sidChannels ( const PanLayout layout, const PanMode mode, const int numChips )
{
	constexpr auto	L = SidTuneInfo::CHANNEL_LEFT;
	constexpr auto	R = SidTuneInfo::CHANNEL_RIGHT;
	constexpr auto	C = SidTuneInfo::CHANNEL_CENTER;

	if ( numChips < 2 || layout == PanLayout::centered )
		return std::vector<SidTuneInfo::channel_t> ( size_t ( std::max ( numChips, 0 ) ), C );

	std::vector<SidTuneInfo::channel_t>	channels;
	channels.reserve ( size_t ( numChips ) );

	auto add = [ &channels ] ( const int count, const SidTuneInfo::channel_t channel )
	{
		channels.insert ( channels.end (), size_t ( count ), channel );
	};

	// A third of the chips per side, what's left over is centered
	const auto	perSide = numChips / 3;
	const auto	numCenter = numChips - perSide * 2;

	auto direct = [ & ]
	{
		switch ( layout )
		{
			case PanLayout::standard:
				for ( auto i = 0; i < numChips; ++i )
					add ( 1, i % 2 ? R : L );
				break;

			case PanLayout::leftCenterRight:
				for ( auto i = 0; i < numChips; ++i )
					add ( 1, std::array { L, C, R }[ size_t ( i % 3 ) ] );
				break;

			case PanLayout::centerFirst:
				add ( numCenter, C );
				for ( auto i = 0; i < perSide; ++i )
				{
					add ( 1, L );
					add ( 1, R );
				}
				break;

			case PanLayout::centered:
				break;
		}
	};

	auto reverse = [ & ]
	{
		direct ();

		for ( auto& channel : channels )
			if ( channel != C )
				channel = channel == L ? R : L;

		if ( layout == PanLayout::centerFirst )
			std::rotate ( channels.begin (), channels.begin () + numCenter, channels.end () );
	};

	auto group = [ & ]
	{
		switch ( layout )
		{
			case PanLayout::standard:
			{
				const auto	groupSize = numChips == 2 ? 1 : 2;
				for ( auto i = 0; i < numChips; ++i )
					add ( 1, ( i / groupSize ) % 2 ? R : L );
				break;
			}

			case PanLayout::leftCenterRight:
			{
				auto addBlock = [ &add ] ( const int size )
				{
					const auto	side = ( size + 1 ) / 3;
					add ( side, L );
					add ( size - side * 2, C );
					add ( side, R );
				};

				constexpr auto	maxSingleBlock = 9;
				constexpr auto	firstBlock = 6;

				if ( numChips <= maxSingleBlock )
				{
					addBlock ( numChips );
				}
				else
				{
					addBlock ( firstBlock );
					addBlock ( numChips - firstBlock );
				}
				break;
			}

			case PanLayout::centerFirst:
				add ( numCenter, C );

				// Pairs, an odd count starts with a group of three
				for ( auto left = perSide; left > 0; )
				{
					const auto	size = left % 2 ? std::min ( left, 3 ) : 2;
					add ( size, L );
					add ( size, R );
					left -= size;
				}
				break;

			case PanLayout::centered:
				break;
		}
	};

	auto spread = [ & ]
	{
		switch ( layout )
		{
			case PanLayout::standard:
				add ( ( numChips + 1 ) / 2, L );
				add ( numChips / 2, R );
				break;

			case PanLayout::leftCenterRight:
				add ( perSide, L );
				add ( numCenter, C );
				add ( perSide, R );
				break;

			case PanLayout::centerFirst:
				add ( numCenter, C );
				add ( perSide, L );
				add ( perSide, R );
				break;

			case PanLayout::centered:
				break;
		}
	};

	switch ( mode )
	{
		case PanMode::direct:	direct ();	break;
		case PanMode::reverse:	reverse ();	break;
		case PanMode::group:	group ();	break;
		case PanMode::spread:	spread ();	break;
	}

	return channels;
}
//-----------------------------------------------------------------------------

}
