#pragma once
/*
* This file is part of libUltra64, based on the cycle-exact VIC-II of VICE
*
* Copyright 2026 Michael Hartmann
* Copyright Daniel Kahlin, VICE Project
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

#include "../VideoChip.h"

namespace libUltra64::c64
{

// What the VIC reads in the first half of a cycle
enum VicFetch : uint8_t
{
	fetchIdle,
	fetchRefresh,
	fetchGraphics,
	fetchSpritePointer,		// and the sprite's first byte in the second half
	fetchSpriteData,		// its second byte, and the third one in the second half
};
//-----------------------------------------------------------------------------

// What else it does in a cycle
enum VicAction : uint16_t
{
	matrixBus		= 1 << 0,	// in a bad line it needs the bus
	matrixFetch		= 1 << 1,	// a character and its color, in the second half
	startRow		= 1 << 2,
	endRow			= 1 << 3,

	spriteCrunch	= 1 << 4,	// a write to $D017 can mix up a sprite's counters
	spriteEnd		= 1 << 5,	// are all 63 bytes read?
	spriteDma		= 1 << 6,	// does one start in this line?
	spriteExpansion	= 1 << 7,
	spriteDisplay	= 1 << 8,

	// For 38 and 40 columns
	openBorder38	= 1 << 9,
	openBorder40	= 1 << 10,
	closeBorder38	= 1 << 11,
	closeBorder40	= 1 << 12,
};
//-----------------------------------------------------------------------------

struct VicCycle final
{
	uint16_t	x;				// of its first pixel, the way sprites count
	VicFetch	fetch;
	uint8_t		sprite;			// for the last two fetches
	uint8_t		spriteBus;		// the sprites that need the bus, one bit each
	uint16_t	actions;		// any of VicAction

	[[ nodiscard ]] constexpr bool has ( const VicAction action ) const noexcept	{	return ( actions & action ) != 0;	}
	[[ nodiscard ]] constexpr bool isSpriteFetch () const noexcept				{	return fetch >= fetchSpritePointer;	}
};
//-----------------------------------------------------------------------------

// What makes the difference between the models
struct VicTiming final
{
	const VicCycle*	cycles;
	unsigned		cyclesPerLine;
	unsigned		numLines;

	// The picture starts with this line, and the part a TV shows is that many lines further down
	unsigned		firstLine;
	unsigned		visibleTop;
	unsigned		visibleHeight;

	// All but the 85xx: colors get through a pixel later, and switching the video mode takes two steps
	bool			isOldChip;

	// The very first ones only make a light pen interrupt at the start of a frame
	bool			hasOldLightpen;

	// The C128's ones have two more registers, $D030 selects 2 MHz for the CPU
	bool			isForC128;
};
//-----------------------------------------------------------------------------

[[ nodiscard ]] const VicTiming& getVicTiming ( VideoChip::Model model ) noexcept;
//-----------------------------------------------------------------------------

}
