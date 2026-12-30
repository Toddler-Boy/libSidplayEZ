#pragma once
/*
* This file is part of libUltra64, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2017 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2000-2004 Simon White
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
#include <vector>

namespace libUltra64::c64 { class Mmu; }
namespace libUltra64::player::tune { struct Info; }

namespace libUltra64::player::driver
{

// The small program in the C64's memory that starts a tune and calls its play routine
class PsidDriver final
{
public:
	// The tune info has to stay as long as the driver
	explicit PsidDriver ( const tune::Info& info ) noexcept : tune ( info )	{}

	// False if there's no room for it in memory
	[[ nodiscard ]] bool relocate ();

	// Before the tune gets there
	void install ( c64::Mmu& memory, bool isPal );

	// Holds 0 while the tune's init routine runs, then 1 until somebody writes something else
	[[ nodiscard ]] uint16_t getHandshakeAddress () const noexcept	{	return handshakeAddress;	}

private:
	const tune::Info&	tune;

	std::vector<uint8_t>		image;
	std::span<const uint8_t>	header;		// addresses of its entry points
	std::span<const uint8_t>	code;

	uint16_t	address = 0;
	uint16_t	handshakeAddress = 0;

	[[ nodiscard ]] int findPage () const noexcept;
	[[ nodiscard ]] bool isDataUnderBasicRom () const noexcept;
	[[ nodiscard ]] uint8_t bankFor ( uint16_t routine ) const noexcept;
};
//-----------------------------------------------------------------------------

}
