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

namespace libUltra64::c64
{

// The content of a .crt file
struct CartridgeFile final
{
	struct Chip final
	{
		uint16_t				bank = 0;
		uint16_t				address = 0;
		std::vector<uint8_t>	bytes;
	};

	uint16_t			type = 0;		// the hardware, see http://vice-emu.sourceforge.io/vice_17.html
	uint8_t				variant = 0;
	std::string			name;
	std::vector<Chip>	chips;

	/**
	* @return the error, empty = all good
	*/
	[[ nodiscard ]] std::string load ( std::span<const uint8_t> content );
};
//-----------------------------------------------------------------------------

}
