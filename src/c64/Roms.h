#pragma once
/*
* This file is part of libUltra64, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2012-2021 Leandro Nini <drfiemost@users.sourceforge.net>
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

#include <algorithm>
#include <array>
#include <cstdint>

#include "../Endian.h"
#include "cpu/Opcodes.h"

namespace libUltra64::c64
{

template <size_t size>
class Rom
{
	static_assert ( ( size & ( size - 1 ) ) == 0 );

public:
	// nullptr leaves it as it is
	void set ( const uint8_t* const source ) noexcept
	{
		if ( source )
			std::copy_n ( source, size, data.begin () );
	}

	[[ nodiscard ]] uint8_t* at ( const uint16_t address ) noexcept				{	return &data[ address & ( size - 1 ) ];	}
	[[ nodiscard ]] const uint8_t* at ( const uint16_t address ) const noexcept	{	return &data[ address & ( size - 1 ) ];	}

protected:
	std::array<uint8_t, size>	data = {};

	template <typename... Bytes>
	void put ( const uint16_t address, const Bytes... bytes ) noexcept
	{
		auto	p = at ( address );
		( ( *p++ = uint8_t ( bytes ) ), ... );
	}

	void putWord ( const uint16_t address, const uint16_t value ) noexcept	{	writeWord ( at ( address ), value );	}
};
//-----------------------------------------------------------------------------

// $E000-$FFFF
class KernalRom final : public Rom<0x2000>
{
public:
	KernalRom () noexcept	{	set ( nullptr );	}

	// Without a ROM there's just enough of it for interrupts
	void set ( const uint8_t* const source ) noexcept
	{
		Rom::set ( source );

		if ( ! source )
			writeStub ();

		resetVector = readWord ( at ( 0xFFFC ) );
	}

	void reset () noexcept											{	putWord ( 0xFFFC, resetVector );	}
	void installResetHook ( const uint16_t address ) noexcept		{	putWord ( 0xFFFC, address );		}

private:
	uint16_t	resetVector = 0;

	void writeStub () noexcept
	{
		data.fill ( NOPn );

		auto saveRegisters = [ this ] ( const uint16_t address )	{	put ( address, PHAn, TXAn, PHAn, TYAn, PHAn );	};
		auto restoreRegisters = [ this ] ( const uint16_t address )	{	put ( address, PLAn, TAYn, PLAn, TAXn, PLAn );	};

		// IRQ
		saveRegisters ( 0xFF48 );
		put ( 0xFF4D, JMPi );
		putWord ( 0xFF4E, 0x0314 );

		put ( 0xEA31, JMPw );
		putWord ( 0xEA32, 0xEA7E );

		put ( 0xEA7E, NOPa );	// acknowledges it
		putWord ( 0xEA7F, 0xDC0D );
		restoreRegisters ( 0xEA81 );
		put ( 0xEA86, RTIn );

		// SCNKEY, some unclean rips call it
		put ( 0xEA87, RTSn );

		// Reset
		put ( 0xFCE2, 0x02 );	// halts

		// NMI
		put ( 0xFE43, SEIn, JMPi );
		putWord ( 0xFE45, 0x0318 );
		saveRegisters ( 0xFE47 );
		restoreRegisters ( 0xFEBC );
		put ( 0xFEC1, RTIn );

		// Vectors
		putWord ( 0xFFFA, 0xFE43 );
		putWord ( 0xFFFC, 0xFCE2 );
		putWord ( 0xFFFE, 0xFF48 );
	}
};
//-----------------------------------------------------------------------------

// $A000-$BFFF
class BasicRom final : public Rom<0x2000>
{
public:
	void set ( const uint8_t* const source ) noexcept
	{
		Rom::set ( source );

		std::copy_n ( at ( warmStart ), originalWarmStart.size (), originalWarmStart.begin () );
		std::copy_n ( at ( subtuneCode ), originalSubtuneCode.size (), originalSubtuneCode.begin () );
	}

	void reset () noexcept
	{
		std::ranges::copy ( originalWarmStart, at ( warmStart ) );
		std::ranges::copy ( originalSubtuneCode, at ( subtuneCode ) );
	}

	void installTrap ( const uint16_t address ) noexcept
	{
		put ( warmStart, JMPw );
		putWord ( warmStart + 1, address );
	}

	void setSubtune ( const uint8_t tune ) noexcept
	{
		put ( subtuneCode, LDAb, tune, STAa );
		putWord ( subtuneCode + 3, 0x030C );
		put ( subtuneCode + 5, JSRw );
		putWord ( subtuneCode + 6, 0xA82C );
		put ( subtuneCode + 8, JMPw );
		putWord ( subtuneCode + 9, 0xA7B1 );
	}

private:
	static constexpr uint16_t	warmStart = 0xA7AE;
	static constexpr uint16_t	subtuneCode = 0xBF53;

	std::array<uint8_t, 3>	originalWarmStart = {};
	std::array<uint8_t, 11>	originalSubtuneCode = {};
};
//-----------------------------------------------------------------------------

}
