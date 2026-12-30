#pragma once
/*
* This file is part of libUltraSID
*
* Copyright 2025-2026 Michael Hartmann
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

#include "../config.h"

namespace libUltraSID::sid
{

/**
* A tune's first writes to the volume and the filter shift the output's DC, which would ring through
* the high-pass behind the chip as a pop. Until the first note the high-pass moves along with them.
* All of them, a single one left out rings even more. If they don't stop coming it's a digi, that has
* to pass as it is
*/
class StartupDeclick final
{
public:
	void reset () noexcept	{	*this = {};	}

	// When the tune's init routine is done
	void arm () noexcept
	{
		*this = {};
		isActive = true;
		isPending = true;
	}

	sidinline void clock ( const unsigned cycles ) noexcept
	{
		if ( ! isActive ) [[ likely ]]
			return;

		constexpr auto	minCycles = 100'000;
		constexpr auto	maxCycles = 15'000'000;		// some tunes start with a long silence

		passedCycles += int ( cycles );
		rapidCycles -= int ( cycles );

		if ( passedCycles >= maxCycles || ( passedCycles >= minCycles && hasNote ) )
			isActive = false;
	}

	sidinline void gateOn () noexcept	{	hasNote |= isActive;	}

	// To $D417 or $D418
	sidinline void write () noexcept
	{
		if ( ! isActive ) [[ likely ]]
			return;

		// Between one frame and the slowest digis
		constexpr auto	rapidGap = 8'000;
		constexpr auto	digiWrites = 16;

		numRapidWrites = rapidCycles > 0 ? numRapidWrites + 1 : 0;

		if ( numRapidWrites >= digiWrites ) [[ unlikely ]]
		{
			isActive = false;
			return;
		}

		rapidCycles = rapidGap;
		isPending = true;
	}

	// Does the high-pass have to settle with the next sample?
	bool	isPending = false;

private:
	bool	isActive = false;
	bool	hasNote = false;
	int		passedCycles = 0;
	int		rapidCycles = 0;		// left until a write isn't a rapid one anymore
	int		numRapidWrites = 0;
};
//-----------------------------------------------------------------------------

}
