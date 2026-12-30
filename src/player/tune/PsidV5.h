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

#include "Info.h"
#include "Tune.h"

// The rules version 5 adds to the PSID header, see SID_file_format.txt in the HVSC
namespace libUltra64::player::tune::psidv5
{

// Both in the order of their header values
enum class PanLayout : uint8_t	{	standard, leftCenterRight, centerFirst, centered	};
enum class PanMode : uint8_t	{	direct, reverse, group, spread	};
//-----------------------------------------------------------------------------

/**
* @param multiSidConfig number of chips in the low nibble, address configuration in the high one
* @param configStart the two middle digits of the second chip's address, anything invalid means the default
* @param usesOpl true = $DF00-$DFFF belongs to an FM chip
* @param addresses gets one entry per chip, $D400 first
*/
[[ nodiscard ]] Error placeSids ( uint8_t multiSidConfig, uint8_t configStart, bool usesOpl, std::vector<uint16_t>& addresses );

// One entry per chip
[[ nodiscard ]] std::vector<Channel> sidChannels ( PanLayout layout, PanMode mode, int numChips );
//-----------------------------------------------------------------------------

}
