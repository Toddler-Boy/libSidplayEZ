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

#include "TuneResolver.h"

#include <cmath>
#include <string_view>

#include "profiles/CollectionPath.h"

namespace libUltra64::player
{

/**
* The settings that aren't at their default, in hundredths and always in the same order. The scanner
* hashes this text: a new setting can't change it for the chips that don't use it
*/
[[ nodiscard ]] static std::string describe ( const sid::Settings& settings )
{
	const sid::Settings	defaults;

	std::string	text;

	auto add = [ & ] ( const char* const name, const auto member )
	{
		auto toInteger = [ member ] ( const sid::Settings& from )
		{
			const auto	value = from.*member;

			if constexpr ( std::is_same_v<decltype ( value ), const double> )
				return std::lround ( value * 100.0 );
			else
				return long ( value );
		};

		if ( const auto value = toInteger ( settings ); value != toInteger ( defaults ) )
			text += ( text.empty () ? "" : " " ) + std::string ( name ) + "=" + std::to_string ( value );
	};

	add ( "cap", &sid::Settings::hasOldCapacitors );
	add ( "dac", &sid::Settings::filterCurve );
	add ( "gain", &sid::Settings::filterGain );
	add ( "sat", &sid::Settings::filterSaturation );
	add ( "res", &sid::Settings::filterResonance );
	add ( "wavedc", &sid::Settings::waveDc );
	add ( "extdc", &sid::Settings::extInDc );
	add ( "bias", &sid::Settings::voiceBias );
	add ( "leak", &sid::Settings::leakageRate );
	add ( "cws", &sid::Settings::combinedWaveforms );
	add ( "ultra", &sid::Settings::hasUltraSawPulse );

	return text;
}
//-----------------------------------------------------------------------------

tune::Error TuneResolver::load ( const std::string& filename )
{
	return finishLoad ( tune.load ( filename ) );
}
//-----------------------------------------------------------------------------

tune::Error TuneResolver::load ( const std::string& filename, std::vector<uint8_t> file )
{
	return finishLoad ( tune.load ( filename, std::move ( file ) ) );
}
//-----------------------------------------------------------------------------

tune::Error TuneResolver::finishLoad ( const tune::Error error )
{
	info = tune.getInfo ();

	if ( error )
		return error;

	if ( ! sharedConfig )
		return "There's no configuration";

	path = profiles::collectionPath ( info.filename );
	known = sharedConfig->overrides.getOverride ( path );

	if ( known.startTune )
		info.startSong = known.startTune;

	info.players = sharedConfig->playerIds.findPlayerRoutines ( tune.getFile () );

	return nullptr;
}
//-----------------------------------------------------------------------------

bool TuneResolver::selectSong ( const unsigned song )
{
	if ( ! tune.isLoaded () || ! sharedConfig )
		return false;

	tune.selectSong ( song == 0 ? info.startSong : song );

	info.currentSong = tune.getInfo ().currentSong;
	info.isTimerDriven = tune.getInfo ().isTimerDriven;

	resolveModels ();
	resolveChipProfile ();
	resolveAudio ();

	return true;
}
//-----------------------------------------------------------------------------

void TuneResolver::resolveModels ()
{
	// Chips that don't care are the same as the one before
	auto	model = known.chipModel == 2 ? sid::Model::mos8580 : sid::Model::mos6581;

	info.models.clear ();

	for ( const auto requested : info.header.sids )
	{
		if ( ! known.chipModel && requested == tune::RequestedSid::mos6581 )
			model = sid::Model::mos6581;
		else if ( ! known.chipModel && requested == tune::RequestedSid::mos8580 )
			model = sid::Model::mos8580;

		info.models.push_back ( model );
	}

	// Our databases only count for the clock if the file doesn't know it
	const auto	isOverridden = info.header.clock == tune::Clock::unknown && known.clock != 0;
	info.isNtsc = isOverridden ? known.clock == 2 : info.header.clock == tune::Clock::ntsc;

	info.speed = info.isTimerDriven ? ( info.isNtsc ? "CIA (NTSC)" : "CIA (PAL)" ) : ( info.isNtsc ? "60 Hz VBI (NTSC)" : "50 Hz VBI (PAL)" );
}
//-----------------------------------------------------------------------------

void TuneResolver::resolveChipProfile ()
{
	const auto	profile = sharedConfig->chips.getProfile ( path, info.currentSong );

	info.chipProfile = profile.name;
	info.isChipProfileApproved = profile.isApproved;
	chipSettings = profile.settings;

	// Tunes from these were made by listening to an emulation, so they want its sound
	struct Editor
	{
		std::string_view	id;
		std::string_view	name;
	};

	static constexpr Editor	editors[] =
	{
		{	"CheeseCutter_",		"CheeseCutter"	},
		{	"GoatTracker_V",		"GoatTracker"	},
		{	"SidWizard_",			"SidWizard"		},
		{	"Hermit/SidWizard_V",	"SidWizard"		},
		{	"SidFactory/",			"SidFactory"	},
		{	"SidFactory_II/",		"SidFactory II"	},
		{	"DefleMask_",			"DefleMask"		},
		{	"SIDbase",				"SIDbase"		},
	};

	for ( const auto& [ id, name ] : editors )
	{
		if ( info.players.empty () || ! info.players.front ().starts_with ( id ) )
			continue;

		info.chipProfile = "emu-" + std::string ( name );

		chipSettings = {};
		chipSettings.filterCurve = 0.5;
		chipSettings.filterGain = 1.0;
	}

	info.chipSettings = describe ( chipSettings );
}
//-----------------------------------------------------------------------------

void TuneResolver::resolveAudio ()
{
	const auto	digi = sharedConfig->digis.getDigi ( path, info.players );

	info.digiMode = digi.mode;
	info.hasDigiPlayer = digi.hasDigiPlayer;
	info.isDigiCovered = digi.isCovered;
	info.digiChip = digi.chip;

	const auto	audio = sharedConfig->audio.getProfile ( path ).value_or ( profiles::AudioProfiles::Settings {} );

	info.stereoWidth = audio.width;
	info.bassAdjust = float ( audio.bass );
	info.fmAdjust = float ( audio.fm );
}
//-----------------------------------------------------------------------------

}
