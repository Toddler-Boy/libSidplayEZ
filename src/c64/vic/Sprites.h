#pragma once
/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2014 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2009-2014 VICE Project
* Copyright 2007-2010 Antti Lankila
* Copyright 2001 Simon White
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
#include <cstdint>

#include "../../config.h"

namespace libUltraSID::c64
{

// When the sprites need the bus. Every sprite has 63 bytes, MC counts them and MCBASE is where a line starts
class Sprites final
{
public:
	explicit Sprites ( const uint8_t* const regs ) noexcept
		: enabled ( regs[ 0x15 ] )
		, yExpansion ( regs[ 0x17 ] )
	{
		reset ();
	}

	sidinline void reset () noexcept
	{
		expansionFlipFlop = 0xFF;
		dma = 0;

		std::ranges::fill ( mcBase, 0 );
		std::ranges::fill ( mc, 0 );
	}

	// The DMA of a line is done
	sidinline void updateMc () noexcept
	{
		uint8_t	mask = 1;

		for ( auto i = 0u; i < numSprites; i++, mask <<= 1 )
			if ( dma & mask )
				mc[ i ] = ( mc[ i ] + 3 ) & 0x3F;
	}

	sidinline void updateMcBase () noexcept
	{
		uint8_t	mask = 1;

		for ( auto i = 0u; i < numSprites; i++, mask <<= 1 )
		{
			if ( expansionFlipFlop & mask )
			{
				mcBase[ i ] = mc[ i ];

				if ( mcBase[ i ] == 0x3F )
					dma &= ~mask;
			}
		}
	}

	// Expanded sprites show every line twice
	sidinline void checkExpansion () noexcept	{	expansionFlipFlop ^= dma & yExpansion;			}

	sidinline void checkDisplay () noexcept		{	std::copy_n ( mcBase, numSprites, mc );			}

	// Starts the DMA of the sprites that begin in this line
	sidinline void checkDma ( const unsigned rasterY, const uint8_t* const regs ) noexcept
	{
		const auto	y = uint8_t ( rasterY & 0xFF );
		uint8_t		mask = 1;

		for ( auto i = 0u; i < numSprites; i++, mask <<= 1 )
		{
			if ( ( enabled & mask ) && y == regs[ ( i << 1 ) + 1 ] && ! ( dma & mask ) )
			{
				dma |= mask;
				mcBase[ i ] = 0;
				expansionFlipFlop |= mask;
			}
		}
	}

	// A write to the expansion register
	sidinline void lineCrunch ( const uint8_t value, const unsigned lineCycle ) noexcept
	{
		uint8_t	mask = 1;

		for ( auto i = 0u; i < numSprites; i++, mask <<= 1 )
		{
			if ( ! ( value & mask ) && ! ( expansionFlipFlop & mask ) )
			{
				// Sprite crunch: the counter gets a mix of both. MCBASE follows in the next cycle
				if ( lineCycle == 14 )
					mc[ i ] = ( 0x2A & ( mcBase[ i ] & mc[ i ] ) ) | ( 0x15 & ( mcBase[ i ] | mc[ i ] ) );

				expansionFlipFlop |= mask;
			}
		}
	}

	// Would a whole line leave everything here as it is?
	[[ nodiscard ]] sidinline bool areIdle () const noexcept	{	return ! enabled && ! dma && std::ranges::equal ( mc, mcBase );	}

	// Do any of these need the bus? One bit for each sprite
	[[ nodiscard ]] sidinline bool isDma ( const unsigned mask ) const noexcept	{	return dma & mask;	}

private:
	static constexpr auto	numSprites = 8;

	// The VIC's registers
	const uint8_t&	enabled;
	const uint8_t&	yExpansion;

	uint8_t	expansionFlipFlop;
	uint8_t	dma;
	uint8_t	mcBase[ numSprites ];
	uint8_t	mc[ numSprites ];
};
//-----------------------------------------------------------------------------

}
