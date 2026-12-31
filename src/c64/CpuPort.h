#pragma once
/*
* This file is part of libUltra64, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2012-2021 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2009-2014 VICE Project
* Copyright 2010 Antti Lankila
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

#include "../Event.h"

namespace libUltra64::c64
{

/**
* The CPU's port at $00 and $01, based on VICE. Its bits 6 and 7 aren't connected: as inputs they
* keep the last output for a while, like a capacitor. How long depends on the chip and its
* temperature, about 350 ms on a 6510 and 1500 ms on an 8500
*/
class CpuPort final
{
public:
	void reset () noexcept
	{
		floating6 = {};
		floating7 = {};

		direction = 0;
		data = 0;
		pins = 0;

		update ();
	}

	[[ nodiscard ]] uint8_t readDirection () const noexcept	{	return direction;	}

	/**
	* @param isTapeButtonDown pulls down bit 4
	*/
	[[ nodiscard ]] uint8_t readData ( const event_clock_t now, const bool isTapeButtonDown ) noexcept
	{
		auto	value = dataRead;

		if ( isTapeButtonDown && ! ( direction & 0x10 ) )
			value &= uint8_t ( ~0x10 );

		if ( ! ( direction & 0x40 ) )
			value = uint8_t ( ( value & ~0x40 ) | floating6.read ( now ) );

		if ( ! ( direction & 0x80 ) )
			value = uint8_t ( ( value & ~0x80 ) | floating7.read ( now ) );

		return value;
	}

	void writeDirection ( const uint8_t value, const event_clock_t now ) noexcept
	{
		// Some of the charge stays when an output becomes an input
		const auto	nowInputs = direction & ~value;

		if ( nowInputs & 0x40 )
			floating6.charge ( data & 0x40, now );

		if ( nowInputs & 0x80 )
			floating7.charge ( data & 0x80, now );

		direction = value;
		update ();
	}

	void writeData ( const uint8_t value, const event_clock_t now ) noexcept
	{
		if ( direction & 0x40 )
			floating6.charge ( value & 0x40, now );

		if ( direction & 0x80 )
			floating7.charge ( value & 0x80, now );

		data = value;
		update ();
	}

	// Bits 5 and 3 go to the tape recorder. The motor runs while its line isn't high
	[[ nodiscard ]] bool isTapeMotorOn () const noexcept		{	return ( direction & data & 0x20 ) == 0;	}
	[[ nodiscard ]] bool isTapeWriteLineHigh () const noexcept	{	return ( ( data | ~direction ) & 0x08 ) != 0;	}

	// LORAM, HIRAM and CHAREN
	[[ nodiscard ]] uint8_t getMemoryLines () const noexcept	{	return ( data | ~direction ) & 7;	}

private:
	struct FloatingBit
	{
		uint8_t			value = 0;
		event_clock_t	chargedUntil = 0;

		void charge ( const int newValue, const event_clock_t now ) noexcept
		{
			constexpr event_clock_t	fallOffCycles = 350'000;

			value = uint8_t ( newValue );
			chargedUntil = now + fallOffCycles;
		}

		[[ nodiscard ]] uint8_t read ( const event_clock_t now ) noexcept
		{
			if ( chargedUntil < now )
				value = 0;

			return value;
		}
	};

	FloatingBit	floating6;
	FloatingBit	floating7;

	uint8_t	direction;	// 1 = output
	uint8_t	data;
	uint8_t	dataRead;
	uint8_t	pins;

	void update () noexcept
	{
		// Only outputs drive their pins
		pins = uint8_t ( ( pins & ~direction ) | ( data & direction ) );

		dataRead = uint8_t ( ( data | ~direction ) & ( pins | 0x17 ) );

		if ( ! ( direction & 0x20 ) )
			dataRead &= ~0x20;
	}
};
//-----------------------------------------------------------------------------

}
