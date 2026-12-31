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

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace libUltra64::tape
{

struct ProgramFile final
{
	std::string				name;			// PETSCII, up to 16 characters
	uint16_t				address = 0;
	std::vector<uint8_t>	bytes;
};
//-----------------------------------------------------------------------------

// The programs from a .t64 file. It's called a tape, but there's no recording in it
struct T64 final
{
	std::vector<ProgramFile>	programs;

	/**
	* @return the error, empty = all good
	*/
	[[ nodiscard ]] std::string load ( std::span<const uint8_t> content );
};
//-----------------------------------------------------------------------------

}
