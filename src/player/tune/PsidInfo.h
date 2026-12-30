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

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

// Title, author and released of PSID and RSID files, as stored behind the numbers in the header
namespace libUltra64::player::tune::psidinfo
{

constexpr auto	areaSize = size_t ( 96 );
constexpr auto	fieldSize = areaSize / 3;

// Two terminators have to fit in between
constexpr auto	maxTotalLength = areaSize - 2;

using Texts = std::array<std::string, 3>;

// Everything past 96 bytes is ignored, a shorter area reads as if there were zeros behind it
[[ nodiscard ]] Texts read ( uint16_t version, std::span<const uint8_t> area );

// The version 5 layout, as the format description recommends it. Empty if they don't fit
[[ nodiscard ]] std::optional<std::array<uint8_t, areaSize>> writeV5 ( const Texts& strings );
//-----------------------------------------------------------------------------

}
