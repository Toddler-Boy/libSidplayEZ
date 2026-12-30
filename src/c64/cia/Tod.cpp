/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2014 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2009-2014 VICE Project
* Copyright 2007-2010 Antti Lankila
* Copyright 2000 Simon White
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

#include "Tod.h"

#include "Cia.h"

namespace libUltraSID::c64
{

Tod::Tod ( EventScheduler& scheduler, Cia& _parent ) noexcept
	: eventScheduler ( scheduler )
	, parent ( _parent )
{
}
//-----------------------------------------------------------------------------

void Tod::reset () noexcept
{
	cycles = 0;
	ringCounter = 0;

	time = { 0, 0, 0, 1 };	// the most common value

	// Valid BCD, the hardware never shows anything else
	if ( powerOnSeed != 0 )
	{
		auto next = [ state = powerOnSeed ] ( const uint32_t range ) mutable
		{
			state = state * 1664525u + 1013904223u;
			return ( state >> 16 ) % range;
		};

		auto toBcd = [] ( const uint32_t value )	{	return uint8_t ( value / 10 << 4 | value % 10 );	};

		time[ tenths ] = uint8_t ( next ( 10 ) );
		time[ seconds ] = toBcd ( next ( 60 ) );
		time[ minutes ] = toBcd ( next ( 60 ) );
		time[ hours ] = toBcd ( next ( 12 ) + 1 );
		time[ hours ] |= next ( 2 ) << 7;
	}

	latched = time;
	alarm = {};

	isLatched = false;
	isStopped = powerOnSeed == 0;

	eventScheduler.schedule ( *this, 0, EVENT_CLOCK_PHI1 );
}
//-----------------------------------------------------------------------------

// Reading the hours holds the time, reading the tenths lets it go. The clock itself always runs on
uint8_t Tod::read ( const int reg ) noexcept
{
	if ( ! isLatched )
		latched = time;

	if ( reg == tenths )
		isLatched = false;
	else if ( reg == hours )
		isLatched = true;

	return latched[ size_t ( reg ) ];
}
//-----------------------------------------------------------------------------

void Tod::write ( const int reg, uint8_t value ) noexcept
{
	constexpr std::array<uint8_t, 4>	validBits = { 0x0F, 0x7F, 0x7F, 0x9F };

	value &= validBits[ size_t ( reg ) ];

	const auto	setsAlarm = ( parent.regs[ 0xF ] & 0x80 ) != 0;
	auto&		target = setsAlarm ? alarm : time;

	// Writing the hours stops the clock, the tenths start it again
	if ( ! setsAlarm )
	{
		if ( reg == hours )
		{
			isStopped = true;
		}
		else if ( reg == tenths && isStopped )
		{
			ringCounter = 0;
			isStopped = false;
		}
	}

	if ( target[ size_t ( reg ) ] == value )
		return;

	// AM and PM swap at 12
	if ( ! setsAlarm && reg == hours && ( value & 0x1F ) == 0x12 )
		value ^= 0x80;

	target[ size_t ( reg ) ] = value;
	checkAlarm ();
}
//-----------------------------------------------------------------------------

/**
* The power line's 50 or 60 Hz become tenths of a second in a ring counter: 000, 001, 011, 111, 110,
* 100. It ends at 110 for 50 Hz or at 100 for 60 Hz, one tick later the tenths move on. The bits are
* mirrored here
*/
void Tod::event () noexcept
{
	cycles += period;
	eventScheduler.schedule ( *this, unsigned ( cycles >> fractionBits ) );
	cycles &= ( 1 << fractionBits ) - 1;

	if ( isStopped )
		return;

	const auto	is50Hz = ( parent.regs[ 0xE ] & 0x80 ) != 0;

	if ( ringCounter == ( is50Hz ? 3u : 1u ) )
	{
		ringCounter = 0;
		advance ();
	}
	else
	{
		ringCounter = ringCounter >> 1 | ( ~ringCounter << 2 & 4 );
	}
}
//-----------------------------------------------------------------------------

void Tod::advance () noexcept
{
	// Every digit is a counter of its own, that matters after a write with invalid BCD
	auto wraps = [] ( uint8_t& digits, const int shift, const int bits, const int end )
	{
		const auto	mask = ( ( 1 << bits ) - 1 ) << shift;
		const auto	next = ( ( digits >> shift ) + 1 ) & ( ( 1 << bits ) - 1 );
		const auto	isAtEnd = next == end;

		digits = uint8_t ( ( digits & ~mask ) | ( isAtEnd ? 0 : next << shift ) );
		return isAtEnd;
	};

	const auto	isNextHour = wraps ( time[ tenths ], 0, 4, 10 )
							&& wraps ( time[ seconds ], 0, 4, 10 ) && wraps ( time[ seconds ], 4, 3, 6 )
							&& wraps ( time[ minutes ], 0, 4, 10 ) && wraps ( time[ minutes ], 4, 3, 6 );

	if ( isNextHour )
	{
		auto&		hour = time[ hours ];
		const auto	digits = hour & 0x1F;
		const auto	isPm = hour & 0x80;

		if ( digits == 0x12 )
			hour = uint8_t ( 0x01 | isPm );
		else if ( digits == 0x09 )
			hour = uint8_t ( 0x10 | isPm );
		else if ( digits == 0x11 )
			hour = uint8_t ( 0x12 | ( isPm ^ 0x80 ) );
		else
			hour = uint8_t ( ( digits & 0x10 ) | ( ( digits + 1 ) & 0x0F ) | isPm );
	}

	checkAlarm ();
}
//-----------------------------------------------------------------------------

void Tod::checkAlarm () noexcept
{
	if ( alarm == time )
		parent.todAlarm ();
}
//-----------------------------------------------------------------------------

}
