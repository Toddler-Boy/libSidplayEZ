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

// The 3 1/2 inch ones, as the bytes a floppy controller reads. Marks have a bit pattern that data never has
class MfmDisk final : public Disk
{
public:
	static constexpr auto	numSides = 2;
	static constexpr auto	maxTracks = 83;
	static constexpr auto	trackSize = 6250;

	// This bit in a byte = it's a mark
	static constexpr uint16_t	markBit = 0x100;
	static constexpr uint16_t	syncMark = markBit | 0xA1;

	struct Track final
	{
		std::vector<uint16_t>	bytes;		// always trackSize of them
		bool					hasChanged = false;
	};

	// Only these files have such a size
	[[ nodiscard ]] static bool isSize ( size_t size ) noexcept;

	/**
	* @return the error, empty = all good
	*/
	[[ nodiscard ]] std::string load ( std::span<const uint8_t> content );

	[[ nodiscard ]] Kind getKind () const noexcept override		{	return Kind::threeInch;	}
	[[ nodiscard ]] std::string getName () const override;
	[[ nodiscard ]] bool hasChanged () const noexcept override;
	[[ nodiscard ]] std::span<const uint8_t> save () override;

	[[ nodiscard ]] Track& getTrack ( const int side, const int track ) noexcept	{	return tracks[ size_t ( side ) ][ size_t ( track ) ];	}

	// The checksum behind everything
	[[ nodiscard ]] static uint16_t addToChecksum ( uint16_t checksum, uint8_t byte ) noexcept;

	// What it is after the marks and the byte behind them
	static constexpr uint16_t	headerChecksum = 0xB230;
	static constexpr uint16_t	dataChecksum = 0xE295;

private:
	static constexpr auto	minTracks = 80;
	static constexpr auto	sectorsPerTrack = 10;		// on each side
	static constexpr auto	sectorSize = 512;
	static constexpr auto	sectorSizeCode = 2;

	static constexpr auto	bytesPerTrack = size_t ( numSides * sectorsPerTrack * sectorSize );
	static constexpr auto	errorsPerTrack = size_t ( 40 );		// a code for every 256 bytes, some files have them behind the tracks

	static constexpr uint8_t	gapByte = 0x4E;
	static constexpr uint8_t	headerByte = 0xFE;
	static constexpr uint8_t	dataByte = 0xFB;

	// In the file
	[[ nodiscard ]] static size_t getPlace ( int side, int track, int sector ) noexcept;

	std::vector<uint8_t>	file;
	int						numTracks = 0;

	std::array<std::array<Track, maxTracks>, numSides>	tracks;

	void saveTrack ( int side, int track );
};
//-----------------------------------------------------------------------------

}
