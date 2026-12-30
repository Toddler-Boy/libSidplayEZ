#pragma once
/*
* This file is part of libUltra64
*
* Copyright 2023-2026 Michael Hartmann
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

#include "Bank.h"

namespace libUltra64::c64
{

/**
* The video chip as the rest of the C64 sees it, it gets plugged in like the sound chips. It runs by
* itself with its own events, stops the CPU with Machine::setBusAvailable () and asks for
* interrupts with Machine::setIrq ()
*/
class VideoChip : public Bank
{
public:
	enum class Model : uint8_t
	{
		mos6567R56A,	// old NTSC
		mos6567R8,		// NTSC-M
		mos6569,		// PAL-B
		mos6572,		// PAL-N
		mos6573,		// PAL-M
	};

	virtual void setModel ( Model model ) noexcept = 0;

	// Also goes back to the first 16k of the memory
	virtual void reset () noexcept = 0;

	// CIA 2 selects the 16k it can see, this is their first address
	virtual void setMemoryBank ( uint16_t address ) noexcept = 0;

	// The light pen's line goes low and high
	virtual void triggerLightpen () noexcept = 0;
	virtual void clearLightpen () noexcept = 0;

protected:
	~VideoChip () = default;
};
//-----------------------------------------------------------------------------

}
