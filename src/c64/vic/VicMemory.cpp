/*
* This file is part of libUltra64, based on the cycle-exact VIC-II of VICE
*
* Copyright 2026 Michael Hartmann
* Copyright Hannu Nuotio, VICE Project
* Copyright Daniel Kahlin, VICE Project
* Copyright Ettore Perazzoli, VICE Project
* Copyright Andreas Boose, VICE Project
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

#include "../Machine.h"
#include "Vic.h"

namespace libUltra64::c64
{

/**
* From now on the CPU tells about its writes to these. They stay until the next frame, because what's on its way
* through the chip can still come from the old ones
*
* @param pages in the bank, one bit for each
*/
void Vic::watch ( const uint16_t bank, uint64_t pages ) noexcept
{
	auto&	memory = machine.getMemory ();
	auto	all = memory.getWatchedPages ();
	auto&	watched = all[ bank >> 14 ];

	// It sees the character ROM there
	if ( ( bank & 0x4000 ) == 0 && memory.isCharacterRomVisible () )
		pages &= ~uint64_t ( 0xFFFF0000 );

	if ( ( watched & pages ) == pages )
		return;

	watched |= pages;
	memory.setWatchedPages ( all );
}
//-----------------------------------------------------------------------------

// All it can read with the current registers
void Vic::watchMemory () noexcept
{
	constexpr auto	idlePages = 1ull << 0x3F | 1ull << 0x39;

	const auto	layout = s.regs[ 0x18 ];
	const auto	isBitmap = ( s.regs[ 0x11 ] & 0x20 ) != 0;
	const auto	matrix = uint16_t ( ( layout & 0xF0 ) << 6 );

	auto	pages = idlePages | 0xFull << ( matrix >> 8 );

	if ( isBitmap )
		pages |= 0xFFFFFFFFull << ( ( layout & 0x08 ) << 2 );
	else
		pages |= 0xFFull << ( ( layout & 0x0E ) << 2 );

	for ( const auto bank : { s.memoryBank, s.nextMemoryBank } )
	{
		auto	spritePages = uint64_t ( 0 );

		for ( auto i = 0; i < numSprites; ++i )
			spritePages |= 1ull << ( readMemory ( uint16_t ( matrix | 0x3F8 | i ), bank ) >> 2 );

		watch ( bank, pages | spritePages );
	}
}
//-----------------------------------------------------------------------------

void Vic::beforeWrite ( const uint16_t address, const uint8_t value ) noexcept
{
	catchUp ();

	const auto	matrix = uint16_t ( ( s.regs[ 0x18 ] & 0xF0 ) << 6 );
	const auto	isSpritePointer = ( address & 0xFFF8 ) == ( s.nextMemoryBank | matrix | 0x3F8 );

	if ( isSpritePointer )
		watch ( s.nextMemoryBank, 1ull << ( value >> 2 ) );
}
//-----------------------------------------------------------------------------

// The C64C has a chip of its own for that: between the second and the third bank it selects the last one for
// a cycle, and some changes that come from the direction register take a cycle longer
void Vic::setMemoryBank ( const uint16_t address, const bool isByDirection ) noexcept
{
	if ( address == s.nextMemoryBank )
		return;

	catchUp ();

	const auto	difference = s.nextMemoryBank ^ address;
	const auto	isLater = isByDirection && address < s.nextMemoryBank && difference != 0xC000;

	if ( timing->isOldChip )
		s.memoryBank = address;
	else if ( difference == 0xC000 && address != 0 && address != 0xC000 )
		s.memoryBank = 0xC000;
	else if ( ! isLater )
		s.memoryBank = address;

	s.nextMemoryBank = address;
	s.cyclesUntilSettled = 2;

	watchMemory ();
}
//-----------------------------------------------------------------------------

uint8_t Vic::readMemory ( const uint16_t address, const uint16_t bank ) const noexcept
{
	return machine.getMemory ().readVideo ( address | bank );
}
//-----------------------------------------------------------------------------

uint8_t Vic::fetchFirstHalf ( const VicCycle& cycle ) noexcept
{
	switch ( cycle.fetch )
	{
		case fetchRefresh:	return readMemory ( uint16_t ( 0x3F00 | s.refreshCounter-- ) );
		case fetchGraphics:	return s.graphics = fetchGraphicsByte ();

		case fetchSpritePointer:
			return s.sprites[ cycle.sprite ].pointer = readMemory ( uint16_t ( ( s.regs[ 0x18 ] & 0xF0 ) << 6 | 0x3F8 | cycle.sprite ) );

		case fetchSpriteData:
		{
			auto&		sprite = s.sprites[ cycle.sprite ];
			const auto	data = ( s.spriteDma >> cycle.sprite & 1 ) ? fetchSpriteByte ( sprite ) : readMemory ( 0x3FFF );

			sprite.data = ( sprite.data & 0xFF00FF ) | uint32_t ( data ) << 8;

			return data;
		}

		default:			return readMemory ( 0x3FFF );
	}
}
//-----------------------------------------------------------------------------

uint8_t Vic::fetchSpriteByte ( Sprite& sprite ) noexcept
{
	const auto	data = readMemory ( uint16_t ( sprite.pointer << 6 | sprite.mc ) );

	sprite.mc = ( sprite.mc + 1 ) & 0x3F;

	return data;
}
//-----------------------------------------------------------------------------

// The first and the third byte. Without the bus it reads what's on it
void Vic::fetchSpritesSecondHalf ( const VicCycle& cycle ) noexcept
{
	if ( ! cycle.isSpriteFetch () )
		return;

	auto&	sprite = s.sprites[ cycle.sprite ];
	auto	data = s.lastRegisterByte;

	if ( s.spriteDma >> cycle.sprite & 1 )
	{
		const auto	memory = fetchSpriteByte ( sprite );

		if ( ! s.cyclesUntilBus )
			data = memory;
	}

	if ( cycle.fetch == fetchSpritePointer )
		sprite.data = ( sprite.data & 0x00FFFF ) | uint32_t ( data ) << 16;
	else
		sprite.data = ( sprite.data & 0xFFFF00 ) | data;
}
//-----------------------------------------------------------------------------

void Vic::fetchMatrixAndColor () noexcept
{
	if ( s.cyclesUntilBus )
	{
		// The CPU still has the bus: no character, and the color comes from the byte the CPU wants to read
		s.matrix[ s.column ] = 0xFF;
		s.colors[ s.column ] = machine.getNextOpcode () & 0x0F;
	}
	else
	{
		s.matrix[ s.column ] = readMemory ( uint16_t ( ( s.regs[ 0x18 ] & 0xF0 ) << 6 | s.vc ) );
		s.colors[ s.column ] = machine.getColorRam ().read ( s.vc );
	}
}
//-----------------------------------------------------------------------------

uint16_t Vic::getGraphicsAddress ( const uint8_t control ) const noexcept
{
	const auto	isBitmap = ( control & 0x20 ) != 0;

	const auto	address = isBitmap	? s.vc << 3 | s.rc | ( s.regs[ 0x18 ] & 0x08 ) << 10
									: s.matrix[ s.column ] << 3 | s.rc | ( s.regs[ 0x18 ] & 0x0E ) << 10;

	// With extended colors there are only 64 characters, a bitmap gets holes
	return uint16_t ( control & 0x40 ? address & 0x39FF : address );
}
//-----------------------------------------------------------------------------

uint8_t Vic::fetchGraphicsByte () noexcept
{
	const auto	control = s.regs[ 0x11 ];

	if ( s.isIdle )
		return readMemory ( ( ( timing->isOldChip ? control : s.oldControl ) & 0x40 ) ? 0x39FF : 0x3FFF );

	auto	address = getGraphicsAddress ( s.oldControl );

	if ( timing->isOldChip )
	{
		address = getGraphicsAddress ( uint8_t ( control | ( s.oldControl & 0x20 ) ) );

		// Going from RAM to the character ROM, the low byte of the address still comes from the old mode
		if ( ( control ^ s.oldControl ) & 0x20 )
		{
			const auto	from = getGraphicsAddress ( s.oldControl );
			const auto	to = getGraphicsAddress ( control );

			if ( ! isCharacterRom ( from, s.memoryBank ) && isCharacterRom ( to, s.memoryBank ) )
				address = uint16_t ( ( from & 0x00FF ) | ( to & 0x3F00 ) );
		}
	}

	s.column = uint8_t ( s.column + 1 );
	s.vc = ( s.vc + 1 ) & 0x3FF;

	return readMemory ( address );
}
//-----------------------------------------------------------------------------

}
