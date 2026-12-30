#pragma once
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

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// Finds out which player a tune was made with, using the signatures of Cadaver's SIDId (sidid.cfg).
// Our tools build this file on its own, so it uses nothing else from the library
namespace libUltra64::player::profiles::sidid
{

// Bytes in a row
struct Fragment final
{
	static constexpr int16_t	anyByte = -1;

	std::vector<int16_t>	bytes;

	// The first one that isn't anyByte, -1 = all are
	int		anchorPos = -1;
	uint8_t	anchorByte = 0;
};

// The fragments have to be there in this order, with anything in between
using Signature = std::vector<Fragment>;

struct Player final
{
	std::string				name;
	std::vector<Signature>	sigs;
};

// What sidid.nfo says about a player, as UTF-8. Texts can have several lines
struct PlayerInfo final
{
	std::string	player;		// its name in sidid.cfg
	std::string	name;
	std::string	author;
	std::string	released;
	std::string	comment;
	std::string	reference;
};
//-----------------------------------------------------------------------------

// A line from sidid.cfg like "20 ?? D4 AND A9 00 END". && is the same as AND, the END can be left out
[[ nodiscard ]] Signature parseSignature ( const std::string& line );

// Returns where its first fragment is
[[ nodiscard ]] std::optional<size_t> findSignature ( const uint8_t* data, size_t length, const Signature& sig );
//-----------------------------------------------------------------------------

class PlayerDatabase final
{
public:
	// Both return false if there are no signatures in it
	bool loadSignatures ( const char* filename );
	bool loadSignaturesText ( const std::string& text );

	[[ nodiscard ]] const std::vector<Player>& getPlayers () const noexcept	{	return players;	}

	// The names of all players in a tune, in the order of sidid.cfg
	[[ nodiscard ]] std::vector<std::string> findPlayerRoutines ( std::span<const uint8_t> data ) const;

	struct Candidate final
	{
		size_t				player;		// index in getPlayers ()
		const Signature*	sig;
	};

	// The signatures that can be in the data at all, only these are worth a call to findSignature ()
	void findCandidates ( const uint8_t* data, size_t length, std::vector<Candidate>& candidates ) const;

	// Returns false if there's nothing in it. It doesn't need the signatures
	bool loadPlayerInfos ( const char* filename );

	// nullptr = there isn't anything about it
	[[ nodiscard ]] const PlayerInfo* findPlayerInfo ( const std::string& player ) const noexcept;

private:
	std::vector<Player>		players;
	std::vector<PlayerInfo>	playerInfos;

	// Each signature gets looked up by the first two bytes in a row that its first fragment has
	struct Entry final
	{
		uint32_t	player;
		uint32_t	sig;
		int			pairPos;	// in the fragment, -1 = it has none, so it's always a candidate
	};

	std::vector<Entry>		entries;
	std::vector<uint64_t>	knownPairs;		// one bit for each of the 65536 pairs
	std::vector<uint32_t>	entriesByPair;	// indices of the entries, sorted by their pair
	std::vector<uint32_t>	pairStarts;		// where the ones of a pair start in there

	void buildIndex ();
};
//-----------------------------------------------------------------------------

}
