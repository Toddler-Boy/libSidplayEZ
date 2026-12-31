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

#include "Vic.h"

#include <algorithm>
#include <utility>

#include "../Machine.h"

namespace libUltra64::c64
{

Vic::Vic ( Machine& _machine, EventScheduler& scheduler ) noexcept
	: eventScheduler ( scheduler )
	, machine ( _machine )
{
	setModel ( Model::mos6569 );
}
//-----------------------------------------------------------------------------

void Vic::setModel ( const Model model ) noexcept
{
	timing = &getVicTiming ( model );

	auto find = [ this ] ( auto&& predicate )	{	return unsigned ( std::find_if ( timing->cycles, timing->cycles + timing->cyclesPerLine, predicate ) - timing->cycles );	};

	matrixBusStart = find ( [] ( const VicCycle& cycle )	{	return cycle.has ( matrixBus );	} );
	matrixBusEnd = matrixBusStart + unsigned ( std::count_if ( timing->cycles, timing->cycles + timing->cyclesPerLine, [] ( const VicCycle& cycle )	{	return cycle.has ( matrixBus );	} ) );
	spriteDmaStart = find ( [] ( const VicCycle& cycle )	{	return cycle.has ( spriteDma );	} );

	reset ();
}
//-----------------------------------------------------------------------------

void Vic::reset () noexcept
{
	s = {};
	isInterruptActive = false;
	hasSprite0Started = false;
	isBusTaken = true;		// the first cycle gives it back

	// The same place in the picture as the FastVic. The first event goes on to the next cycle, that's a new line
	s.line = timing->numLines - 2;
	s.lineCycle = timing->cyclesPerLine - 1;

	// The colors are their own numbers
	for ( auto i = uint8_t ( 0 ); i < 16; ++i )
		s.colorTable[ i ] = i;

	clockedTime = eventScheduler.getTime ( EVENT_CLOCK_PHI1 ) - 1;
	wakeUp ();
}
//-----------------------------------------------------------------------------

void Vic::event () noexcept
{
	clockUntil ( eventScheduler.getTime ( EVENT_CLOCK_PHI1 ) );
	eventScheduler.schedule ( *this, getQuietCycles () );
}
//-----------------------------------------------------------------------------

// Up to the cycle that's in its second half. Between two cycles, the next one's event is still to come
void Vic::catchUp () noexcept
{
	clockUntil ( eventScheduler.getTime ( EVENT_CLOCK_PHI1 ) - 1 );
}
//-----------------------------------------------------------------------------

void Vic::clockUntil ( const event_clock_t time ) noexcept
{
	while ( clockedTime < time )
	{
		if ( const auto columns = drawColumns ( unsigned ( time - clockedTime ) ) )
		{
			clockedTime += columns;
			continue;
		}

		clock ();
		++clockedTime;
	}
}
//-----------------------------------------------------------------------------

// After something that changes when it needs the bus or an interrupt
void Vic::wakeUp () noexcept
{
	eventScheduler.cancel ( *this );
	eventScheduler.schedule ( *this, 0, EVENT_CLOCK_PHI1 );
}
//-----------------------------------------------------------------------------

/**
* How long nobody notices when it sleeps, if there's no write to a register. That's until it takes the bus or
* gives it back, or asks for an interrupt. Too short is fine, it looks again then
*/
unsigned Vic::getQuietCycles () const noexcept
{
	const auto	cyclesPerLine = timing->cyclesPerLine;
	const auto	control = s.regs[ 0x11 ];
	const auto	interrupts = isInterruptActive ? 0 : s.regs[ 0x1A ];
	const auto	sprites = s.regs[ 0x15 ] | s.spriteDma | s.spriteDisplay | s.spritesPending | s.spritesActive;

	// The first cycle of a frame still counts as the last line. A bad line that starts too late reads what the CPU does,
	// and a collision isn't known before the pixels are
	if ( s.isFrameStart || ( s.isBadLine && s.cyclesUntilBus % 4 ) || ( sprites && ( interrupts & ( spriteSpriteInterrupt | spriteBackgroundInterrupt ) ) ) )
		return 1;

	auto	quiet = cyclesPerLine * timing->numLines;

	auto waitForLine = [ & ] ( const unsigned line, const unsigned cycle )
	{
		const auto	lines = line > s.line ? line - s.line : line + timing->numLines - s.line;

		quiet = std::min ( quiet, lines * cyclesPerLine + cycle - s.lineCycle );
	};

	if ( interrupts & rasterInterrupt )
		waitForLine ( s.regs[ 0x12 ] | ( control & 0x80u ) << 1, 0 );

	if ( s.isLightpenLow && ( interrupts & lightpenInterrupt ) )
		waitForLine ( 0, 0 );

	if ( s.isBadLine && s.lineCycle < matrixBusEnd )
	{
		quiet = std::min ( quiet, ( s.lineCycle < matrixBusStart ? matrixBusStart : matrixBusEnd ) - s.lineCycle );
	}
	else if ( s.areBadLinesEnabled || ( control & 0x10 ) )
	{
		const auto	next = s.line + 1 + ( ( control - s.line - 1 ) & 7 );

		waitForLine ( next >= firstDmaLine && next <= lastDmaLine ? next : firstDmaLine + ( control & 7 ), matrixBusStart );
	}

	if ( s.regs[ 0x15 ] | s.spriteDma )
	{
		const auto	isBehindStart = s.lineCycle >= spriteDmaStart;

		quiet = std::min ( quiet, spriteDmaStart + ( isBehindStart ? cyclesPerLine : 0 ) - s.lineCycle );

		if ( s.spriteDma && ( isBehindStart || s.lineCycle < matrixBusStart ) )
		{
			auto needsBus = [ this ] ( const unsigned cycle )	{	return ( timing->cycles[ cycle % timing->cyclesPerLine ].spriteBus & s.spriteDma ) != 0;	};

			for ( auto i = 1u; i < quiet; ++i )
				if ( needsBus ( s.lineCycle + i ) != needsBus ( s.lineCycle ) )
					return i;
		}
	}

	return quiet;
}
//-----------------------------------------------------------------------------

// From the middle of one cycle, right after the CPU, to the middle of the next one
void Vic::clock () noexcept
{
	const auto&	lastCycle = timing->cycles[ s.lineCycle ];

	fetchSpritesSecondHalf ( lastCycle );

	if ( ++s.lineCycle == timing->cyclesPerLine )
		s.lineCycle = 0;

	const auto&	cycle = timing->cycles[ s.lineCycle ];

	//
	// The first half belongs to the VIC
	//
	s.lastReadByte = fetchFirstHalf ( cycle );
	checkSideBorders ( cycle );

	// Only the first collision makes an interrupt, until the register gets read
	const auto	canSpriteSprite = s.spriteSpriteCollisions == 0;
	const auto	canSpriteBackground = s.spriteBackgroundCollisions == 0;

	draw ( lastCycle );

	if ( s.readCollisions == 0x1E )
		s.spriteSpriteCollisions = 0;
	else if ( s.readCollisions == 0x1F )
		s.spriteBackgroundCollisions = 0;

	s.readCollisions = 0;

	if ( canSpriteSprite && s.spriteSpriteCollisions )
		setInterrupt ( spriteSpriteInterrupt );

	if ( canSpriteBackground && s.spriteBackgroundCollisions )
		setInterrupt ( spriteBackgroundInterrupt );

	//
	// The second half
	//
	if ( s.lineCycle == 0 )
		startLine ();
	else if ( s.lineCycle == 1 && s.isFrameStart )
		startFrame ();

	// These only change with the line or a register
	if ( s.cyclesUntilSettled || s.lineCycle < 2 )
	{
		checkRaster ();
		checkVerticalBorder ();
		updateBadLine ();
	}

	clockSprites ( cycle );
	clockGraphics ( cycle );
	clockBus ( cycle );

	s.memoryBank = s.nextMemoryBank;
	s.lastRegisterByte = 0xFF;
	s.oldControl = s.regs[ 0x11 ];

	if ( s.isLightpenPending )
	{
		s.isLightpenPending = false;
		latchLightpen ( false );
	}

	if ( s.cyclesUntilSettled && --s.cyclesUntilSettled == 0 )
		settle ();
}
//-----------------------------------------------------------------------------

// The last line of a frame goes on for another cycle, startFrame () ends it
void Vic::startLine () noexcept
{
	copyLine ();

	s.isFrameStart = s.line == timing->numLines - 1;

	// The display can be enabled anywhere in the first line, this is the last chance
	if ( s.line == firstDmaLine && ( s.regs[ 0x11 ] & 0x10 ) )
		s.areBadLinesEnabled = true;

	if ( s.line == lastDmaLine )
		s.areBadLinesEnabled = false;

	s.isBadLine = false;

	if ( ! s.isFrameStart )
		++s.line;
}
//-----------------------------------------------------------------------------

void Vic::startFrame () noexcept
{
	s.isFrameStart = false;
	s.line = 0;
	s.refreshCounter = 0xFF;
	s.areBadLinesEnabled = false;
	s.vcBase = 0;
	s.vc = 0;
	s.isLightpenTriggered = false;

	if ( s.isLightpenLow )
		latchLightpen ( true );

	// What isn't in use anymore goes away here, everything new comes at once
	machine.getMemory ().setWatchedPages ( {} );
	watchMemory ();
}
//-----------------------------------------------------------------------------

void Vic::checkRaster () noexcept
{
	const auto	isRasterLine = s.line == ( s.regs[ 0x12 ] | ( s.regs[ 0x11 ] & 0x80u ) << 1 );

	if ( isRasterLine && ! s.wasRasterLine )
		setInterrupt ( rasterInterrupt );

	s.wasRasterLine = isRasterLine;
}
//-----------------------------------------------------------------------------

void Vic::checkVerticalBorder () noexcept
{
	const auto	control = s.regs[ 0x11 ];
	const auto	has25Rows = ( control & 0x08 ) != 0;

	if ( s.line == ( has25Rows ? 0x33u : 0x37u ) && ( control & 0x10 ) )
	{
		s.isVerticalBorder = false;
		s.willBeVerticalBorder = false;
	}

	if ( s.line == ( has25Rows ? 0xFBu : 0xF7u ) )
		s.willBeVerticalBorder = true;

	if ( s.lineCycle == 0 )
		s.isVerticalBorder = s.willBeVerticalBorder;
}
//-----------------------------------------------------------------------------

void Vic::checkSideBorders ( const VicCycle& cycle ) noexcept
{
	const auto	has40Columns = ( s.regs[ 0x16 ] & 0x08 ) != 0;

	if ( cycle.has ( has40Columns ? openBorder40 : openBorder38 ) )
	{
		if ( s.line == ( ( s.regs[ 0x11 ] & 0x08 ) ? 0xFBu : 0xF7u ) )
			s.willBeVerticalBorder = true;

		s.isVerticalBorder = s.willBeVerticalBorder;

		if ( ! s.isVerticalBorder )
			s.isBorder = false;
	}

	if ( cycle.has ( has40Columns ? closeBorder40 : closeBorder38 ) )
		s.isBorder = true;
}
//-----------------------------------------------------------------------------

void Vic::clockSprites ( const VicCycle& cycle ) noexcept
{
	if ( ! ( cycle.actions & ( spriteEnd | spriteDma | spriteExpansion | spriteDisplay ) ) )
		return;

	const auto	enabled = s.regs[ 0x15 ];
	const auto	expanded = s.regs[ 0x17 ];

	for ( auto i = 0; i < numSprites; ++i )
	{
		const auto	bit = uint8_t ( 1 << i );
		const auto	isInItsFirstLine = ( enabled & bit ) && s.regs[ size_t ( i ) * 2 + 1 ] == uint8_t ( s.line );
		auto&		sprite = s.sprites[ size_t ( i ) ];

		if ( cycle.has ( spriteEnd ) && sprite.expansionFlipFlop )
		{
			sprite.mcBase = sprite.mc;

			if ( sprite.mcBase == 63 )
				s.spriteDma &= uint8_t ( ~bit );
		}

		if ( cycle.has ( spriteDma ) && isInItsFirstLine && ! ( s.spriteDma & bit ) )
		{
			s.spriteDma |= bit;
			hasSprite0Started |= i == 0;
			sprite.mcBase = 0;
			sprite.expansionFlipFlop = true;
		}

		// Expanded sprites show every line twice
		if ( cycle.has ( spriteExpansion ) && ( s.spriteDma & expanded & bit ) )
			sprite.expansionFlipFlop = ! sprite.expansionFlipFlop;

		if ( cycle.has ( spriteDisplay ) )
		{
			sprite.mc = sprite.mcBase;

			if ( ! ( s.spriteDma & bit ) )
				s.spriteDisplay &= uint8_t ( ~bit );
			else if ( isInItsFirstLine )
				s.spriteDisplay |= bit;
		}
	}
}
//-----------------------------------------------------------------------------

void Vic::updateBadLine () noexcept
{
	if ( s.line == firstDmaLine && ( s.regs[ 0x11 ] & 0x10 ) )
		s.areBadLinesEnabled = true;

	if ( s.areBadLinesEnabled )
	{
		s.isBadLine = ( s.line & 7 ) == ( s.regs[ 0x11 ] & 7u );

		if ( s.isBadLine )
			s.isIdle = false;
	}
}
//-----------------------------------------------------------------------------

void Vic::clockGraphics ( const VicCycle& cycle ) noexcept
{
	if ( cycle.has ( startRow ) )
	{
		s.vc = s.vcBase;
		s.column = 0;

		if ( s.isBadLine )
			s.rc = 0;
	}

	if ( cycle.has ( endRow ) )
	{
		if ( s.rc == 7 )
		{
			s.isIdle = true;
			s.vcBase = s.vc;
		}

		if ( ! s.isIdle || s.isBadLine )
		{
			s.rc = ( s.rc + 1 ) & 7;
			s.isIdle = false;
		}
	}
}
//-----------------------------------------------------------------------------

// Takes the bus from the CPU, and does what it needs it for
void Vic::clockBus ( const VicCycle& cycle ) noexcept
{
	const auto	needsBus = ( s.isBadLine && cycle.has ( matrixBus ) ) || ( s.spriteDma & cycle.spriteBus );

	// The first of these cycles counts already
	if ( ! needsBus )
		s.cyclesUntilBus = 3 + 1;
	else if ( s.cyclesUntilBus )
		--s.cyclesUntilBus;

	// Sprite 0 has it in the same cycle it's found in, that takes a moment
	const auto	isLate = std::exchange ( hasSprite0Started, false );

	if ( needsBus != isBusTaken )
	{
		isBusTaken = needsBus;
		machine.setBusAvailable ( ! needsBus, needsBus && isLate );
	}

	if ( s.isBadLine && cycle.has ( matrixFetch ) )
		fetchMatrixAndColor ();
}
//-----------------------------------------------------------------------------

void Vic::setInterrupt ( const InterruptFlag flag ) noexcept
{
	s.interruptFlags |= flag;
	updateInterrupts ();
}
//-----------------------------------------------------------------------------

void Vic::updateInterrupts () noexcept
{
	const auto	isActive = ( s.interruptFlags & s.regs[ 0x1A ] & 0x0F ) != 0;

	if ( isActive != isInterruptActive )
	{
		isInterruptActive = isActive;
		machine.setIrq ( isActive );
	}
}
//-----------------------------------------------------------------------------

void Vic::triggerLightpen () noexcept
{
	if ( s.isLightpenLow )
		return;

	catchUp ();

	s.isLightpenLow = true;
	s.isLightpenPending = true;
	s.cyclesUntilSettled = 2;

	wakeUp ();
}
//-----------------------------------------------------------------------------

void Vic::clearLightpen () noexcept
{
	catchUp ();

	s.isLightpenLow = false;
}
//-----------------------------------------------------------------------------

// Remembers where the beam is, once per frame. When a frame starts with the line still low, it's a fixed place
void Vic::latchLightpen ( const bool isFrameStart ) noexcept
{
	if ( s.isLightpenTriggered )
		return;

	s.isLightpenTriggered = true;

	// The last line only does it in its first cycle
	if ( s.line == timing->numLines - 1 && s.lineCycle > 0 )
		return;

	s.lightpenX = uint8_t ( isFrameStart ? ( timing->cyclesPerLine == 65 ? 0xD5 : 0xD1 ) : timing->cycles[ s.lineCycle ].x / 2 + ( timing->isOldChip ? 2 : 1 ) );
	s.lightpenY = uint8_t ( s.line );

	if ( isFrameStart || ! timing->hasOldLightpen )
		setInterrupt ( lightpenInterrupt );
}
//-----------------------------------------------------------------------------

uint8_t Vic::getLastReadByte () noexcept
{
	catchUp ();

	return s.lastReadByte;
}
//-----------------------------------------------------------------------------

uint8_t Vic::peek ( const uint16_t address ) noexcept
{
	catchUp ();

	const auto	reg = size_t ( address & 0x3F );
	auto		value = s.regs[ reg ];

	switch ( reg )
	{
		case 0x11:	value = uint8_t ( ( value & 0x7F ) | ( s.line & 0x100 ) >> 1 );	break;
		case 0x12:	value = uint8_t ( s.line );										break;
		case 0x13:	value = s.lightpenX;											break;
		case 0x14:	value = s.lightpenY;											break;
		case 0x16:	value |= 0xC0;													break;
		case 0x18:	value |= 0x01;													break;
		case 0x19:	value = uint8_t ( s.interruptFlags | 0x70 | ( isInterruptActive ? 0x80 : 0 ) );	break;
		case 0x1A:	value |= 0xF0;													break;

		case 0x1E:
			value = s.spriteSpriteCollisions;
			s.readCollisions = 0x1E;
			s.cyclesUntilSettled = 2;
			break;

		case 0x1F:
			value = s.spriteBackgroundCollisions;
			s.readCollisions = 0x1F;
			s.cyclesUntilSettled = 2;
			break;

		default:
			if ( reg >= 0x2F )
				value = 0xFF;
			else if ( reg >= 0x20 )
				value |= 0xF0;
			break;
	}

	s.lastRegisterByte = value;

	return value;
}
//-----------------------------------------------------------------------------

void Vic::poke ( const uint16_t address, const uint8_t value ) noexcept
{
	catchUp ();

	const auto	reg = size_t ( address & 0x3F );

	s.lastRegisterByte = value;
	s.cyclesUntilSettled = 2;

	switch ( reg )
	{
		// Only to read
		case 0x13:
		case 0x14:
		case 0x1E:
		case 0x1F:
			return;

		case 0x17:
			if ( value != s.regs[ 0x17 ] )
				crunchSprites ( value );
			break;

		case 0x19:
			s.interruptFlags &= uint8_t ( ~value & 0x0F );
			updateInterrupts ();
			wakeUp ();
			return;

		case 0x1A:
			s.regs[ 0x1A ] = value & 0x0F;
			updateInterrupts ();
			wakeUp ();
			return;

		default:
			break;
	}

	if ( reg >= 0x2F )
		return;

	if ( reg >= 0x20 )
	{
		s.regs[ reg ] = value & 0x0F;
		s.colorWrite = { uint8_t ( reg ), s.regs[ reg ] };
		return;
	}

	const auto	hasChanged = s.regs[ reg ] != value;

	s.regs[ reg ] = value;

	if ( ! hasChanged )
		return;

	if ( reg == 0x11 || reg == 0x18 )
		watchMemory ();

	const auto	isSpriteX = reg <= 0x10 && ( reg & 1 ) == 0;

	if ( isSpriteX )
		for ( auto i = size_t ( 0 ); i < numSprites; ++i )
			s.sprites[ i ].x = uint16_t ( s.regs[ i * 2 ] | ( s.regs[ 0x10 ] >> i & 1 ) << 8 );

	const auto	changesTiming = reg <= 0x17 && ! isSpriteX && reg != 0x16;

	if ( changesTiming )
		wakeUp ();
}
//-----------------------------------------------------------------------------

// Taking the expansion away in just the right cycle mixes up the counters, that's how demos stretch sprites
void Vic::crunchSprites ( const uint8_t expansion ) noexcept
{
	for ( auto i = 0; i < numSprites; ++i )
	{
		auto&	sprite = s.sprites[ size_t ( i ) ];

		if ( ( expansion >> i & 1 ) || sprite.expansionFlipFlop )
			continue;

		if ( timing->cycles[ s.lineCycle ].has ( spriteCrunch ) )
			sprite.mc = uint8_t ( ( 0x2A & sprite.mcBase & sprite.mc ) | ( 0x15 & ( sprite.mcBase | sprite.mc ) ) );

		sprite.expansionFlipFlop = true;
	}
}
//-----------------------------------------------------------------------------

}
