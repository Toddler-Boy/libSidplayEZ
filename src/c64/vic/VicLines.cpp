/*
* This file is part of libUltra64, based on the cycle-exact VIC-II of VICE
*
* Copyright 2027 Michael Hartmann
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
#include <cstring>
#include <type_traits>
#include <utility>

#include "../Machine.h"
#include "Vic.h"

namespace libUltra64::c64
{

static constexpr auto	firstColorPage = 0xD8u;

//-----------------------------------------------------------------------------

// The enabled ones that have this line in their register
uint8_t Vic::getStartingSprites () const noexcept
{
	auto	sprites = 0;

	for ( auto i = size_t ( 0 ); i < numSprites; ++i )
		sprites |= int ( s.regs[ i * 2 + 1 ] == uint8_t ( s.line ) ) << i;

	return uint8_t ( sprites & s.regs[ 0x15 ] );
}
//-----------------------------------------------------------------------------

Vic::LineStart Vic::getLineStart () const noexcept
{
	static_assert ( std::has_unique_object_representations_v<LineStart> );

	LineStart	start;

	start.spriteDma = s.spriteDma;
	start.spriteDisplay = s.spriteDisplay;
	start.spritesStarting = getStartingSprites ();
	start.spritesPending = s.spritesPending;
	start.spritesActive = s.spritesActive;
	start.spritesHalted = s.spritesHalted;

	if ( const auto sprites = start.getSprites () )
	{
		for ( auto i = size_t ( 0 ); sprites >> i; ++i )
		{
			const auto	bit = 1 << i;
			const auto&	sprite = s.sprites[ i ];

			if ( ! ( sprites & bit ) )
				continue;

			start.spriteX[ i ] = sprite.x;
			start.spriteColors[ i ] = s.regs[ 0x27 + i ];

			if ( s.spriteDma & bit )
			{
				start.spriteData[ i ] = sprite.data;
				start.spritePointer[ i ] = sprite.pointer;
				start.mc[ i ] = sprite.mc;
				start.mcBase[ i ] = sprite.mcBase;
				start.expansionFlipFlops |= uint8_t ( sprite.expansionFlipFlop ? bit : 0 );
			}

			if ( ( s.spriteDma | s.spritesActive ) & bit )
				start.spriteShift[ i ] = s.spriteShift[ i ];

			if ( s.spritesActive & bit )
				start.spritePixel[ i ] = s.spritePixel[ i ];
		}

		start.expandedY = s.regs[ 0x17 ] & sprites;
		start.priority = s.regs[ 0x1B ] & sprites;
		start.multicolor = s.regs[ 0x1C ] & sprites;
		start.expandedX = s.regs[ 0x1D ] & sprites;
		start.spriteExpansionFlipFlops = s.spriteExpansionFlipFlops & s.spritesActive;
		start.spritePixelFlipFlops = s.spritePixelFlipFlops & s.spritesActive;
		start.spriteSpriteCollisions = s.spriteSpriteCollisions;
		start.spriteBackgroundCollisions = s.spriteBackgroundCollisions;
	}

	start.control = s.regs[ 0x11 ] & 0x7F;
	start.control2 = s.regs[ 0x16 ];
	start.layout = s.regs[ 0x18 ];
	std::copy_n ( &s.regs[ 0x20 ], start.registerColors.size (), start.registerColors.begin () );
	start.isRasterLineNext = s.line + 1 == getRasterLine ();

	start.memoryBank = s.memoryBank;
	start.vcBase = s.vcBase;
	start.rc = s.rc;
	start.cyclesUntilBus = s.cyclesUntilBus;
	start.isBusTaken = isBusTaken;
	start.areBadLinesEnabled = s.areBadLinesEnabled;
	start.isBadLine = s.isBadLine;
	start.isIdle = s.isIdle;
	start.isVerticalBorder = s.isVerticalBorder;
	start.willBeVerticalBorder = s.willBeVerticalBorder;
	start.isBorder = s.isBorder;
	start.wasBorder = s.wasBorder;

	start.fetched = s.fetched;
	start.next = s.next;
	start.shown = s.shown;
	start.xScroll = s.xScroll;
	start.pixel = s.pixel;
	start.pixelFlipFlop = s.pixelFlipFlop;

	start.matrix = s.matrix;
	start.colors = s.colors;

	std::copy_n ( s.linePixels.begin (), start.firstPixels.size (), start.firstPixels.begin () );
	start.cyclePixels = s.cyclePixels;

	return start;
}
//-----------------------------------------------------------------------------

/**
* Every line comes by here when it starts. If it can't be kept it gets recorded for the next frame
*
* @return it's the same as in the last frame, as long as nobody changes something in the middle of it
*/
bool Vic::canKeepLine () noexcept
{
	const auto	lastLine = std::exchange ( recordedLine, nullptr );
	const auto	isSettled = s.cyclesUntilSettled == 0 && ! isFast ();
	const auto	isBorderOnly = isOnlyBorder ();

	auto&	line = lines[ s.line ];

	if ( isSettled && ( lastLine || ! isBorderOnly ) )
	{
		const auto	start = getLineStart ();
		const auto	isSame = std::memcmp ( &line.start, &start, sizeof start ) == 0;

		if ( ! isSame )
			line.start = start;

		if ( lastLine )
		{
			lastLine->spriteSpriteCollisions = s.spriteSpriteCollisions;
			lastLine->spriteBackgroundCollisions = s.spriteBackgroundCollisions;
			lastLine->isInBothPictures = false;
			lastLine->isValid = true;
		}

		if ( isSame && line.isValid && isMemoryUnchanged ( line ) )
		{
			nextSignal = 0;
			return true;
		}
	}

	line.isValid = false;

	if ( isSettled && ! isBorderOnly )
		recordLine ();

	return false;
}
//-----------------------------------------------------------------------------

void Vic::recordLine () noexcept
{
	auto&	line = lines[ s.line ];

	line.isValid = false;

	// The last one also starts a new frame
	if ( s.line + 1 == timing->numLines || showsIdleData ( line.start ) )
		return;

	line.time = clockedTime;
	line.pages = 0;
	line.colorPages = 0;
	line.numSignals = 0;

	recordedLine = &line;
}
//-----------------------------------------------------------------------------

// The data it has before its first fetch is what was on the bus in the line before, and that's never the same
bool Vic::showsIdleData ( const LineStart& start ) const noexcept
{
	const auto	starting = unsigned ( start.spritesStarting & ~start.spriteDma );

	for ( auto i = 0u; starting >> i; ++i )
		if ( ( starting >> i & 1 ) && start.spriteX[ i ] >= spriteDisplayX )
			return true;

	return false;
}
//-----------------------------------------------------------------------------

// Has nobody written to what it was made of?
bool Vic::isMemoryUnchanged ( const KeptLine& line ) const noexcept
{
	const auto	bank = size_t ( line.start.memoryBank >> 8 );

	for ( auto pages = line.pages; pages; pages &= pages - 1 )
		if ( pageWrites[ bank | size_t ( std::countr_zero ( pages ) ) ] > line.time )
			return false;

	for ( auto i = 0u; line.colorPages >> i; ++i )
		if ( ( line.colorPages >> i & 1 ) && pageWrites[ firstColorPage + i ] > line.time )
			return false;

	return true;
}
//-----------------------------------------------------------------------------

// Sprites that aren't on the line also read the last byte of the bank, and get it if somebody enables them
bool Vic::dependsOn ( const KeptLine& line, const uint16_t address ) noexcept
{
	const auto	page = address >> 8;
	const auto	isInBank = ( address & 0xC000 ) == line.start.memoryBank;

	if ( isColorRam ( address ) && ( line.colorPages >> ( page - firstColorPage ) & 1 ) )
		return true;

	return isInBank && ( ( line.pages >> ( page & 0x3F ) & 1 ) || ( address & 0x3FFF ) == 0x3FFF );
}
//-----------------------------------------------------------------------------

// In the cycle that's going on
void Vic::recordSignal ( const uint8_t flags ) noexcept
{
	if ( ! recordedLine )
		return;

	auto&		line = *recordedLine;
	const auto	cycle = uint8_t ( clockedTime + 1 - line.time );

	if ( line.numSignals && line.signals[ line.numSignals - 1u ].cycle == cycle )
		line.signals[ line.numSignals - 1u ].flags |= flags;
	else if ( line.numSignals < line.signals.size () )
		line.signals[ line.numSignals++ ] = { cycle, flags };
	else
		recordedLine = nullptr;
}
//-----------------------------------------------------------------------------

// All that are due in the first cycles of a kept line
void Vic::sendSignals ( const unsigned cycles ) noexcept
{
	const auto&	line = lines[ s.line ];

	for ( ; nextSignal < line.numSignals && line.signals[ nextSignal ].cycle <= cycles; ++nextSignal )
	{
		const auto	flags = line.signals[ nextSignal ].flags;

		if ( const auto interrupts = uint8_t ( flags & 0x0F ) )
		{
			s.interruptFlags |= interrupts;
			updateInterrupts ();
		}

		if ( flags & ( Signal::takesBus | Signal::returnsBus ) )
		{
			isBusTaken = ( flags & Signal::takesBus ) != 0;
			machine.setBusAvailable ( ! isBusTaken, ( flags & Signal::isLate ) != 0 );
		}
	}
}
//-----------------------------------------------------------------------------

// Until the next one or the end of a kept line
unsigned Vic::getCyclesToSignal ( const unsigned cycle ) const noexcept
{
	const auto&	line = lines[ s.line ];

	return ( nextSignal < line.numSignals ? line.signals[ nextSignal ].cycle : timing->cyclesPerLine ) - cycle;
}
//-----------------------------------------------------------------------------

// Something is about to change in the middle of a kept line, so it can't stay. Its signals up to here are out already
template <bool isForC128>
void Vic::drawLineAgain ( const event_clock_t time ) noexcept
{
	isKeepingLine = false;
	isDrawingAgain = true;
	isBusTaken = lines[ s.line ].start.isBusTaken;

	recordLine ();

	while ( clockedTime < time )
		clockSome<isForC128> ( unsigned ( time - clockedTime ) );

	isDrawingAgain = false;
}
//-----------------------------------------------------------------------------

template void Vic::drawLineAgain<false> ( event_clock_t ) noexcept;
template void Vic::drawLineAgain<true> ( event_clock_t ) noexcept;
//-----------------------------------------------------------------------------

// The pixels are still there from the last frame, or one frame later from the other picture
void Vic::keepPixels ( KeptLine& line ) noexcept
{
	const auto	width = getPictureWidth ();
	const auto	row = getRow ();

	if ( ! line.isInBothPictures )
	{
		const auto	start = size_t ( row ) * width;

		std::copy_n ( &pictures[ 1 - drawnPicture ][ start ], width, &pictures[ drawnPicture ][ start ] );
		rowColors[ drawnPicture ][ row ] = mixedColors;

		line.isInBothPictures = true;
	}

	finishRow ( row );
}
//-----------------------------------------------------------------------------

// Goes right to the start of the next line. The registers stay the same, and everything about sprites that aren't there
void Vic::keepLine () noexcept
{
	auto&		line = lines[ s.line ];
	const auto&	end = lines[ s.line + 1 ].start;

	keepPixels ( line );

	isKeepingLine = false;
	clockedTime += timing->cyclesPerLine;
	++s.line;

	s.wasRasterLine = line.start.isRasterLineNext;
	s.refreshCounter -= numRefreshs;

	s.vcBase = end.vcBase;
	s.vc = end.vcBase;
	s.rc = end.rc;
	s.cyclesUntilBus = end.cyclesUntilBus;
	s.areBadLinesEnabled = end.areBadLinesEnabled;
	s.isBadLine = end.isBadLine;
	s.isIdle = end.isIdle;
	s.isVerticalBorder = end.isVerticalBorder;
	s.willBeVerticalBorder = end.willBeVerticalBorder;
	s.isBorder = end.isBorder;
	s.wasBorder = end.wasBorder;

	s.fetched = end.fetched;
	s.next = end.next;
	s.shown = end.shown;
	s.xScroll = end.xScroll;
	s.pixel = end.pixel;
	s.pixelFlipFlop = end.pixelFlipFlop;

	s.matrix = end.matrix;
	s.colors = end.colors;

	std::ranges::copy ( end.firstPixels, s.linePixels.begin () );
	s.cyclePixels = end.cyclePixels;

	keepSprites ( line, end );

	// It's the one that was read for a sprite
	const auto&	cycle = timing->cycles[ lineStart ];
	const auto&	sprite = s.sprites[ cycle.sprite ];

	if ( s.spriteDma >> cycle.sprite & 1 )
		s.lastReadByte = cycle.fetch == fetchSpritePointer ? sprite.pointer : uint8_t ( sprite.data >> 8 );
	else
		s.lastReadByte = fetchFirstHalf ( cycle );
}
//-----------------------------------------------------------------------------

void Vic::keepSprites ( const KeptLine& line, const LineStart& end ) noexcept
{
	// These have their cycles at the end of a line, the others at its start
	constexpr auto	lateSprites = 0x0F;

	const auto	lastDma = s.spriteDma;

	s.spriteDma = end.spriteDma;
	s.spriteDisplay = end.spriteDisplay;
	s.spritesPending = end.spritesPending;
	s.spritesActive = end.spritesActive;
	s.spritesHalted = end.spritesHalted;
	s.spriteExpansionFlipFlops = end.spriteExpansionFlipFlops;
	s.spritePixelFlipFlops = end.spritePixelFlipFlops;

	if ( line.start.getSprites () )
	{
		s.spriteSpriteCollisions = line.spriteSpriteCollisions;
		s.spriteBackgroundCollisions = line.spriteBackgroundCollisions;

		for ( auto i = size_t ( 0 ); i < numSprites; ++i )
		{
			const auto	bit = 1 << i;
			auto&		sprite = s.sprites[ i ];

			if ( end.spriteDma & bit )
			{
				sprite.data = end.spriteData[ i ];
				sprite.pointer = end.spritePointer[ i ];
				sprite.mc = end.mc[ i ];
				sprite.mcBase = end.mcBase[ i ];
				sprite.expansionFlipFlop = ( end.expansionFlipFlops & bit ) != 0;
			}
			else if ( lastDma & bit )
			{
				sprite.mc = sprite.mcBase = 63;
				sprite.expansionFlipFlop = true;
			}

			s.spriteShift[ i ] = end.spriteShift[ i ];
			s.spritePixel[ i ] = end.spritePixel[ i ];
		}
	}

	const auto	dma = ( s.spriteDma & lateSprites ) | ( lastDma & ~lateSprites );

	fetchIdleSprites ( uint8_t ( ~dma ), clockedTime );
}
//-----------------------------------------------------------------------------

// What sprites get without their data, as of the start of a line. It's on the screen when one starts far to the right
void Vic::fetchIdleSprites ( const uint8_t sprites, const event_clock_t time ) noexcept
{
	const auto	cyclesPerLine = timing->cyclesPerLine;
	const auto	noData = readMemory ( 0x3FFF );

	auto getLastTime = [ & ] ( const unsigned cycle )
	{
		return time - ( cycle < lineStart ? lineStart - cycle : lineStart + cyclesPerLine - cycle );
	};

	auto getLastByte = [ & ] ( const unsigned cycle )	{	return uint32_t ( getRegisterByte ( cycle, getLastTime ( cycle ) ) );	};

	// In the first half of a cycle
	auto getNoData = [ & ] ( const unsigned cycle )
	{
		return uint32_t ( isFast () ? machine.getFastCpuByte ( getLastTime ( cycle ), EVENT_CLOCK_PHI1 ).value_or ( noData ) : noData );
	};

	for ( auto i = size_t ( 0 ); sprites >> i; ++i )
	{
		if ( ! ( sprites >> i & 1 ) )
			continue;

		const auto	first = spriteFetchStart[ i ];
		const auto	second = first + 1 == cyclesPerLine ? 0 : first + 1;

		s.sprites[ i ].data = getLastByte ( first ) << 16 | getNoData ( second ) << 8 | getLastByte ( second );
		s.spriteShift[ i ] = s.sprites[ i ].data;
	}
}
//-----------------------------------------------------------------------------

}
