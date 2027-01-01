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

#include <algorithm>
#include <bit>

#include "../Machine.h"
#include "Vic.h"

namespace libUltra64::c64
{

/**
* From now on the CPU tells about its writes to these. They stay for another frame, because its lines get compared with
* the ones of this frame
*
* @param pages in the bank, one bit for each
*/
void Vic::watch ( const uint16_t bank, uint64_t pages ) noexcept
{
	auto&	memory = machine.getMemory ();

	// It sees the character ROM there
	if ( ( bank & 0x4000 ) == 0 && memory.isCharacterRomVisible () )
		pages &= ~uint64_t ( 0xFFFF0000 );

	usedPages[ bank >> 14 ] |= pages;

	auto	all = memory.getWatchedPages ();
	auto&	watched = all[ bank >> 14 ];

	const auto	added = pages & ~watched;

	if ( ! added )
		return;

	// Nobody knows when the last write to these was
	for ( auto rest = added; rest; rest &= rest - 1 )
		pageWrites[ size_t ( bank >> 8 | std::countr_zero ( rest ) ) ] = eventScheduler.getTime ( EVENT_CLOCK_PHI2 );

	watched |= pages;
	memory.setWatchedPages ( all );
}
//-----------------------------------------------------------------------------

// Since the frame has started. All else only matters again after watch ()
bool Vic::isInUse ( const uint16_t address ) const noexcept
{
	return isColorRam ( address ) || ( usedPages[ address >> 14 ] >> ( address >> 8 & 0x3F ) & 1 );
}
//-----------------------------------------------------------------------------

void Vic::forgetPage ( const uint16_t address ) noexcept
{
	auto&	memory = machine.getMemory ();
	auto	watched = memory.getWatchedPages ();

	watched[ address >> 14 ] &= ~( 1ull << ( address >> 8 & 0x3F ) );
	memory.setWatchedPages ( watched );
}
//-----------------------------------------------------------------------------

void Vic::memoryChanged () noexcept
{
	pageWrites.fill ( eventScheduler.getTime ( EVENT_CLOCK_PHI2 ) );
	watchMemory ();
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

/**
* Only when the next lines are all behind the closed upper and lower border, without a sprite on them
*
* @return the time when something can come from the memory again, 0 = it can right now
*/
event_clock_t Vic::findBlindEnd () const noexcept
{
	const auto	canHaveBadLines = s.areBadLinesEnabled && s.line <= lastDmaLine;

	if ( s.cyclesUntilSettled || s.isFrameStart || canHaveBadLines || ! isOnlyBorder () )
		return 0;

	auto	lines = timing->numLines;

	auto waitForLine = [ & ] ( const unsigned line )
	{
		lines = std::min ( lines, line > s.line ? line - s.line : line + timing->numLines - s.line );
	};

	waitForLine ( firstDmaLine );
	forSpriteLines ( waitForLine );

	// The border can also open without any characters behind it
	if ( s.regs[ 0x11 ] & 0x10 )
	{
		waitForLine ( openLine25 );
		waitForLine ( openLine24 );
	}

	return clockedTime + lines * timing->cyclesPerLine - s.lineCycle;
}
//-----------------------------------------------------------------------------

void Vic::beforeWrite ( const uint16_t address, const uint8_t value ) noexcept
{
	if ( ! isInUse ( address ) )
	{
		forgetPage ( address );
		return;
	}

	if ( eventScheduler.getTime ( EVENT_CLOCK_PHI1 ) > blindUntil )
	{
		catchUpLines ();

		if ( ! isKeepingLine || dependsOn ( lines[ s.line ], address ) )
		{
			catchUp ();
			blindUntil = findBlindEnd ();
		}
	}

	pageWrites[ address >> 8 ] = eventScheduler.getTime ( EVENT_CLOCK_PHI2 );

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

	if ( timing->isOldChip || timing->isForC128 )
		s.memoryBank = address;
	else if ( difference == 0xC000 && address != 0 && address != 0xC000 )
		s.memoryBank = 0xC000;
	else if ( ! isLater )
		s.memoryBank = address;

	s.nextMemoryBank = address;
	unsettle ();
	blindUntil = 0;

	watchMemory ();
}
//-----------------------------------------------------------------------------

uint8_t Vic::readMemory ( const uint16_t address, const uint16_t bank ) const noexcept
{
	return machine.getMemory ().readVideo ( address | bank );
}
//-----------------------------------------------------------------------------

uint8_t Vic::readForLine ( const uint16_t address ) noexcept
{
	if ( recordedLine )
		recordedLine->pages |= 1ull << ( address >> 8 );

	return readMemory ( address );
}
//-----------------------------------------------------------------------------

uint8_t Vic::fetchFirstHalfAt ( const VicCycle& cycle, const event_clock_t time ) noexcept
{
	// The CPU leaves the refresh alone
	if ( const auto data = machine.getFastCpuByte ( time, EVENT_CLOCK_PHI1 ) )
	{
		fetchFromCpu ( cycle, *data );
		return *data;
	}

	return fetchFirstHalf ( cycle );
}
//-----------------------------------------------------------------------------

uint8_t Vic::fetchFirstHalf ( const VicCycle& cycle ) noexcept
{
	switch ( cycle.fetch )
	{
		case fetchRefresh:	return readMemory ( uint16_t ( 0x3F00 | s.refreshCounter-- ) );
		case fetchGraphics:	return s.graphics = fetchGraphicsByte ();

		case fetchSpritePointer:
		{
			const auto	address = uint16_t ( ( s.regs[ 0x18 ] & 0xF0 ) << 6 | 0x3F8 | cycle.sprite );

			return s.sprites[ cycle.sprite ].pointer = ( s.spriteDma >> cycle.sprite & 1 ) ? readForLine ( address ) : readMemory ( address );
		}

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

// The counters go on as if it was from the memory
void Vic::fetchFromCpu ( const VicCycle& cycle, const uint8_t data ) noexcept
{
	auto&	sprite = s.sprites[ cycle.sprite ];

	switch ( cycle.fetch )
	{
		case fetchGraphics:
			s.graphics = data;

			if ( ! s.isIdle )
				goToNextColumn ();
			break;

		case fetchSpritePointer:
			sprite.pointer = data;

			// The rest can still come from the memory
			if ( s.spriteDma >> cycle.sprite & 1 )
				watch ( s.memoryBank, 1ull << ( data >> 2 ) );
			break;

		case fetchSpriteData:
			sprite.data = ( sprite.data & 0xFF00FF ) | uint32_t ( data ) << 8;

			if ( s.spriteDma >> cycle.sprite & 1 )
				sprite.mc = ( sprite.mc + 1 ) & 0x3F;
			break;

		case fetchIdle:
		case fetchRefresh:
			break;
	}
}
//-----------------------------------------------------------------------------

// All of it is from the last cycle
void Vic::fetchMatrixFromCpu () noexcept
{
	const auto	byte = s.wasFast ? machine.getFastCpuByte ( clockedTime, EVENT_CLOCK_PHI2 ).value_or ( 0xFF ) : machine.getCpuByte ();

	s.isMatrixFromCpu = false;
	s.matrix[ s.column ] = getRegisterByte ( s.lineCycle, clockedTime );
	s.colors[ s.column ] = byte & 0x0F;
}
//-----------------------------------------------------------------------------

uint8_t Vic::fetchSpriteByte ( Sprite& sprite ) noexcept
{
	const auto	data = readForLine ( uint16_t ( sprite.pointer << 6 | sprite.mc ) );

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
	auto	data = getRegisterByte ( s.lineCycle, clockedTime );

	if ( s.spriteDma >> cycle.sprite & 1 )
	{
		const auto	memory = fetchSpriteByte ( sprite );

		if ( ! s.cyclesUntilBus )
			data = memory;
		else
			recordedLine = nullptr;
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
		recordedLine = nullptr;

		if ( timing->isForC128 )
		{
			s.isMatrixFromCpu = true;
			s.followsCpu = true;
			return;
		}

		// The CPU still has the bus: no character, and the color comes from the byte the CPU wants to read
		s.matrix[ s.column ] = 0xFF;
		s.colors[ s.column ] = machine.getNextOpcode () & 0x0F;
	}
	else
	{
		s.matrix[ s.column ] = readForLine ( uint16_t ( ( s.regs[ 0x18 ] & 0xF0 ) << 6 | s.vc ) );
		s.colors[ s.column ] = machine.getColorRam ().read ( s.vc );

		if ( recordedLine )
			recordedLine->colorPages |= uint8_t ( 1 << ( s.vc >> 8 ) );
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
		return readForLine ( ( ( timing->isOldChip ? control : s.oldControl ) & 0x40 ) ? 0x39FF : 0x3FFF );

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

	goToNextColumn ();

	return readForLine ( address );
}
//-----------------------------------------------------------------------------

void Vic::goToNextColumn () noexcept
{
	s.column = uint8_t ( s.column + 1 );
	s.vc = ( s.vc + 1 ) & 0x3FF;
}
//-----------------------------------------------------------------------------

}
