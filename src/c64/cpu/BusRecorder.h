#pragma once
/*
* This file is part of libUltra64
*
* Copyright 2027 Michael Hartmann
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

#include "CpuMemory.h"

namespace libUltra64::c64
{

// Between the CPU and its memory, for as long as somebody wants to know what's on the bus. At all other times that costs nothing
class BusRecorder final : public CpuMemory
{
public:
	explicit BusRecorder ( CpuMemory& _memory ) noexcept
		: memory ( _memory )
	{
		// Nothing is plain memory here, so every access comes by
		readMap.fill ( nullptr );
		writeMap.fill ( nullptr );
	}

	[[ nodiscard ]] uint8_t getLastByte () const noexcept		{	return lastByte;	}

	// From somebody who went straight to the memory
	void setLastByte ( const uint8_t value ) noexcept			{	lastByte = value;	}

private:
	CpuMemory&	memory;
	uint8_t		lastByte = 0;

	[[ nodiscard ]] uint8_t readOther ( const uint16_t address ) noexcept override			{	return lastByte = memory.cpuRead ( address );	}
	void writeOther ( const uint16_t address, const uint8_t value ) noexcept override		{	memory.cpuWrite ( address, lastByte = value );	}
};
//-----------------------------------------------------------------------------

}
