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

#include "../Bank.h"

namespace libUltra64::c64
{

// More memory in the expansion port, next to a cartridge. It gets all writes to $DE00-$DFFF, and answers some of the reads
class RamExpansion : public Bank
{
public:
	virtual ~RamExpansion () = default;

	// Power on, that also clears its memory
	virtual void reset () noexcept = 0;

	/**
	* @param hasCartridge there's also a cartridge that could answer
	*/
	[[ nodiscard ]] virtual bool answers ( uint16_t address, bool hasCartridge ) const noexcept = 0;

	// The CPU has written to $FF00, see Mmu::setTrigger ()
	virtual void trigger () noexcept	{}
};
//-----------------------------------------------------------------------------

}
