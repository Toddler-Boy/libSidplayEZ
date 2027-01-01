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

	refreshStart = find ( [] ( const VicCycle& cycle )	{	return cycle.fetch == fetchRefresh;	} );
	matrixBusStart = find ( [] ( const VicCycle& cycle )	{	return cycle.has ( matrixBus );	} );
	matrixBusEnd = matrixBusStart + unsigned ( std::count_if ( timing->cycles, timing->cycles + timing->cyclesPerLine, [] ( const VicCycle& cycle )	{	return cycle.has ( matrixBus );	} ) );
	spriteDmaStart = find ( [] ( const VicCycle& cycle )	{	return cycle.has ( spriteDma );	} );
	spriteDisplayX = timing->cycles[ find ( [] ( const VicCycle& cycle )	{	return cycle.has ( spriteDisplay );	} ) ].x;

	for ( auto i = size_t ( 0 ); i < numSprites; ++i )
		spriteFetchStart[ i ] = find ( [ i ] ( const VicCycle& cycle )	{	return cycle.fetch == fetchSpritePointer && cycle.sprite == i;	} );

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

	// Another model has longer rows
	for ( auto& colors : rowColors )
		colors.fill ( mixedColors );

	for ( auto& line : lines )
		line.isValid = false;

	recordedLine = nullptr;
	isKeepingLine = false;
	isDrawingAgain = false;

	usedPages = {};
	pageWrites.fill ( -1 );
	machine.getMemory ().setWatchedPages ( {} );

	clockedTime = eventScheduler.getTime ( EVENT_CLOCK_PHI1 ) - 1;
	blindUntil = 0;
	registerBytes.fill ( {} );
	wakeUp ();
}
//-----------------------------------------------------------------------------

void Vic::event () noexcept
{
	const auto	now = eventScheduler.getTime ( EVENT_CLOCK_PHI1 );

	clockUntil ( now, true );
	eventScheduler.schedule ( *this, isKeepingLine ? getCyclesToSignal ( unsigned ( now - clockedTime ) ) : getQuietCycles () );
}
//-----------------------------------------------------------------------------

// Up to the cycle that's in its second half. Between two cycles, the next one's event is still to come
void Vic::catchUp () noexcept
{
	clockUntil ( eventScheduler.getTime ( EVENT_CLOCK_PHI1 ) - 1, false );
}
//-----------------------------------------------------------------------------

// The same, but it can still be at the start of a line that's kept. Enough for everything that doesn't change the line
void Vic::catchUpLines () noexcept
{
	clockUntil ( eventScheduler.getTime ( EVENT_CLOCK_PHI1 ) - 1, true );
}
//-----------------------------------------------------------------------------

void Vic::clockUntil ( const event_clock_t time, const bool canWaitInLine ) noexcept
{
	if ( timing->isForC128 )
		clockLines<true> ( time, canWaitInLine );
	else
		clockLines<false> ( time, canWaitInLine );
}
//-----------------------------------------------------------------------------

template <bool isForC128>
void Vic::clockLines ( const event_clock_t time, const bool canWaitInLine ) noexcept
{
	while ( clockedTime < time )
	{
		const auto	maxCycles = unsigned ( time - clockedTime );

		if ( s.lineCycle == lineStart )
		{
			isKeepingLine = isKeepingLine || canKeepLine ();

			if ( isKeepingLine )
			{
				sendSignals ( maxCycles );

				if ( maxCycles >= timing->cyclesPerLine )
				{
					keepLine ();
					continue;
				}

				if ( ! canWaitInLine )
					drawLineAgain<isForC128> ( time );

				return;
			}

			if ( const auto cycles = drawBorderLines ( maxCycles ) )
			{
				clockedTime += cycles;
				continue;
			}
		}

		clockSome<isForC128> ( maxCycles );
	}
}
//-----------------------------------------------------------------------------

template <bool isForC128>
void Vic::clockSome ( const unsigned maxCycles ) noexcept
{
	if ( const auto columns = drawColumns<isForC128> ( maxCycles ) )
	{
		clockedTime += columns;
		return;
	}

	if ( isForC128 && s.followsCpu )
		clock<true> ();
	else
		clock<false> ();

	++clockedTime;
}
//-----------------------------------------------------------------------------

template void Vic::clockSome<false> ( unsigned ) noexcept;
template void Vic::clockSome<true> ( unsigned ) noexcept;
//-----------------------------------------------------------------------------

// The last line of a frame goes on for another cycle
Vic::Beam Vic::getBeam () const noexcept
{
	const auto	cyclesPerLine = timing->cyclesPerLine;
	const auto	elapsed = unsigned ( std::max ( eventScheduler.getTime ( EVENT_CLOCK_PHI1 ) - 1 - clockedTime, event_clock_t ( 0 ) ) );
	const auto	start = s.isFrameStart ? 0 : s.line * cyclesPerLine + s.lineCycle;
	const auto	now = ( start + elapsed ) % ( timing->numLines * cyclesPerLine );

	return { now == 0 ? timing->numLines - 1 : now / cyclesPerLine, now % cyclesPerLine };
}
//-----------------------------------------------------------------------------

// After something that changes when it needs the bus or an interrupt
void Vic::wakeUp () noexcept
{
	eventScheduler.cancel ( *this );
	eventScheduler.schedule ( *this, 0, EVENT_CLOCK_PHI1 );
}
//-----------------------------------------------------------------------------

// Something has changed that gets on the screen cycle by cycle, this line isn't like any other
void Vic::unsettle () noexcept
{
	s.cyclesUntilSettled = 2;
	recordedLine = nullptr;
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

	const auto	readsFromCpu = s.isBadLine && isBusTaken && s.cyclesUntilBus && ! isFast ();

	// The first cycle of a frame still counts as the last line. A bad line that starts too late reads what the CPU does,
	// and a collision isn't known before the pixels are
	if ( s.isFrameStart || readsFromCpu || ( sprites && ( interrupts & ( spriteSpriteInterrupt | spriteBackgroundInterrupt ) ) ) )
		return 1;

	// The CPU's bytes don't stay forever
	constexpr auto	longestFastSleep = BusLog::numCycles / 2;

	auto	quiet = isFast () ? longestFastSleep : cyclesPerLine * timing->numLines;

	auto waitForLine = [ & ] ( const unsigned line, const unsigned cycle )
	{
		const auto	lines = line > s.line ? line - s.line : line + timing->numLines - s.line;

		quiet = std::min ( quiet, lines * cyclesPerLine + cycle - s.lineCycle );
	};

	if ( interrupts & rasterInterrupt )
		waitForLine ( getRasterLine (), 0 );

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

	forSpriteLines ( [ & ] ( const unsigned line )
	{
		if ( line == s.line && s.lineCycle < spriteDmaStart )
			quiet = std::min ( quiet, spriteDmaStart - s.lineCycle );
		else
			waitForLine ( line, spriteDmaStart );
	} );

	if ( s.spriteDma )
	{
		const auto	isBehindStart = s.lineCycle >= spriteDmaStart;

		quiet = std::min ( quiet, spriteDmaStart + ( isBehindStart ? cyclesPerLine : 0 ) - s.lineCycle );

		if ( isBehindStart || s.lineCycle < matrixBusStart )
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

/**
* From the middle of one cycle, right after the CPU, to the middle of the next one
*
* @tparam followsCpu around 2 MHz it reads what the CPU does. All others don't have to ask for that in every cycle
*/
template <bool followsCpu>
void Vic::clock () noexcept
{
	const auto&	lastCycle = timing->cycles[ s.lineCycle ];

	fetchSpritesSecondHalf ( lastCycle );

	if constexpr ( followsCpu )
		if ( s.isMatrixFromCpu )
			fetchMatrixFromCpu ();

	if ( ++s.lineCycle == timing->cyclesPerLine )
		s.lineCycle = 0;

	const auto&	cycle = timing->cycles[ s.lineCycle ];

	//
	// The first half belongs to the VIC
	//
	s.lastReadByte = followsCpu ? fetchFirstHalfAt ( cycle, clockedTime + 1 ) : fetchFirstHalf ( cycle );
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
	{
		copyLine ();
		startLine ();
	}
	else if ( s.lineCycle == 1 && s.isFrameStart )
		startFrame ();

	// These only change with the line or a register
	if ( s.cyclesUntilSettled || s.lineCycle < 2 )
		checkLine ();

	clockSprites ( cycle );
	clockGraphics ( cycle );
	clockBus<followsCpu> ( cycle );

	s.memoryBank = s.nextMemoryBank;
	s.oldControl = s.regs[ 0x11 ];

	if constexpr ( followsCpu )
	{
		s.wasFast = isFast ();
		s.followsCpu = s.wasFast || s.isMatrixFromCpu;
	}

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

	// What wasn't in use in the last frame goes away here, everything new comes at once
	machine.getMemory ().setWatchedPages ( std::exchange ( usedPages, {} ) );
	watchMemory ();
}
//-----------------------------------------------------------------------------

void Vic::checkLine () noexcept
{
	checkRaster ();
	checkVerticalBorder ();
	updateBadLine ();
}
//-----------------------------------------------------------------------------

void Vic::checkRaster () noexcept
{
	const auto	isRasterLine = s.line == getRasterLine ();

	if ( isRasterLine && ! s.wasRasterLine )
		setInterrupt ( rasterInterrupt );

	s.wasRasterLine = isRasterLine;
}
//-----------------------------------------------------------------------------

void Vic::checkVerticalBorder () noexcept
{
	const auto	control = s.regs[ 0x11 ];
	const auto	has25Rows = ( control & 0x08 ) != 0;

	if ( s.line == ( has25Rows ? openLine25 : openLine24 ) && ( control & 0x10 ) )
	{
		s.isVerticalBorder = false;
		s.willBeVerticalBorder = false;
	}

	if ( s.line == ( has25Rows ? closeLine25 : closeLine24 ) )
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
		if ( s.line == ( ( s.regs[ 0x11 ] & 0x08 ) ? closeLine25 : closeLine24 ) )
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
template <bool followsCpu>
void Vic::clockBus ( const VicCycle& cycle ) noexcept
{
	const auto	needsBus = ( s.isBadLine && cycle.has ( matrixBus ) ) || ( s.spriteDma & cycle.spriteBus );

	// The first of these cycles counts already
	if ( ! needsBus )
		s.cyclesUntilBus = 3 + 1;
	else if ( s.cyclesUntilBus )
		--s.cyclesUntilBus;

	// A fast CPU keeps it, and when it gets slow it only notices one cycle later
	if constexpr ( followsCpu )
		if ( isFast () )
			s.cyclesUntilBus = 3 + 1 + 1;

	// Sprite 0 has it in the same cycle it's found in, that takes a moment
	const auto	isLate = std::exchange ( hasSprite0Started, false );

	if ( needsBus != isBusTaken )
	{
		isBusTaken = needsBus;
		recordSignal ( uint8_t ( ! needsBus ? Signal::returnsBus : isLate ? Signal::takesBus | Signal::isLate : Signal::takesBus ) );

		if ( ! isDrawingAgain )
			machine.setBusAvailable ( ! needsBus, needsBus && isLate );
	}

	if ( s.isBadLine && cycle.has ( matrixFetch ) )
		fetchMatrixAndColor ();
}
//-----------------------------------------------------------------------------

void Vic::setInterrupt ( const InterruptFlag flag ) noexcept
{
	recordSignal ( flag );

	if ( isDrawingAgain )
		return;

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
	unsettle ();

	wakeUp ();
}
//-----------------------------------------------------------------------------

void Vic::clearLightpen () noexcept
{
	if ( ! s.isLightpenLow )
		return;

	catchUpLines ();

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

void Vic::keepRegisterByte ( const unsigned cycle, const uint8_t value ) noexcept
{
	const auto	isMatrixFetch = timing->cycles[ cycle ].has ( matrixFetch ) && timing->isForC128;

	if ( ! timing->cycles[ cycle ].isSpriteFetch () && ! isMatrixFetch )
		return;

	// The one from the line before is still waiting
	if ( registerBytes[ cycle ].time >= clockedTime )
		catchUpLines ();

	registerBytes[ cycle ] = { eventScheduler.getTime ( EVENT_CLOCK_PHI1 ) - 1, value };
}
//-----------------------------------------------------------------------------

// Many programs wait for a line, and that's known without catching up. The same goes for everything they have written
uint8_t Vic::peek ( const uint16_t address ) noexcept
{
	const auto	beam = getBeam ();
	const auto	reg = size_t ( address & 0x3F );
	auto		value = s.regs[ reg ];

	switch ( reg )
	{
		case 0x11:	value = uint8_t ( ( value & 0x7F ) | ( beam.line & 0x100 ) >> 1 );	break;
		case 0x12:	value = uint8_t ( beam.line );										break;
		case 0x16:	value |= 0xC0;														break;
		case 0x18:	value |= 0x01;														break;
		case 0x1A:	value |= 0xF0;														break;

		case 0x13:
			catchUp ();
			value = s.lightpenX;
			break;

		case 0x14:
			catchUp ();
			value = s.lightpenY;
			break;

		case 0x19:
			catchUpLines ();
			value = uint8_t ( s.interruptFlags | 0x70 | ( isInterruptActive ? 0x80 : 0 ) );
			break;

		case 0x1E:
			catchUp ();
			value = s.spriteSpriteCollisions;
			s.readCollisions = 0x1E;
			unsettle ();
			break;

		case 0x1F:
			catchUp ();
			value = s.spriteBackgroundCollisions;
			s.readCollisions = 0x1F;
			unsettle ();
			break;

		case 0x2F:
			value = uint8_t ( timing->isForC128 ? value | 0xF8 : 0xFF );
			break;

		case speedRegister:
			value = uint8_t ( timing->isForC128 ? value | 0xFC : 0xFF );
			break;

		default:
			if ( reg > speedRegister )
				value = 0xFF;
			else if ( reg >= 0x20 )
				value |= 0xF0;
			break;
	}

	keepRegisterByte ( beam.cycle, value );

	return value;
}
//-----------------------------------------------------------------------------

// Then nobody has to know about the write
bool Vic::hasNoEffect ( const size_t reg, const uint8_t value ) const noexcept
{
	const auto	isOnlyToRead = reg == 0x13 || reg == 0x14 || reg == 0x1E || reg == 0x1F || reg >= 0x2F;

	// This one clears the interrupts. And the new chips show a gray dot when somebody writes to a color
	const auto	canBeSame = reg != 0x19 && ( reg < 0x20 || timing->isOldChip );
	const auto	hasOnly4Bits = reg == 0x1A || reg >= 0x20;

	return isOnlyToRead || ( canBeSame && s.regs[ reg ] == ( hasOnly4Bits ? value & 0x0F : value ) );
}
//-----------------------------------------------------------------------------

void Vic::poke ( const uint16_t address, const uint8_t value ) noexcept
{
	const auto	reg = size_t ( address & 0x3F );

	keepRegisterByte ( getBeam ().cycle, value );

	if ( timing->isForC128 && ( reg == 0x2F || reg == speedRegister ) )
	{
		pokeForC128 ( reg, value );
		return;
	}

	if ( hasNoEffect ( reg, value ) )
		return;

	catchUp ();

	blindUntil = 0;
	unsettle ();

	switch ( reg )
	{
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

void Vic::pokeForC128 ( const size_t reg, const uint8_t value ) noexcept
{
	const auto	changesSpeed = reg == speedRegister && ( value & 1 ) != uint8_t ( isFast () );

	if ( changesSpeed )
	{
		catchUp ();
		unsettle ();
	}

	s.regs[ reg ] = value;

	if ( ! changesSpeed )
		return;

	s.followsCpu = true;

	const auto	cyclesPerLine = timing->cyclesPerLine;

	machine.setFastCpu ( isFast (), ( getBeam ().cycle + cyclesPerLine - refreshStart ) % cyclesPerLine, cyclesPerLine );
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
