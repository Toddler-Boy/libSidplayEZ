#pragma once
/*
* This file is part of libsidplayEZ, a SID player engine.
*
*  Copyright 2026 Michael Hartmann
*
*  This program is free software; you can redistribute it and/or modify
*  it under the terms of the GNU General Public License as published by
*  the Free Software Foundation; either version 2 of the License, or
*  (at your option) any later version.
*
*  This program is distributed in the hope that it will be useful,
*  but WITHOUT ANY WARRANTY; without even the implied warranty of
*  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
*  GNU General Public License for more details.
*
*  You should have received a copy of the GNU General Public License
*  along with this program; if not, write to the Free Software
*  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
*/

#include <cstdint>
#include <vector>

#include "../sidplayfp/SidTuneInfo.h"

// The rules version 5 adds to the PSID header, see SID_file_format.txt in the HVSC
namespace libsidplayfp::psidv5
{

// Both in the order of their header values
enum class PanLayout : uint8_t { standard, leftCenterRight, centerFirst, centered };
enum class PanMode : uint8_t { direct, reverse, group, spread };

/**
* The address of every chip, $D400 first
*
* @param multiSidConfig chip count in the low nibble, address configuration in the high one
* @param configStart address of the second chip as its two center nibbles, anything invalid means the default
* @param usesOpl whether $DF00-$DFFF belongs to an FM chip
* @throw loadError
*/
[[ nodiscard ]] std::vector<uint16_t> sidAddresses ( uint8_t multiSidConfig, uint8_t configStart, bool usesOpl );

/**
* The output channel of every chip
*/
[[ nodiscard ]] std::vector<SidTuneInfo::channel_t> sidChannels ( PanLayout layout, PanMode mode, int numChips );

}
