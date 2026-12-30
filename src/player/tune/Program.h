#pragma once
/*
* This file is part of libUltra64, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2021 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2000-2001 Simon White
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

#include "Tune.h"

// Basic programs: PRG and C64 files, and those from the emulator PC64 (P00 to P99)
namespace libUltra64::player::tune::program
{

[[ nodiscard ]] bool isPrg ( const std::string& filename );
[[ nodiscard ]] bool isP00 ( std::span<const uint8_t> file, const std::string& filename );

[[ nodiscard ]] Error parsePrg ( std::span<const uint8_t> file, Info& info );
[[ nodiscard ]] Error parseP00 ( std::span<const uint8_t> file, const std::string& filename, Info& info, Layout& layout );
//-----------------------------------------------------------------------------

}
