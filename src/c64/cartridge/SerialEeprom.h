#pragma once
/*
* This file is part of libUltra64, based on VICE
*
* Copyright 2026 Michael Hartmann
* Copyright Groepaz, VICE Project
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

#include <array>
#include <cstdint>

namespace libUltra64::c64
{

// M93C86: 1024 words that stay when the power is off, one bit goes in or out with every clock
class SerialEeprom final
{
public:
	static constexpr auto	numWords = size_t ( 1024 );

	void reset () noexcept;

	void setLines ( bool isSelected, bool data, bool clock ) noexcept;
	[[ nodiscard ]] bool readData () noexcept;

	std::array<uint16_t, numWords>	words = [] {	std::array<uint16_t, numWords>	empty;	empty.fill ( 0xFFFF );	return empty;	} ();

	// Counts the changes of the words
	[[ nodiscard ]] unsigned getNumChanges () const noexcept	{	return numChanges;	}

private:
	unsigned	numChanges = 0;

	bool		isSelected = false;
	bool		clock = false;
	bool		output = false;
	bool		canWrite = false;
	bool		isReading = false;
	bool		hasWritten = false;		// it's busy after that when it gets selected again
	bool		isBusy = false;

	uint32_t	input = 0;				// what has come in since the start bit
	int			numBits = 0;

	uint16_t	place = 0;
	int			outputBit = 0;

	void addBit ( bool data ) noexcept;
	void nextOutputBit () noexcept;
	void write ( uint16_t first, size_t count, uint16_t value ) noexcept;
};
//-----------------------------------------------------------------------------

}
