#pragma once
/*
* This file is part of libUltra64, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2022 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2000-2001 Simon White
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

#include "Bank.h"
#include "Mmu.h"

namespace libUltra64::c64
{

// $D000-$DFFF, one bank for each page
class IoArea final
{
public:
	void setBank ( const int page, Bank* const bank ) noexcept		{	banks[ size_t ( page ) ] = bank;	}
	[[ nodiscard ]] Bank* getBank ( const int page ) const noexcept	{	return banks[ size_t ( page ) ];	}

	[[ nodiscard ]] sidinline uint8_t peek ( const uint16_t address ) noexcept		{	return banks[ address >> 8 & 0xF ]->peek ( address );	}
	sidinline void poke ( const uint16_t address, const uint8_t value ) noexcept	{	banks[ address >> 8 & 0xF ]->poke ( address, value );	}

private:
	std::array<Bank*, 16>	banks = {};
};
//-----------------------------------------------------------------------------

// $D800-$DBFF, 4 bits per address
class ColorRam final : public Bank
{
public:
	void reset () noexcept								{	ram.fill ( 0 );		}
	void setVideoChip ( VideoChip& chip ) noexcept		{	videoChip = &chip;	}

	// For the video chip
	[[ nodiscard ]] uint8_t read ( const uint16_t address ) const noexcept	{	return ram[ address & 0x3FF ];	}

	sidinline void poke ( const uint16_t address, const uint8_t value ) noexcept override
	{
		auto&	color = ram[ address & 0x3FF ];

		if ( color == ( value & 0xF ) )
			return;

		videoChip->beforeWrite ( address, value );
		color = value & 0xF;
	}

	[[ nodiscard ]] sidinline uint8_t peek ( const uint16_t address ) noexcept override		{	return ram[ address & 0x3FF ];	}

private:
	std::array<uint8_t, 0x400>	ram;
	VideoChip*					videoChip = nullptr;
};
//-----------------------------------------------------------------------------

// Addresses without a device return what was left on the bus
class OpenBus final : public Bank
{
public:
	explicit OpenBus ( Mmu& _mmu ) : mmu ( _mmu )	{}

	sidinline void poke ( uint16_t, uint8_t ) noexcept override				{}
	[[ nodiscard ]] sidinline uint8_t peek ( uint16_t ) noexcept override	{	return mmu.getLastReadByte ();	}

private:
	Mmu&	mmu;
};
//-----------------------------------------------------------------------------

// A page with extra SIDs, each takes 32 bytes. The rest stays what it was
class SidPage final : public Bank
{
public:
	explicit SidPage ( Bank* const rest ) noexcept	{	slots.fill ( rest );	}

	void setSid ( const uint16_t address, Bank* const sid ) noexcept	{	slotAt ( address ) = sid;	}

	sidinline void poke ( const uint16_t address, const uint8_t value ) noexcept override	{	slotAt ( address )->poke ( address, value );	}
	[[ nodiscard ]] sidinline uint8_t peek ( const uint16_t address ) noexcept override		{	return slotAt ( address )->peek ( address );	}

private:
	std::array<Bank*, 8>	slots;

	[[ nodiscard ]] sidinline Bank*& slotAt ( const uint16_t address ) noexcept	{	return slots[ address >> 5 & 7 ];	}
};
//-----------------------------------------------------------------------------

}
