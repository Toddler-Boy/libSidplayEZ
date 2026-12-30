#pragma once
/*
* This file is part of libUltra64, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2024 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2000-2001 Simon White
* Copyright 1999-2002 Michael Schwendt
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
#include <span>
#include <string>
#include <vector>

#include "Info.h"

namespace libUltra64::c64 { class Mmu; }

namespace libUltra64::player::tune
{

/**
* What went wrong as a text, nullptr = nothing
*/
using Error = const char*;

// Where the parts of a file are, and what the loaders find out besides the Info
struct Layout final
{
	size_t		dataStart = 0;
	size_t		trailerSize = 0;	// behind the C64's data

	// One bit per song, from the 32nd on all have the last one
	uint32_t	timerDrivenSongs = ~0u;
};
//-----------------------------------------------------------------------------

/**
* A tune as it's in its file: PSID, RSID, or a Basic program as PRG, C64 or P00. The name decides
* about the programs, it can also be the one of a file in an archive
*/
class Tune final
{
public:
	static constexpr auto	maxSongs = 256u;

	[[ nodiscard ]] Error load ( const std::string& filename );
	[[ nodiscard ]] Error load ( const std::string& filename, std::vector<uint8_t> file );

	[[ nodiscard ]] bool isLoaded () const noexcept					{	return ! file.empty ();	}

	// Songs count from 1. One that doesn't exist becomes the start song
	void selectSong ( unsigned song ) noexcept;

	[[ nodiscard ]] const Info& getInfo () const noexcept				{	return info;	}
	[[ nodiscard ]] std::span<const uint8_t> getFile () const noexcept	{	return file;	}

	// Into the C64's memory, with the same traces that loading it from a disk leaves
	void copyTo ( c64::Mmu& memory ) const noexcept;

private:
	std::vector<uint8_t>	file;
	Layout	layout;
	Info	info;

	[[ nodiscard ]] Error parse ();
	[[ nodiscard ]] Error resolveAddresses ();
	[[ nodiscard ]] bool hasValidRelocation ();
	[[ nodiscard ]] bool runsOnRealC64 () const;
};
//-----------------------------------------------------------------------------

}
