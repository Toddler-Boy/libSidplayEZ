#pragma once
/*
* This file is part of libUltra64, based on libsidplayfp
*
* Copyright 2026 Michael Hartmann
* Copyright 2013-2014 Leandro Nini
* Copyright 2001 Dag Lem <resid@nimrod.no>
* Copyright 1989-1997 André Fachat (a.fachat@physik.tu-chemnitz.de)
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

namespace libUltra64::player::driver
{

/**
* Moves the program in an o65 file to another address. A small part of reloc65 from the
* cross-assembler suite xa65, as Dag Lem adapted it for VSID
*
* @return the program inside of the image, empty when the image isn't one we can read
*/
[[ nodiscard ]] std::span<uint8_t> relocate65 ( std::span<uint8_t> image, int address ) noexcept;
//-----------------------------------------------------------------------------

}
