#pragma once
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

#include <string>

#include "AudioProfiles.h"
#include "ChipProfiles.h"
#include "DigiProfiles.h"
#include "SidId.h"
#include "TuneOverrides.h"

namespace libUltra64::player::profiles
{

/**
* All our databases about tunes, for any number of players at the same time. To change one of them,
* copy it, load the new file into the copy and give that to the next players
*/
struct SharedConfig final
{
	sidid::PlayerDatabase	playerIds;
	ChipProfiles	chips;
	AudioProfiles	audio;
	TuneOverrides	overrides;
	DigiProfiles	digis;

	bool loadPlayerIds ( const char* const filename )			{	return playerIds.loadSignatures ( filename );	}
	bool loadPlayerIdsText ( const std::string& text )			{	return playerIds.loadSignaturesText ( text );	}

	// All return a description of the first cell that can't be used, empty = none
	std::string loadChipProfiles ( const std::string& csv, const bool merge = false )	{	return chips.setProfiles ( csv, merge );	}
	std::string loadAudioProfiles ( const std::string& csv )	{	return audio.setProfiles ( csv );		}
	std::string loadTuneOverrides ( const std::string& csv )	{	return overrides.setOverrides ( csv );	}
	std::string loadDigiPlayers ( const std::string& csv )		{	return digis.setDigiPlayers ( csv );	}
	std::string loadDigiTunes ( const std::string& csv )		{	return digis.setDigiTunes ( csv );		}
};
//-----------------------------------------------------------------------------

}
