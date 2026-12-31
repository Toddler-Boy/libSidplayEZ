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

#include "Flash.h"

#include <algorithm>
#include <bit>

namespace libUltra64::c64
{

// Cycles
constexpr auto	sectorWaitTime = 50u;
constexpr auto	sectorEraseTime = 1'000'000u;
constexpr auto	fullEraseTime = 8'000'000u;

//-----------------------------------------------------------------------------

Flash::Flash ( EventScheduler& scheduler )
	: eventScheduler ( scheduler )
	, content ( size, 0xFF )
	, eraseEvent ( *this, &Flash::erase )
{
}
//-----------------------------------------------------------------------------

void Flash::reset () noexcept
{
	eventScheduler.cancel ( eraseEvent );

	state = State::ready;
	restingState = State::ready;
	status = 0;
	sectors = 0;
}
//-----------------------------------------------------------------------------

void Flash::eraseLater ( const unsigned cycles ) noexcept
{
	eventScheduler.cancel ( eraseEvent );
	eventScheduler.schedule ( eraseEvent, cycles, EVENT_CLOCK_PHI1 );
}
//-----------------------------------------------------------------------------

void Flash::erase () noexcept
{
	switch ( state )
	{
		case State::waitsForSectors:
			state = State::erasesSectors;
			eraseLater ( sectorEraseTime );
			break;

		case State::erasesSectors:
			if ( sectors )
			{
				std::fill_n ( &content[ size_t ( std::countr_zero ( sectors ) ) * sectorSize ], sectorSize, uint8_t ( 0xFF ) );
				++numChanges;

				sectors &= uint8_t ( sectors - 1 );
			}

			if ( sectors )
				eraseLater ( sectorEraseTime );
			else
				state = restingState;
			break;

		case State::erasesAll:
			std::ranges::fill ( content, uint8_t ( 0xFF ) );
			++numChanges;
			state = restingState;
			break;

		default:
			break;
	}
}
//-----------------------------------------------------------------------------

uint8_t Flash::read ( const uint32_t address ) noexcept
{
	constexpr uint8_t	manufacturer = 0x01;
	constexpr uint8_t	device = 0xA4;

	constexpr uint8_t	toggleBit = 0x40;
	constexpr uint8_t	timeoutBit = 0x20;
	constexpr uint8_t	eraseBit = 0x08;

	switch ( state )
	{
		case State::showsId:
			switch ( address & 0xFF )
			{
				case 0:		return manufacturer;
				case 1:		return device;
				case 2:		return 0;		// not write protected
				default:	return content[ address ];
			}

		// The highest bit is the opposite of the one it should have written
		case State::programFailed:
			return uint8_t ( ( ~status & 0x80 ) | ( eventScheduler.getTime ( EVENT_CLOCK_PHI2 ) & 2 ? toggleBit : 0 ) | timeoutBit );

		case State::waitsForSectors:
		case State::erasesSectors:
		case State::isSuspended:
		case State::erasesAll:
		{
			const auto	value = uint8_t ( status | ( state == State::waitsForSectors ? 0 : eraseBit ) );
			status ^= toggleBit;
			return value;
		}

		default:
			return content[ address ];
	}
}
//-----------------------------------------------------------------------------

void Flash::write ( const uint32_t address, const uint8_t value ) noexcept
{
	const auto	isKey1 = ( address & 0x7FF ) == 0x555;
	const auto	isKey2 = ( address & 0x7FF ) == 0x2AA;

	switch ( state )
	{
		case State::ready:
			if ( isKey1 && value == 0xAA )
				state = State::unlocked;
			break;

		case State::unlocked:
			state = isKey2 && value == 0x55 ? State::command : restingState;
			break;

		case State::command:
			state = restingState;

			if ( isKey1 )
			{
				switch ( value )
				{
					case 0x80:	state = State::eraseLocked;					break;
					case 0x90:	state = restingState = State::showsId;		break;
					case 0xA0:	state = State::program;						break;
					case 0xF0:	state = restingState = State::ready;		break;
					default:	break;
				}
			}
			break;

		// It can only turn ones into zeros
		case State::program:
			content[ address ] &= value;
			++numChanges;

			status = value;
			state = content[ address ] == value ? restingState : State::programFailed;
			break;

		case State::eraseLocked:
			state = isKey1 && value == 0xAA ? State::eraseUnlocked : restingState;
			break;

		case State::eraseUnlocked:
			state = isKey2 && value == 0x55 ? State::eraseCommand : restingState;
			break;

		case State::eraseCommand:
			state = restingState;
			status = 0;

			if ( isKey1 && value == 0x10 )
			{
				state = State::erasesAll;
				eraseLater ( fullEraseTime );
			}
			else if ( value == 0x30 )
			{
				state = State::waitsForSectors;
				sectors = uint8_t ( 1 << ( address / sectorSize ) );
				eraseLater ( sectorWaitTime );
			}
			break;

		case State::waitsForSectors:
			if ( value == 0x30 )
			{
				sectors |= uint8_t ( 1 << ( address / sectorSize ) );
			}
			else
			{
				state = restingState;
				sectors = 0;
				eventScheduler.cancel ( eraseEvent );
			}
			break;

		case State::erasesSectors:
			if ( value == 0xB0 )
			{
				state = State::isSuspended;
				eventScheduler.cancel ( eraseEvent );
			}
			break;

		case State::isSuspended:
			if ( value == 0x30 )
			{
				state = State::erasesSectors;
				eraseLater ( sectorEraseTime );
			}
			break;

		case State::programFailed:
		case State::showsId:
			if ( isKey1 && value == 0xAA )
				state = State::unlocked;
			else if ( value == 0xF0 )
				state = restingState = State::ready;
			break;

		case State::erasesAll:
			break;
	}
}
//-----------------------------------------------------------------------------

}
