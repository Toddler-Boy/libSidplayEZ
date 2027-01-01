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
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace libUltra64::tape
{

struct ProgramFile;

// A cassette, as the lengths of the pulses on it
class Tape final
{
public:
	struct Loaded;

	bool	isWriteProtected = false;

	// .tap files for the C64 and the VIC-20
	[[ nodiscard ]] static Loaded load ( std::span<const uint8_t> content );

	// Records them like SAVE does. What gets written to this one can't go back into their file
	[[ nodiscard ]] static std::unique_ptr<Tape> record ( std::span<const ProgramFile> programs );

	// From one falling edge of the signal to the next, in cycles of the clock below
	[[ nodiscard ]] const std::vector<uint32_t>& getPulses () const noexcept	{	return pulses;			}
	[[ nodiscard ]] double getClockFrequency () const noexcept					{	return clockFrequency;	}

	// The pulses the recorded programs start with
	[[ nodiscard ]] const std::vector<size_t>& getProgramStarts () const noexcept	{	return programStarts;	}

	[[ nodiscard ]] double getSeconds () const noexcept;

	// A tape often has several with some seconds of silence between them. What SAVE has written is always one of its own
	struct Part final
	{
		size_t		pulse = 0;			// the first one
		double		seconds = 0.0;		// since the start of the tape
		std::string	name;				// PETSCII without spaces at its end, empty = only SAVE gives it one
	};

	// In their order, the first one is always the start of the tape
	[[ nodiscard ]] std::vector<Part> findParts () const;

	/**
	* A new recording over the old one
	*
	* @param numOld how many it replaces, they can be more than there are
	*/
	void replacePulses ( size_t first, size_t numOld, std::span<const uint32_t> newPulses );

	// Something was recorded since the last save ()
	[[ nodiscard ]] bool hasChanged () const noexcept	{	return isChanged;	}

	/**
	* @return the new content of the .tap file
	*/
	[[ nodiscard ]] std::vector<uint8_t> save ();

private:
	std::vector<uint32_t>	pulses;
	std::vector<size_t>		programStarts;

	double	clockFrequency = 0.0;
	uint8_t	computer = 0;
	uint8_t	videoStandard = 0;
	bool	isChanged = false;
};
//-----------------------------------------------------------------------------

struct Tape::Loaded final
{
	std::unique_ptr<Tape>	tape;		// nullptr = there's an error
	std::string				error;
};
//-----------------------------------------------------------------------------

}
