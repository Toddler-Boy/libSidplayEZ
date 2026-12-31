#pragma once
/*
* This file is part of libUltra64, based on VICE
*
* Copyright 2026 Michael Hartmann
* Copyright Hannu Nuotio, VICE Project
* Copyright Marko Makela, VICE Project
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

#include "../../EventCallback.h"
#include "../../EventScheduler.h"

namespace libUltra64::c64
{

/**
* AM29F040, 512k that stay when the power is off. Commands are sequences of writes to certain addresses, erasing takes
* its time
*/
class Flash final
{
public:
	static constexpr auto	size = size_t ( 0x80000 );

	explicit Flash ( EventScheduler& scheduler );

	void reset () noexcept;

	[[ nodiscard ]] std::vector<uint8_t>& getContent () noexcept	{	return content;	}

	// It returns its content and not the state of a command
	[[ nodiscard ]] bool isPlain () const noexcept					{	return state <= State::eraseCommand;	}

	[[ nodiscard ]] uint8_t read ( uint32_t address ) noexcept;
	void write ( uint32_t address, uint8_t value ) noexcept;

	// Counts the changes of the content
	[[ nodiscard ]] unsigned getNumChanges () const noexcept		{	return numChanges;	}

private:
	static constexpr auto	sectorSize = size_t ( 0x10000 );

	enum class State : uint8_t
	{
		ready,

		// Parts of a command
		unlocked,
		command,
		program,
		eraseLocked,
		eraseUnlocked,
		eraseCommand,

		// Reading returns something else from here on
		programFailed,
		showsId,
		waitsForSectors,
		erasesSectors,
		isSuspended,
		erasesAll,
	};

	EventScheduler&			eventScheduler;
	std::vector<uint8_t>	content;
	unsigned				numChanges = 0;

	State		state = State::ready;
	State		restingState = State::ready;	// where a command ends, that's ready or showsId
	uint8_t		status = 0;
	uint8_t		sectors = 0;					// to erase, one bit for each

	EventCallback<Flash>	eraseEvent;
	void erase () noexcept;
	void eraseLater ( unsigned cycles ) noexcept;
};
//-----------------------------------------------------------------------------

}
