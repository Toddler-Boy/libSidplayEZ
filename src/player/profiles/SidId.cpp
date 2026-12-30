/*
* This file is part of libUltra64
*
* Copyright 2025-2026 Michael Hartmann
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

#include "SidId.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string_view>
#include <utility>

namespace libUltra64::player::profiles::sidid
{

static constexpr auto	numPairs = uint32_t ( 0x10000 );

//-----------------------------------------------------------------------------

[[ nodiscard ]] static std::string loadFile ( const char* const filename )
{
	std::ifstream	file ( filename, std::ios::binary | std::ios::ate );
	if ( ! file.is_open () )
		return {};

	const auto	size = file.tellg ();
	if ( size <= 0 )
		return {};

	file.seekg ( 0, std::ios::beg );

	auto	text = std::string ( size_t ( size ), '\0' );
	file.read ( text.data (), size );

	return text;
}
//-----------------------------------------------------------------------------

// The parts between the separators, trimmed and without the empty ones
[[ nodiscard ]] static std::vector<std::string> split ( const std::string& text, const char separator )
{
	constexpr auto	whiteSpace = " \t\r";

	std::vector<std::string>	parts;

	for ( auto pos = size_t ( 0 ); pos <= text.size (); )
	{
		const auto	end = std::min ( text.find ( separator, pos ), text.size () );
		const auto	part = std::string_view ( text ).substr ( pos, end - pos );

		if ( const auto first = part.find_first_not_of ( whiteSpace ); first != std::string_view::npos )
			parts.emplace_back ( part.substr ( first, part.find_last_not_of ( whiteSpace ) + 1 - first ) );

		pos = end + 1;
	}

	return parts;
}
//-----------------------------------------------------------------------------

[[ nodiscard ]] static std::string latin1ToUtf8 ( const std::string_view text )
{
	std::string	out;
	out.reserve ( text.size () );

	for ( const auto character : text )
	{
		const auto	c = uint8_t ( character );

		if ( c < 0x80 )
		{
			out += character;
		}
		else
		{
			out += char ( 0xC0 | ( c >> 6 ) );
			out += char ( 0x80 | ( c & 0x3F ) );
		}
	}

	return out;
}
//-----------------------------------------------------------------------------

Signature parseSignature ( const std::string& line )
{
	Signature	sig;
	Fragment	fragment;

	auto storeFragment = [ &sig, &fragment ]
	{
		if ( fragment.bytes.empty () )
			return;

		const auto	anchor = std::ranges::find_if ( fragment.bytes, [] ( const int16_t byte ) { return byte != Fragment::anyByte; } );

		if ( anchor != fragment.bytes.end () )
		{
			fragment.anchorPos = int ( anchor - fragment.bytes.begin () );
			fragment.anchorByte = uint8_t ( *anchor );
		}

		sig.push_back ( std::exchange ( fragment, {} ) );
	};

	for ( const auto& part : split ( line, ' ' ) )
	{
		if ( part == "AND" || part == "&&" )
			storeFragment ();
		else if ( part == "END" )
			continue;
		else if ( part == "??" )
			fragment.bytes.push_back ( Fragment::anyByte );
		else
			fragment.bytes.push_back ( int16_t ( std::strtol ( part.c_str (), nullptr, 16 ) ) );
	}
	storeFragment ();

	return sig;
}
//-----------------------------------------------------------------------------

[[ nodiscard ]] static bool isFragmentAt ( const uint8_t* const data, const Fragment& fragment ) noexcept
{
	for ( auto i = size_t ( 0 ); i < fragment.bytes.size (); ++i )
		if ( fragment.bytes[ i ] != Fragment::anyByte && data[ i ] != fragment.bytes[ i ] )
			return false;

	return true;
}
//-----------------------------------------------------------------------------

// The first place from start on. Only looks closer where the anchor byte is, memchr () finds that a lot faster
[[ nodiscard ]] static std::optional<size_t> findFragment ( const uint8_t* const data, const size_t length, const size_t start, const Fragment& fragment ) noexcept
{
	const auto	size = fragment.bytes.size ();
	if ( start + size > length )
		return std::nullopt;

	if ( fragment.anchorPos < 0 )
		return start;

	const auto	anchorPos = size_t ( fragment.anchorPos );
	const auto	lastPos = length - size;

	for ( auto pos = start; pos <= lastPos; ++pos )
	{
		const auto	anchor = static_cast<const uint8_t*> ( std::memchr ( data + pos + anchorPos, fragment.anchorByte, lastPos - pos + 1 ) );
		if ( ! anchor )
			return std::nullopt;

		pos = size_t ( anchor - data ) - anchorPos;

		if ( isFragmentAt ( data + pos, fragment ) )
			return pos;
	}

	return std::nullopt;
}
//-----------------------------------------------------------------------------

std::optional<size_t> findSignature ( const uint8_t* const data, const size_t length, const Signature& sig )
{
	auto					start = size_t ( 0 );
	std::optional<size_t>	first;

	for ( const auto& fragment : sig )
	{
		const auto	pos = findFragment ( data, length, start, fragment );
		if ( ! pos )
			return std::nullopt;

		if ( ! first )
			first = pos;

		start = *pos + fragment.bytes.size ();
	}

	return first;
}
//-----------------------------------------------------------------------------

bool PlayerDatabase::loadSignatures ( const char* const filename )
{
	return loadSignaturesText ( loadFile ( filename ) );
}
//-----------------------------------------------------------------------------

bool PlayerDatabase::loadSignaturesText ( const std::string& text )
{
	if ( text.empty () )
		return false;

	players.clear ();

	Player	player;

	auto storePlayer = [ this, &player ]
	{
		if ( ! player.name.empty () && ! player.sigs.empty () )
			players.push_back ( std::exchange ( player, {} ) );
	};

	// The name of a player, then its signatures. Names have no spaces
	for ( const auto& line : split ( text, '\n' ) )
	{
		if ( ! line.contains ( ' ' ) )
		{
			storePlayer ();
			player.name = line;
		}
		else if ( auto sig = parseSignature ( line ); ! sig.empty () )
		{
			player.sigs.push_back ( std::move ( sig ) );
		}
	}
	storePlayer ();

	players.shrink_to_fit ();

	buildIndex ();

	return ! players.empty ();
}
//-----------------------------------------------------------------------------

/**
* An entry looks like this:
*
* OxyMod/THCM
*    AUTHOR: Uwe Anfang (The Human Code Machine)
*   COMMENT: The technique used in this player was discovered by
*            SounDemoN in 2006
*/
bool PlayerDatabase::loadPlayerInfos ( const char* const filename )
{
	const auto	text = loadFile ( filename );

	playerInfos.clear ();

	PlayerInfo		info;
	std::string*	lastField = nullptr;

	auto storeInfo = [ this, &info ]
	{
		if ( ! info.player.empty () )
			playerInfos.push_back ( std::move ( info ) );

		info = {};
	};

	for ( auto pos = size_t ( 0 ); pos < text.size (); )
	{
		const auto	end = std::min ( text.find ( '\n', pos ), text.size () );

		auto	line = std::string_view ( text ).substr ( pos, end - pos );
		pos = end + 1;

		while ( line.ends_with ( '\r' ) || line.ends_with ( ' ' ) )
			line.remove_suffix ( 1 );

		if ( line.empty () )
			continue;

		// The colon is always at the same place, comments have others
		constexpr auto	keySize = size_t ( 10 );

		std::string*	field = nullptr;
		if ( line.size () > keySize )
		{
			const auto	key = line.substr ( 0, keySize );
			if ( key == "     NAME:" )			field = &info.name;
			else if ( key == "   AUTHOR:" )		field = &info.author;
			else if ( key == " RELEASED:" )		field = &info.released;
			else if ( key == "  COMMENT:" )		field = &info.comment;
			else if ( key == "REFERENCE:" )		field = &info.reference;
		}

		if ( field )
		{
			auto	value = line.substr ( keySize );
			value.remove_prefix ( value.find_first_not_of ( ' ' ) );

			*field = latin1ToUtf8 ( value );
			lastField = field;
		}
		else if ( line.front () != ' ' && line.front () != '\t' )
		{
			storeInfo ();
			info.player = line;
			lastField = nullptr;
		}
		else if ( lastField )
		{
			line.remove_prefix ( std::min ( line.find_first_not_of ( " \t" ), line.size () ) );

			*lastField += '\n';
			*lastField += latin1ToUtf8 ( line );
		}
	}
	storeInfo ();

	playerInfos.shrink_to_fit ();

	return ! playerInfos.empty ();
}
//-----------------------------------------------------------------------------

const PlayerInfo* PlayerDatabase::findPlayerInfo ( const std::string& player ) const noexcept
{
	const auto	info = std::ranges::find ( playerInfos, player, &PlayerInfo::player );

	return info == playerInfos.end () ? nullptr : &*info;
}
//-----------------------------------------------------------------------------

void PlayerDatabase::buildIndex ()
{
	entries.clear ();
	knownPairs.assign ( numPairs / 64, 0 );
	pairStarts.assign ( numPairs + 1, 0 );

	// Of each entry, numPairs = it has none
	std::vector<uint32_t>	pairs;

	for ( auto playerNo = uint32_t ( 0 ); playerNo < players.size (); ++playerNo )
	{
		const auto&	sigs = players[ playerNo ].sigs;

		for ( auto sigNo = uint32_t ( 0 ); sigNo < sigs.size (); ++sigNo )
		{
			const auto&	bytes = sigs[ sigNo ].front ().bytes;

			auto	pairPos = -1;
			auto	pair = numPairs;

			for ( auto i = size_t ( 0 ); i + 1 < bytes.size (); ++i )
			{
				if ( bytes[ i ] != Fragment::anyByte && bytes[ i + 1 ] != Fragment::anyByte )
				{
					pairPos = int ( i );
					pair = uint32_t ( uint8_t ( bytes[ i ] ) | uint8_t ( bytes[ i + 1 ] ) << 8 );
					break;
				}
			}

			entries.push_back ( { playerNo, sigNo, pairPos } );
			pairs.push_back ( pair );
		}
	}

	// A counting sort, the entries of a pair stay in the order of sidid.cfg
	for ( const auto pair : pairs )
	{
		if ( pair < numPairs )
		{
			knownPairs[ pair >> 6 ] |= uint64_t ( 1 ) << ( pair & 63 );
			++pairStarts[ pair + 1 ];
		}
	}

	for ( auto pair = size_t ( 1 ); pair <= numPairs; ++pair )
		pairStarts[ pair ] += pairStarts[ pair - 1 ];

	entriesByPair.assign ( pairStarts[ numPairs ], 0 );

	auto	next = pairStarts;
	for ( auto entryNo = uint32_t ( 0 ); entryNo < pairs.size (); ++entryNo )
		if ( pairs[ entryNo ] < numPairs )
			entriesByPair[ next[ pairs[ entryNo ] ]++ ] = entryNo;
}
//-----------------------------------------------------------------------------

void PlayerDatabase::findCandidates ( const uint8_t* const data, const size_t length, std::vector<Candidate>& candidates ) const
{
	candidates.clear ();

	if ( entries.empty () || ! data )
		return;

	// Several threads can search at the same time, each one keeps its memory for the next tune
	static thread_local std::vector<uint8_t>	isFound;
	isFound.assign ( entries.size (), 0 );

	for ( auto pos = size_t ( 0 ); pos + 1 < length; ++pos )
	{
		const auto	pair = size_t ( data[ pos ] | data[ pos + 1 ] << 8 );
		if ( ! ( knownPairs[ pair >> 6 ] >> ( pair & 63 ) & 1 ) )
			continue;

		for ( auto i = pairStarts[ pair ]; i < pairStarts[ pair + 1 ]; ++i )
		{
			const auto	entryNo = entriesByPair[ i ];
			if ( isFound[ entryNo ] )
				continue;

			const auto&	entry = entries[ entryNo ];
			const auto	pairPos = size_t ( entry.pairPos );
			if ( pairPos > pos )
				continue;

			const auto&	fragment = players[ entry.player ].sigs[ entry.sig ].front ();
			const auto	start = pos - pairPos;

			if ( start + fragment.bytes.size () <= length && isFragmentAt ( data + start, fragment ) )
				isFound[ entryNo ] = 1;
		}
	}

	for ( auto entryNo = size_t ( 0 ); entryNo < entries.size (); ++entryNo )
		if ( const auto& entry = entries[ entryNo ]; entry.pairPos < 0 || isFound[ entryNo ] )
			candidates.push_back ( { entry.player, &players[ entry.player ].sigs[ entry.sig ] } );
}
//-----------------------------------------------------------------------------

std::vector<std::string> PlayerDatabase::findPlayerRoutines ( const std::span<const uint8_t> data ) const
{
	std::vector<Candidate>	candidates;
	findCandidates ( data.data (), data.size (), candidates );

	std::vector<std::string>	names;

	for ( const auto& [ player, sig ] : candidates )
		if ( const auto& name = players[ player ].name; ! std::ranges::contains ( names, name ) && findSignature ( data.data (), data.size (), *sig ) )
			names.push_back ( name );

	return names;
}
//-----------------------------------------------------------------------------

}
