/*
* This file is part of libUltra64
*
* Copyright 2023-2026 Michael Hartmann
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

#include "DigiProfiles.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <string_view>
#include <system_error>
#include <utility>

#include "../TinyCSV.h"

namespace libUltra64::player::profiles
{

// The others are for measurements, not for the CSV files
static constexpr std::array<std::pair<std::string_view, sid::DigiMode>, 22>	modeNames = { {
	{ "nibble",		sid::DigiMode::nibble },
	{ "mahoney",	sid::DigiMode::mahoney },
	{ "freq1",		sid::DigiMode::freq1 },
	{ "freq2",		sid::DigiMode::freq2 },
	{ "freq3",		sid::DigiMode::freq3 },
	{ "pwLo1",		sid::DigiMode::pwLo1 },
	{ "pwHi1",		sid::DigiMode::pwHi1 },
	{ "pwFull1",	sid::DigiMode::pwFull1 },
	{ "filt1",		sid::DigiMode::filt1 },
	{ "voice3Out",	sid::DigiMode::voice3Out },
	{ "voice1Pwm",	sid::DigiMode::voice1Pwm },
	{ "covox",		sid::DigiMode::covox },
	{ "carmina",	sid::DigiMode::carmina },
	{ "escos",		sid::DigiMode::escos },
	{ "output",		sid::DigiMode::output },
	{ "output2x",	sid::DigiMode::output2x },
	{ "output3x",	sid::DigiMode::output3x },
	{ "output4x",	sid::DigiMode::output4x },
	{ "speech2",	sid::DigiMode::speech2 },
	{ "speech3",	sid::DigiMode::speech3 },
	{ "sync3",		sid::DigiMode::sync3 },
	{ "fm",			sid::DigiMode::fm },
} };
//-----------------------------------------------------------------------------

// nullptr = there's no such mode
[[ nodiscard ]] static const sid::DigiMode* findMode ( const std::string& name ) noexcept
{
	for ( const auto& [ modeName, mode ] : modeNames )
		if ( name == modeName )
			return &mode;

	return nullptr;
}
//-----------------------------------------------------------------------------

DigiProfiles::DigiInfo DigiProfiles::getDigi ( const std::string& path, const std::vector<std::string>& playerIds ) const
{
	for ( const auto& tune : tunes )
		if ( path == tune.path )
			return { tune.mode, tune.hasDigis, true, tune.chip };

	for ( const auto& player : players )
		if ( std::ranges::contains ( playerIds, player.id ) )
			return { player.mode, true, true };

	return {};
}
//-----------------------------------------------------------------------------

std::string DigiProfiles::setDigiPlayers ( const std::string& csvText )
{
	players.clear ();

	TinyCSV	csv;

	const auto	numRows = csv.parse ( csvText );
	for ( auto i = 0; i < numRows; ++i )
	{
		const auto	id = csv.get ( i, "player" );
		const auto	modeName = csv.get ( i, "mode" );

		const auto	mode = findMode ( modeName );
		if ( ! mode )
			return "player '" + id + "': '" + modeName + "' is not a digi mode";

		players.push_back ( { id, *mode } );
	}

	return csv.getError ();
}
//-----------------------------------------------------------------------------

std::string DigiProfiles::setDigiTunes ( const std::string& csvText )
{
	tunes.clear ();

	TinyCSV	csv;

	const auto	numRows = csv.parse ( csvText );
	for ( auto i = 0; i < numRows; ++i )
	{
		const auto	path = csv.get ( i, "tune" );
		const auto	modeName = csv.get ( i, "mode" );

		// Somebody has checked that it has no digis, whatever its player can do
		if ( modeName == "none" )
		{
			tunes.push_back ( { path, sid::DigiMode::nibble, false } );
			continue;
		}

		const auto	mode = findMode ( modeName );
		if ( ! mode )
			return "tune '" + path + "': '" + modeName + "' is not a digi mode";

		auto	chip = 0;

		if ( const auto chipText = csv.get ( i, "chip" ); ! chipText.empty () )
		{
			const auto	end = chipText.data () + chipText.size ();
			const auto	[ next, error ] = std::from_chars ( chipText.data (), end, chip );

			if ( error != std::errc {} || next != end || chip < 1 )
				return "tune '" + path + "': '" + chipText + "' is not a chip number";
		}

		tunes.push_back ( { path, *mode, true, chip } );
	}

	return csv.getError ();
}
//-----------------------------------------------------------------------------

}
