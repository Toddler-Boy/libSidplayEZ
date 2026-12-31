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

#include "Cartridge.h"

#include "../Machine.h"

namespace libUltra64::c64
{

Cartridge::Cartridge ( Machine& _machine ) noexcept
	: machine ( _machine )
	, takeOverEvent ( *this, &Cartridge::runTakeOver )
{
}
//-----------------------------------------------------------------------------

void Cartridge::map ( const Mapping& mapping ) noexcept
{
	machine.getMemory ().mapCartridge ( mapping );
}
//-----------------------------------------------------------------------------

uint8_t Cartridge::readOpenBus () noexcept
{
	return machine.getMemory ().getLastReadByte ();
}
//-----------------------------------------------------------------------------

uint8_t Cartridge::readRom ( uint16_t ) noexcept
{
	return readOpenBus ();
}
//-----------------------------------------------------------------------------

void Cartridge::freeze () noexcept
{
	// Early enough for the vector, late enough for the instruction that's still running
	constexpr auto	delay = 3u;

	if ( ! hasFreezeButton () )
		return;

	machine.triggerNmi ();

	auto&	scheduler = machine.getScheduler ();

	scheduler.cancel ( takeOverEvent );
	scheduler.schedule ( takeOverEvent, delay, EVENT_CLOCK_PHI1 );
}
//-----------------------------------------------------------------------------

}
