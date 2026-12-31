#pragma once
/*
* This file is part of libUltra64, the disk formats are from VICE
*
* Copyright 2026 Michael Hartmann
* Copyright Andreas Boose, VICE Project
* Copyright Daniel Sladic, VICE Project
* Copyright Kajtar Zsolt, VICE Project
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

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "Disk.h"

namespace libUltra64::drive
{

/**
* The 5 1/4 inch ones, as bits. There are two tracks for each full one, the head also stops in between. The second side
* of a single sided one was never formatted
*/
class GcrDisk final : public Disk
{
public:
	static constexpr auto	numSides = 2;
	static constexpr auto	numHalfTracks = 84;

	struct Track final
	{
		std::vector<uint8_t>	bytes;		// never empty
		bool					hasChanged = false;
	};

	/**
	* @return the error, empty = all good
	*/
	[[ nodiscard ]] std::string load ( std::span<const uint8_t> content );

	[[ nodiscard ]] Kind getKind () const noexcept override		{	return isDoubleSided ? Kind::doubleSided : Kind::singleSided;	}
	[[ nodiscard ]] std::string getName () const override;
	[[ nodiscard ]] bool hasChanged () const noexcept override;
	[[ nodiscard ]] std::span<const uint8_t> save () override;

	[[ nodiscard ]] Track& getTrack ( const int side, const int halfTrack ) noexcept	{	return tracks[ size_t ( side ) ][ size_t ( halfTrack ) ];	}

private:
	std::vector<uint8_t>	file;
	bool					isBits = false;			// .g64 and .g71
	bool					isDoubleSided = false;

	std::array<std::array<Track, numHalfTracks>, numSides>	tracks;

	[[ nodiscard ]] std::string loadBits ();
	[[ nodiscard ]] std::string loadSectors ();

	void saveBits ( int side, int halfTrack );
	void saveSectors ( int side, int track );
};
//-----------------------------------------------------------------------------

}
