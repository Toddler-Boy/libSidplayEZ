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

#include "ChipProfiles.h"

#include <cstdlib>

#include "../StringUtils.h"
#include "../TinyCSV.h"

namespace libUltra64::player::profiles
{

ChipProfile ChipProfiles::getProfile ( const std::string& path, const unsigned song ) const
{
	if ( ! path.starts_with ( "/MUSICIANS/" ) )
		return {};

	// The longest folder wins
	const ChipProfile*	best = nullptr;

	for ( const auto& [ name, profile ] : profiles )
		if ( path.starts_with ( profile.folder ) && ( ! best || profile.folder.size () >= best->folder.size () ) )
			best = &profile;

	if ( ! best )
		return {};

	const auto	nameStart = path.rfind ( '/' ) + 1;
	const auto	filename = path.substr ( nameStart, path.rfind ( '.' ) - nameStart );

	if ( const auto exception = best->exceptions.find ( filename + "#" + std::to_string ( song ) ); exception != best->exceptions.end () )
		if ( const auto other = profiles.find ( exception->second ); other != profiles.end () )
			return other->second;

	return *best;
}
//-----------------------------------------------------------------------------

[[ nodiscard ]] static bool readNumber ( const std::string& text, int& number )
{
	char*	end = nullptr;
	number = int ( std::strtol ( text.c_str (), &end, 10 ) );

	return end != text.c_str () && *end == 0;
}
//-----------------------------------------------------------------------------

/**
* Reads a list like "Stormlord#1 = Jeroen Tel; Last_Ninja#1,4-6 = Anthony Lees"
*
* @return the first range of songs that can't be used, empty = none
*/
static std::string readExceptions ( const std::string& text, std::unordered_map<std::string, std::string>& exceptions )
{
	std::string	badRange;

	for ( const auto& entry : stringutils::split ( text, ';' ) )
	{
		const auto	tuneAndProfile = stringutils::split ( entry, '=' );
		if ( tuneAndProfile.size () != 2 )
			continue;

		const auto	fileAndSongs = stringutils::split ( tuneAndProfile[ 0 ], '#' );
		if ( fileAndSongs.size () != 2 )
			continue;

		for ( const auto& range : stringutils::split ( fileAndSongs[ 1 ], ',' ) )
		{
			// Nothing's left of a lone "-"
			const auto	limits = stringutils::split ( range, '-' );

			auto	first = 0;
			auto	isValid = ! limits.empty () && readNumber ( limits[ 0 ], first );

			auto	last = first;
			if ( isValid && limits.size () >= 2 )
				isValid = readNumber ( limits[ 1 ], last );

			if ( ! isValid )
			{
				if ( badRange.empty () )
					badRange = range;

				continue;
			}

			for ( auto song = first; song <= last; ++song )
				exceptions[ fileAndSongs[ 0 ] + "#" + std::to_string ( song ) ] = tuneAndProfile[ 1 ];
		}
	}

	return badRange;
}
//-----------------------------------------------------------------------------

std::string ChipProfiles::setProfiles ( const std::string& csvText, const bool merge )
{
	if ( ! merge )
		profiles.clear ();

	TinyCSV		csv;
	std::string	rangeError;

	const auto	numRows = csv.parse ( csvText );
	for ( auto i = 0; i < numRows; ++i )
	{
		ChipProfile	profile;
		profile.name = csv.get ( i, "name" );
		profile.folder = csv.get ( i, "folder" );
		profile.isApproved = stringutils::toLower ( csv.get ( i, "status" ) ).contains ( "approved" );

		auto&	settings = profile.settings;
		settings.hasOldCapacitors = stringutils::toLower ( csv.get ( i, "fltCap" ) ) == "old";
		settings.filterCurve = csv.get ( i, "flt0Dac", settings.filterCurve );
		settings.filterGain = csv.get ( i, "fltGain", settings.filterGain );
		settings.filterSaturation = csv.get ( i, "fltSat", settings.filterSaturation );

		// Older files have the opposite of it, fltBpw: 0 = full resonance
		settings.filterResonance = csv.get ( i, "resonance", 1.0 - csv.get ( i, "fltBpw", 0.0 ) );

		settings.waveDc = csv.get ( i, "waveDC", settings.waveDc );
		settings.extInDc = csv.get ( i, "extInDC", settings.extInDc );
		settings.voiceBias = csv.get ( i, "bias", settings.voiceBias );
		settings.leakageRate = csv.get ( i, "leakage", settings.leakageRate );

		// "weak", "average" or "strong", with a + behind it for the ultra sawPulse
		auto	waveforms = stringutils::toLower ( csv.get ( i, "cwsLevel" ) );

		settings.hasUltraSawPulse = waveforms.ends_with ( '+' );
		if ( settings.hasUltraSawPulse )
			waveforms.pop_back ();

		if ( waveforms == "weak" )			settings.combinedWaveforms = sid::CombinedWaveforms::weak;
		else if ( waveforms == "strong" )	settings.combinedWaveforms = sid::CombinedWaveforms::strong;

		profile.exceptionsCsv = csv.get ( i, "exceptions" );

		if ( const auto range = readExceptions ( profile.exceptionsCsv, profile.exceptions ); ! range.empty () && rangeError.empty () )
			rangeError = "profile '" + profile.name + "', column 'exceptions' holds the subtune range '" + range
						 + "', which is not a number or number-number";

		profiles[ profile.name ] = profile;
	}

	// This one knows the line, so it's the better one
	return csv.getError ().empty () ? rangeError : csv.getError ();
}
//-----------------------------------------------------------------------------

}
