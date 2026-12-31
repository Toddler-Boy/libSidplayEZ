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

#include "SerialEeprom.h"

#include <algorithm>

namespace libUltra64::c64
{

void SerialEeprom::reset () noexcept
{
	isSelected = false;
	clock = false;
	output = false;
	canWrite = false;
	isReading = false;
	hasWritten = false;
	isBusy = false;
	input = 0;
	numBits = 0;
}
//-----------------------------------------------------------------------------

void SerialEeprom::setLines ( const bool newIsSelected, const bool data, const bool newClock ) noexcept
{
	if ( newIsSelected != isSelected )
	{
		isSelected = newIsSelected;
		isReading = false;
		input = 0;
		numBits = 0;

		// Writing starts when it isn't selected anymore
		if ( ! isSelected && hasWritten )
		{
			hasWritten = false;
			isBusy = true;
		}
	}

	if ( ! isSelected )
		return;

	if ( newClock && ! clock )
	{
		if ( isReading )
			nextOutputBit ();
		else
			addBit ( data );
	}

	clock = newClock;
}
//-----------------------------------------------------------------------------

bool SerialEeprom::readData () noexcept
{
	if ( ! isSelected )
		return false;

	// Programs wait for a ready after a busy, once is enough for them
	if ( isBusy )
	{
		isBusy = false;
		output = true;
		return false;
	}

	return output;
}
//-----------------------------------------------------------------------------

void SerialEeprom::nextOutputBit () noexcept
{
	output = words[ place ] >> outputBit & 1;

	if ( --outputBit < 0 )
	{
		outputBit = 15;
		place = uint16_t ( ( place + 1 ) % numWords );
	}
}
//-----------------------------------------------------------------------------

void SerialEeprom::write ( const uint16_t first, const size_t count, const uint16_t value ) noexcept
{
	if ( canWrite )
	{
		std::fill_n ( &words[ first ], count, value );
		++numChanges;
		hasWritten = true;
	}

	input = 0;
	numBits = 0;
}
//-----------------------------------------------------------------------------

// A start bit, two for the command and ten for the address. The commands without an address have two more there
void SerialEeprom::addBit ( const bool data ) noexcept
{
	constexpr auto	commandBits = 13;
	constexpr auto	writeBits = commandBits + 16;

	// Nothing starts without a one
	if ( numBits == 0 && ! data )
		return;

	input = input << 1 | ( data ? 1 : 0 );
	++numBits;

	if ( numBits < commandBits )
		return;

	const auto	command = numBits == commandBits ? input : input >> 16;
	const auto	address = uint16_t ( command & 0x3FF );
	const auto	isComplete = numBits == writeBits;

	enum { other, writeWord, readWord, eraseWord };
	enum { disableWrites, writeAll, eraseAll, enableWrites };

	switch ( command >> 10 & 3 )
	{
		case readWord:
			place = address;
			outputBit = 15;
			output = false;
			isReading = true;
			break;

		case eraseWord:
			write ( address, 1, 0xFFFF );
			break;

		case writeWord:
			if ( isComplete )
				write ( address, 1, uint16_t ( input ) );
			break;

		case other:
			switch ( address >> 8 )
			{
				case eraseAll:
					write ( 0, numWords, 0xFFFF );
					break;

				case writeAll:
					if ( isComplete )
						write ( 0, numWords, uint16_t ( input ) );
					break;

				case enableWrites:
				case disableWrites:
					canWrite = address >> 8 == enableWrites;
					input = 0;
					numBits = 0;
					break;
			}
			break;
	}
}
//-----------------------------------------------------------------------------

}
