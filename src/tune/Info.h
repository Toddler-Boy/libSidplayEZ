#pragma once
/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2017 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2000 Simon White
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

#include <cstdint>
#include <string>
#include <vector>

#include "../sid/DigiMode.h"
#include "../sid/Model.h"

namespace libUltraSID::tune
{

enum class Clock : uint8_t			{	unknown, pal, ntsc, any	};
enum class RequestedSid : uint8_t	{	unknown, mos6581, mos8580, any	};
enum class Channel : uint8_t		{	left, right, center	};

// What a tune needs around it, the last two run on a real C64
enum class Environment : uint8_t
{
	c64,		// the PSID driver with the C64's memory
	psid,		// made for PlaySID on the Amiga
	rsid,
	basic,
};
//-----------------------------------------------------------------------------

// Everything we know about a tune. All texts are UTF-8
struct Info final
{
	// Complete, with its path
	std::string	filename;

	std::string	title;
	std::string	author;
	std::string	released;

	// Of the whole file, empty for Basic programs
	std::string	md5;

	unsigned	numSongs = 0;
	unsigned	startSong = 0;
	unsigned	currentSong = 0;

	// What it plays on, one entry per chip
	std::vector<sid::Model>	models;
	std::vector<uint16_t>	addresses = { 0xD400 };
	std::vector<Channel>	channels;		// empty unless the tune asks for it

	bool		isNtsc = false;
	bool		usesFm = false;

	// How often its play routine gets called, e.g. "50 Hz VBI (PAL)"
	std::string	speed;

	// What the file itself says, our databases sometimes know better
	struct Header final
	{
		unsigned	startSong = 0;
		Clock		clock = Clock::unknown;
		std::vector<RequestedSid>	sids = { RequestedSid::unknown };
	};

	Header		header;

	//
	// The program
	//
	Environment	environment = Environment::c64;

	// By a CIA timer, otherwise with the screen
	bool		isTimerDriven = false;

	uint16_t	loadAddress = 0;
	uint16_t	initAddress = 0;
	uint16_t	playAddress = 0;	// 0 = the init routine takes care of it
	uint32_t	dataLength = 0;

	// Free memory for the driver: 0 = we have to find some, 0xFF = there isn't any
	uint8_t		relocStartPage = 0;
	uint8_t		relocPages = 0;

	// The programs it was made with, e.g. "Rob_Hubbard" or "GoatTracker_V2.x"
	std::vector<std::string>	players;

	//
	// What our databases say
	//
	std::string	chipProfile;
	bool		isChipProfileApproved = false;

	// The settings that aren't at their default as a text, the scanner looks for changes in it
	std::string	chipSettings;

	sid::DigiMode	digiMode = sid::DigiMode::nibble;
	bool			hasDigiPlayer = false;		// digis are likely, but not every song has them
	bool			isDigiCovered = false;		// the databases know if there are any
	int				digiChip = 0;				// the only one with digis, counted from 1. 0 = any

	int			stereoWidth = 0;		// %
	float		bassAdjust = 0.0f;		// dB
	float		fmAdjust = 0.0f;		// dB, the FM chip against the SIDs
};
//-----------------------------------------------------------------------------

}
