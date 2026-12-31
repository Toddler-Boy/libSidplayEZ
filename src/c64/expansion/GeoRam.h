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
#include <vector>

#include "RamExpansion.h"

namespace libUltra64::c64
{

/**
* The GeoRAM: 256 bytes of it are visible at $DE00, two registers at $DFFE and $DFFF select which ones. With all bits
* of the registers it has 4 MB
*/
class GeoRam final : public RamExpansion
{
public:
	static constexpr auto	maxSize = size_t ( 4 ) << 20;

	/**
	* @param size a power of two, from 64k up to the maximum
	*/
	explicit GeoRam ( size_t size = maxSize );

	// RamExpansion
	void reset () noexcept override;
	[[ nodiscard ]] bool answers ( uint16_t address, bool hasCartridge ) const noexcept override	{	return isWindow ( address );	}

	// Bank
	void poke ( uint16_t address, uint8_t value ) noexcept override;
	[[ nodiscard ]] uint8_t peek ( uint16_t address ) noexcept override;

private:
	std::vector<uint8_t>	memory;

	uint8_t		page = 0;		// of 256 bytes, 64 in a block
	uint8_t		block = 0;		// of 16k

	[[ nodiscard ]] static bool isWindow ( const uint16_t address ) noexcept	{	return address >> 8 == 0xDE;	}
	[[ nodiscard ]] uint8_t& at ( uint16_t address ) noexcept;
};
//-----------------------------------------------------------------------------

}
