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
#include <cstring>
#include <utility>

#include "../Machine.h"
#include "Vic.h"

#if SID_X86
	#include <immintrin.h>
#elif SID_NEON
	#include <arm_neon.h>
#endif

namespace libUltra64::c64
{

// Pixels are colors, or the registers that have them
enum : uint8_t
{
	black = 0x00,
	borderColor = 0x20,
	backgroundColor,
	backgroundColor1,
	backgroundColor2,
	backgroundColor3,
	spriteColor1,
	spriteColor3,
	firstSpriteColor,

	// These depend on the character
	matrixLow = 0x40,
	matrixHigh,
	characterColor,
	characterColorOf8,
	backgroundOfCharacter,
};
//-----------------------------------------------------------------------------

void Vic::draw ( const VicCycle& cycle ) noexcept
{
	if ( s.lineCycle == 1 )
		s.linePosition = 0;

	if ( ! s.cyclesUntilSettled )
	{
		drawSettled ( cycle );
		return;
	}

	Pixels	pixels;

	drawGraphics ( cycle, pixels );
	drawSprites ( cycle, pixels );
	drawBorder ( pixels );
	drawColors ( pixels );
}
//-----------------------------------------------------------------------------

void Vic::drawGraphicsPixel ( const int position, Pixels& pixels ) noexcept
{
	// By the video mode: extended colors, bitmap and multicolor, and then the pixel
	static constexpr uint8_t	sources[ 8 ][ 4 ] =
	{
		{ backgroundColor, backgroundColor, characterColor, characterColor },
		{ backgroundColor, backgroundColor1, backgroundColor2, characterColorOf8 },
		{ matrixLow, matrixLow, matrixHigh, matrixHigh },
		{ backgroundColor, matrixHigh, matrixLow, characterColor },
		{ backgroundOfCharacter, backgroundOfCharacter, characterColor, characterColor },
		{ black, black, black, black },
		{ black, black, black, black },
		{ black, black, black, black },
	};

	if ( position == s.xScroll )
	{
		s.shown = s.next;
		s.pixelFlipFlop = true;
	}

	const auto	isSet = ( s.shown.pixels & 0x80 ) != 0;
	const auto	isMulticolor = ( s.videoMode & 2 ) || ( s.shown.color & 8 );

	if ( ! isMulticolor )
		s.pixel = isSet ? 3 : 0;
	else if ( ! s.oldMulticolorMode )
		s.pixel = isSet ? 2 : 0;
	else if ( s.pixelFlipFlop )
		s.pixel = s.shown.pixels >> 6;

	s.shown.pixels = uint8_t ( s.shown.pixels << 1 );
	s.pixelFlipFlop = ! s.pixelFlipFlop;

	auto	color = sources[ s.videoMode | s.multicolorMode ][ s.pixel ];

	switch ( color )
	{
		case matrixLow:				color = s.shown.matrix & 0x0F;								break;
		case matrixHigh:			color = s.shown.matrix >> 4;								break;
		case characterColor:		color = s.shown.color;										break;
		case characterColorOf8:		color = s.shown.color & 7;									break;
		case backgroundOfCharacter:	color = uint8_t ( backgroundColor + ( s.shown.matrix >> 6 ) );	break;
		default:																				break;
	}

	pixels.colors[ size_t ( position ) ] = color;
	pixels.areForeground[ size_t ( position ) ] = ( s.pixel & 2 ) != 0;
}
//-----------------------------------------------------------------------------

void Vic::drawGraphics ( const VicCycle& cycle, Pixels& pixels ) noexcept
{
	const auto	control = s.regs[ 0x11 ];
	const auto	control2 = s.regs[ 0x16 ];
	const auto	newMode = uint8_t ( ( control & 0x60 ) >> 4 );

	for ( auto i = 0; i < 4; ++i )
		drawGraphicsPixel ( i, pixels );

	// The mode changes in the middle of a cycle. In the old chips, new bits show up before the old ones are gone
	s.multicolorMode = ( control2 & 0x10 ) ? 1 : 0;

	if ( timing->isOldChip )
		s.videoMode |= newMode;

	drawGraphicsPixel ( 4, pixels );
	drawGraphicsPixel ( 5, pixels );

	if ( timing->isOldChip )
		s.videoMode &= newMode;

	drawGraphicsPixel ( 6, pixels );

	if ( s.multicolorMode && ! s.oldMulticolorMode )
		s.pixelFlipFlop = false;

	s.oldMulticolorMode = s.multicolorMode;

	drawGraphicsPixel ( 7, pixels );

	if ( ! timing->isOldChip )
		s.videoMode = newMode;

	loadGraphics ( cycle );
}
//-----------------------------------------------------------------------------

void Vic::loadGraphics ( const VicCycle& cycle ) noexcept
{
	s.next = s.fetched;

	if ( ! cycle.has ( matrixFetch ) || s.isVerticalBorder )
	{
		s.fetched.pixels = 0;
		s.drawnColumn = 0;
		return;
	}

	s.fetched.pixels = s.graphics;
	s.xScroll = s.regs[ 0x16 ] & 7;

	if ( s.isIdle )
	{
		s.fetched.matrix = 0;
		s.fetched.color = 0;
	}
	else
	{
		s.fetched.matrix = s.matrix[ s.drawnColumn ];
		s.fetched.color = s.colors[ s.drawnColumn ];
		++s.drawnColumn;
	}
}
//-----------------------------------------------------------------------------

// The ones that are at their place start to shift
void Vic::startSprites ( const unsigned x ) noexcept
{
	const auto	waiting = unsigned ( s.spritesPending & ~s.spritesActive & ~s.spritesHalted );

	for ( auto i = 0u; waiting >> i; ++i )
		if ( ( waiting >> i & 1 ) && s.spriteX[ i ] == x )
		{
			const auto	bit = uint8_t ( 1 << i );

			s.spritesActive |= bit;
			s.spriteExpansionFlipFlops |= bit;
			s.spritePixelFlipFlops |= bit;
		}
}
//-----------------------------------------------------------------------------

void Vic::drawSpritesPixel ( const int position, Pixels& pixels ) noexcept
{
	if ( ! s.spritesActive )
		return;

	auto	collisions = uint8_t ( 0 );
	auto	front = size_t ( 0 );

	// The first sprite is in front of all others
	for ( auto i = size_t ( numSprites ); i-- > 0; )
	{
		const auto	bit = uint8_t ( 1 << i );

		if ( ! ( s.spritesActive & bit ) )
			continue;

		auto&	shift = s.spriteShift[ i ];
		auto&	pixel = s.spritePixel[ i ];

		if ( ! shift && ! pixel )
		{
			s.spritesActive &= uint8_t ( ~bit );
			continue;
		}

		if ( ! ( s.spritesHalted & bit ) )
		{
			if ( s.spriteExpansionFlipFlops & bit )
			{
				if ( s.spriteMulticolor & bit )
				{
					if ( s.spritePixelFlipFlops & bit )
						pixel = uint8_t ( shift >> 22 & 3 );

					s.spritePixelFlipFlops ^= bit;
				}
				else if ( ( s.spritePixelFlipFlops & bit ) || timing->isOldChip )
				{
					pixel = uint8_t ( shift >> 22 & 2 );
				}
				else
				{
					s.spritePixelFlipFlops |= bit;
				}

				shift <<= 1;
			}

			if ( s.spriteExpansion & bit )
				s.spriteExpansionFlipFlops ^= bit;
			else
				s.spriteExpansionFlipFlops |= bit;
		}

		if ( pixel )
		{
			front = i;
			collisions |= bit;
		}
	}

	if ( ! collisions )
		return;

	const auto	isForeground = pixels.areForeground[ size_t ( position ) ];

	if ( ! isForeground || ! ( s.spritePriority >> front & 1 ) )
		pixels.colors[ size_t ( position ) ] = s.spritePixel[ front ] == 1 ? spriteColor1 : s.spritePixel[ front ] == 3 ? spriteColor3 : uint8_t ( firstSpriteColor + front );

	if ( isForeground )
		s.spriteBackgroundCollisions |= collisions;

	if ( collisions & ( collisions - 1 ) )
		s.spriteSpriteCollisions |= collisions;
}
//-----------------------------------------------------------------------------

void Vic::drawSprites ( const VicCycle& cycle, Pixels& pixels ) noexcept
{
	const auto	spriteBit = uint8_t ( 1 << cycle.sprite );
	const auto	pointerBit = cycle.fetch == fetchSpritePointer ? spriteBit : uint8_t ( 0 );
	const auto	dataBit = cycle.fetch == fetchSpriteData ? spriteBit : uint8_t ( 0 );

	auto drawPixel = [ & ] ( const int position )
	{
		startSprites ( cycle.x + unsigned ( position ) );
		drawSpritesPixel ( position, pixels );
	};

	drawPixel ( 0 );
	drawPixel ( 1 );

	s.spritesActive &= uint8_t ( ~dataBit );
	drawPixel ( 2 );

	s.spritesHalted |= pointerBit;
	drawPixel ( 3 );

	if ( cycle.has ( spriteDisplay ) )
		s.spritesPending = s.spriteDisplay;

	if ( dataBit )
		s.spriteShift[ cycle.sprite ] = s.sprites[ cycle.sprite ].data;

	drawPixel ( 4 );
	drawPixel ( 5 );

	const auto	multicolor = s.regs[ 0x1C ];

	if ( ! timing->isOldChip )
	{
		const auto	toggled = uint8_t ( ( multicolor ^ s.spriteMulticolor ) & ~s.spriteExpansionFlipFlops );

		s.spritePixelFlipFlops ^= toggled;
		s.spritePixelFlipFlops |= uint8_t ( toggled & ~multicolor );
		s.spriteMulticolor = multicolor;
	}

	s.spritePriority = s.regs[ 0x1B ];
	s.spriteExpansion = s.regs[ 0x1D ];
	drawPixel ( 6 );

	if ( timing->isOldChip )
	{
		s.spritePixelFlipFlops &= uint8_t ( ~( multicolor ^ s.spriteMulticolor ) );
		s.spriteMulticolor = multicolor;
	}

	s.spritesHalted &= uint8_t ( ~dataBit );
	drawPixel ( 7 );

	for ( auto i = size_t ( 0 ); i < numSprites; ++i )
		s.spriteX[ i ] = s.sprites[ i ].x;
}
//-----------------------------------------------------------------------------

// With 38 columns it starts a pixel earlier and ends a pixel earlier
void Vic::drawBorder ( Pixels& pixels ) noexcept
{
	const auto	has40Columns = ( s.regs[ 0x16 ] & 0x08 ) != 0;

	if ( s.wasBorder )
		std::fill_n ( pixels.colors.begin (), has40Columns || s.isBorder ? 8 : 7, uint8_t ( borderColor ) );
	else if ( s.isBorder && ! has40Columns )
		pixels.colors[ 7 ] = borderColor;

	s.wasBorder = s.isBorder;
}
//-----------------------------------------------------------------------------

// A cycle later the pixels get their colors, an old chip is one pixel ahead with that
void Vic::drawColors ( const Pixels& pixels ) noexcept
{
	// A new color takes one more cycle
	if ( s.oldColorWrite.reg )
		s.colorTable[ s.oldColorWrite.reg ] = s.oldColorWrite.value;

	const auto	line = &s.linePixels[ s.linePosition ];

	for ( auto i = size_t ( 0 ); i < 8; ++i )
	{
		auto&	pixel = s.cyclePixels[ timing->isOldChip ? ( i + 1 ) & 7 : i ];

		// The new chips show a gray dot when somebody writes to the color
		pixel = ! timing->isOldChip && i == 0 && s.oldColorWrite.reg && pixel == s.oldColorWrite.reg ? uint8_t ( 0x0F ) : s.colorTable[ pixel ];

		line[ i ] = s.cyclePixels[ i ];
		s.cyclePixels[ i ] = pixels.colors[ i ];
	}

	s.linePosition += 8;

	s.oldColorWrite = s.colorWrite;
	s.colorWrite = {};
}
//-----------------------------------------------------------------------------

void Vic::copyLine () noexcept
{
	const auto	width = getPictureWidth ();
	const auto	row = getRow ();

	std::copy_n ( s.linePixels.begin (), width, &pictures[ drawnPicture ][ size_t ( row ) * width ] );
	rowColors[ drawnPicture ][ row ] = mixedColors;

	finishRow ( row );
}
//-----------------------------------------------------------------------------

// Most of the time it's still there from two frames ago
void Vic::fillLine ( const uint8_t color ) noexcept
{
	const auto	width = getPictureWidth ();
	const auto	row = getRow ();

	if ( std::exchange ( rowColors[ drawnPicture ][ row ], color ) != color )
		std::fill_n ( &pictures[ drawnPicture ][ size_t ( row ) * width ], width, color );

	finishRow ( row );
}
//-----------------------------------------------------------------------------

void Vic::finishRow ( const unsigned row ) noexcept
{
	if ( row + 1 == timing->numLines )
	{
		drawnPicture = 1 - drawnPicture;
		++pictureNumber;
	}
}
//-----------------------------------------------------------------------------

// The register writes are all through: the last pixels get their colors, and the fast functions can take over
void Vic::settle () noexcept
{
	for ( auto& pixel : s.cyclePixels )
		pixel = s.colorTable[ pixel ];

	updatePalette ();
}
//-----------------------------------------------------------------------------

// The same as the table in drawGraphicsPixel ()
void Vic::updatePalette () noexcept
{
	const auto&	colors = s.colorTable;
	const auto	background = colors[ backgroundColor ];

	palette = {};
	palette.colorMask = 0x0F;

	for ( auto i = size_t ( 0 ); i < 4; ++i )
		palette.backgrounds[ i ] = colors[ backgroundColor + i ];

	switch ( s.videoMode | s.multicolorMode )
	{
		case 0:
			palette.fixed = background * 0x0101u;
			palette.color = 0x01010000;
			break;

		case 1:
			palette.fixed = background | colors[ backgroundColor1 ] << 8 | colors[ backgroundColor2 ] << 16;
			palette.color = 0x01000000;
			palette.colorMask = 7;
			break;

		case 2:
			palette.matrixLow = 0x0101;
			palette.matrixHigh = 0x01010000;
			break;

		case 3:
			palette.fixed = background;
			palette.matrixHigh = 0x0100;
			palette.matrixLow = 0x010000;
			palette.color = 0x01000000;
			break;

		case 4:
			palette.background = 0x0101;
			palette.color = 0x01010000;
			break;

		default:	// black
			break;
	}
}
//-----------------------------------------------------------------------------

using KindTable = std::array<uint64_t, 256>;

// All 8 pixels of a byte, or 4 that are two pixels wide
static constexpr auto makeKinds = [] ( const bool isMulticolor )
{
	KindTable	table = {};

	for ( auto byte = size_t ( 0 ); byte < table.size (); ++byte )
		for ( auto i = size_t ( 0 ); i < 8; ++i )
		{
			const auto	kind = isMulticolor ? byte >> ( 6 - ( i & 6 ) ) & 3 : ( byte >> ( 7 - i ) & 1 ) * 3;

			table[ byte ] |= uint64_t ( kind ) << ( i * 8 );
		}

	return table;
};

static constexpr auto	hiresKinds = makeKinds ( false );
static constexpr auto	multicolorKinds = makeKinds ( true );

static constexpr auto	allPixels = 0x0101010101010101ull;
//-----------------------------------------------------------------------------

// For each byte the one it selects from the table
[[ nodiscard ]] static sidinline uint64_t lookUp ( const uint32_t table, const uint64_t indexes ) noexcept
{
#if SID_X86
	return uint64_t ( _mm_cvtsi128_si64 ( _mm_shuffle_epi8 ( _mm_cvtsi32_si128 ( int ( table ) ), _mm_cvtsi64_si128 ( int64_t ( indexes ) ) ) ) );
#else
	return vget_lane_u64 ( vreinterpret_u64_u8 ( vtbl1_u8 ( vcreate_u8 ( table ), vcreate_u8 ( indexes ) ) ), 0 );
#endif
}
//-----------------------------------------------------------------------------

sidinline bool Vic::isMulticolor ( const Graphics& graphics ) const noexcept
{
	return ( s.videoMode & 2 ) || ( graphics.color & 8 );
}
//-----------------------------------------------------------------------------

sidinline Vic::Cell Vic::getCell ( const Graphics& graphics, const uint64_t kinds ) const noexcept
{
	const auto	matrix = graphics.matrix;
	const auto	table = palette.fixed
					  + palette.matrixLow * ( matrix & 0x0F )
					  + palette.matrixHigh * ( matrix >> 4 )
					  + palette.color * ( graphics.color & palette.colorMask )
					  + palette.background * palette.backgrounds[ matrix >> 6 ];

	return { lookUp ( table, kinds ), kinds };
}
//-----------------------------------------------------------------------------

sidinline Vic::Cell Vic::drawSettledGraphics () noexcept
{
	const auto	isMulticolorMode = s.multicolorMode != 0;
	const auto	scroll = s.xScroll * 8u;

	auto	cell = getCell ( s.next, ( isMulticolorMode && isMulticolor ( s.next ) ? multicolorKinds : hiresKinds )[ s.next.pixels ] );

	if ( scroll )
	{
		// What's left of the last one, it can start with the second half of a wide pixel
		const auto	pixels = s.shown.pixels;
		const auto	isWide = isMulticolorMode && isMulticolor ( s.shown );
		const auto	kinds = ! isWide ? hiresKinds[ pixels ] : s.pixelFlipFlop ? multicolorKinds[ pixels ] : s.pixel | multicolorKinds[ uint8_t ( pixels << 1 ) ] << 8;
		const auto	last = getCell ( s.shown, kinds );
		const auto	mask = ( 1ull << scroll ) - 1;

		cell.colors = ( last.colors & mask ) | cell.colors << scroll;
		cell.kinds = ( last.kinds & mask ) | cell.kinds << scroll;
	}

	s.shown = s.next;
	s.shown.pixels = uint8_t ( s.next.pixels << ( 8 - s.xScroll ) );
	s.pixelFlipFlop = ( s.xScroll & 1 ) == 0;
	s.pixel = uint8_t ( cell.kinds >> 56 );

	// Without the multicolor mode these are 2, see drawGraphicsPixel ()
	if ( s.pixel == 3 && ! isMulticolorMode && isMulticolor ( s.shown ) )
		s.pixel = 2;

	return cell;
}
//-----------------------------------------------------------------------------

// In one of the next 8 pixels?
bool Vic::canSpriteStart ( const unsigned x ) const noexcept
{
	const auto	waiting = unsigned ( s.spritesPending & ~s.spritesHalted );

	for ( auto i = 0u; waiting >> i; ++i )
		if ( ( waiting >> i & 1 ) && s.spriteX[ i ] - x < 8 )
			return true;

	return false;
}
//-----------------------------------------------------------------------------

void Vic::drawSettledSprites ( const VicCycle& cycle, Cell& cell ) noexcept
{
	const auto	changesSprites = cycle.isSpriteFetch () || cycle.has ( spriteDisplay );

	if ( ! s.spritesActive && ! changesSprites && ! canSpriteStart ( cycle.x ) )
		return;

	Pixels	pixels;

	const auto	areForeground = cell.kinds >> 1 & allPixels;

	std::memcpy ( &pixels.colors, &cell.colors, 8 );
	std::memcpy ( &pixels.areForeground, &areForeground, 8 );

	drawSprites ( cycle, pixels );

	for ( auto& color : pixels.colors )
		color = s.colorTable[ color ];

	std::memcpy ( &cell.colors, &pixels.colors, 8 );
}
//-----------------------------------------------------------------------------

sidinline void Vic::drawSettledBorder ( Cell& cell ) noexcept
{
	if ( ! s.wasBorder && ! s.isBorder )
		return;

	constexpr auto	lastPixel = 0xFFull << 56;

	const auto	has40Columns = ( s.regs[ 0x16 ] & 0x08 ) != 0;
	const auto	color = s.colorTable[ borderColor ] * allPixels;
	auto		mask = 0ull;

	if ( s.wasBorder )
		mask = has40Columns || s.isBorder ? ~0ull : ~lastPixel;
	else if ( ! has40Columns )
		mask = lastPixel;

	cell.colors = ( cell.colors & ~mask ) | ( color & mask );
	s.wasBorder = s.isBorder;
}
//-----------------------------------------------------------------------------

void Vic::drawSettled ( const VicCycle& cycle ) noexcept
{
	auto	cell = drawSettledGraphics ();

	loadGraphics ( cycle );

	if ( s.spritesActive | s.spritesPending | s.spriteDisplay )
	{
		drawSettledSprites ( cycle, cell );
	}
	else if ( cycle.isSpriteFetch () )
	{
		const auto	bit = uint8_t ( 1 << cycle.sprite );

		if ( cycle.fetch == fetchSpritePointer )
		{
			s.spritesHalted |= bit;
		}
		else
		{
			s.spritesHalted &= uint8_t ( ~bit );
			s.spriteShift[ cycle.sprite ] = s.sprites[ cycle.sprite ].data;
		}
	}

	drawSettledBorder ( cell );

	std::memcpy ( &s.linePixels[ s.linePosition ], &s.cyclePixels, 8 );
	std::memcpy ( &s.cyclePixels, &cell.colors, 8 );

	s.linePosition += 8;
}
//-----------------------------------------------------------------------------

/**
* Between the borders, where nothing but characters is fetched and drawn. Also when the border covers them
*
* @return how many cycles it has done, 0 = none because something else is going on
*/
template <bool isForC128>
unsigned Vic::drawColumns ( const unsigned maxColumns ) noexcept
{
	const auto	firstCycle = matrixBusStart + 6;
	const auto	endCycle = matrixBusEnd - 1;

	if ( s.lineCycle < firstCycle || s.lineCycle >= endCycle || s.cyclesUntilSettled || s.spritesActive || s.wasBorder != s.isBorder || ( s.isBadLine && s.cyclesUntilBus ) )
		return 0;

	// Up to the next sprite
	const auto	x = timing->cycles[ s.lineCycle ].x;
	const auto	waiting = unsigned ( s.spritesPending & ~s.spritesHalted );
	auto		columns = std::min ( maxColumns, endCycle - s.lineCycle );

	for ( auto i = 0u; waiting >> i; ++i )
		if ( ( waiting >> i & 1 ) && s.spriteX[ i ] >= x )
			columns = std::min ( columns, ( s.spriteX[ i ] - x ) / 8u );

	if ( ! columns )
		return 0;

	const auto&	memory = machine.getMemory ();
	const auto	bank = s.memoryBank;
	const auto	control = s.regs[ 0x11 ];
	const auto	layout = s.regs[ 0x18 ];
	const auto	isBitmap = ( control & 0x20 ) != 0;
	const auto	graphicsStart = unsigned ( isBitmap ? ( layout & 0x08 ) << 10 : ( layout & 0x0E ) << 10 ) | s.rc;
	const auto	addressMask = ( control & 0x40 ) ? 0x39FFu : 0x3FFFu;
	const auto	border = s.colorTable[ borderColor ] * allPixels;

	auto	pages = uint64_t ( 0 );
	auto	colorPages = 0u;

	auto read = [ & ] ( const unsigned address ) sidinline_lambda
	{
		pages |= 1ull << ( address >> 8 );

		return memory.readVideo ( uint16_t ( address | bank ) );
	};

	auto readGraphics = [ & ] () sidinline_lambda
	{
		const auto	character = isBitmap ? unsigned ( s.vc ) : unsigned ( s.matrix[ s.column ] );

		return read ( ( graphicsStart | character << 3 ) & addressMask );
	};

	const auto&	cycle = timing->cycles[ s.lineCycle ];
	const auto	idleByte = s.isIdle ? read ( 0x3FFF & addressMask ) : uint8_t ( 0 );

	auto	line = &s.linePixels[ s.linePosition ];

	auto draw = [ & ] ( const uint64_t colors ) sidinline_lambda
	{
		std::memcpy ( line, &s.cyclePixels, 8 );
		std::memcpy ( &s.cyclePixels, &colors, 8 );
		line += 8;
	};

	const auto	isEmpty = columns > 2 && s.isVerticalBorder && s.isBorder && ! s.isBadLine && ! ( s.shown.pixels | s.next.pixels | s.fetched.pixels | s.pixel );

	// At 2 MHz every column is something else
	if ( isForC128 && isFast () && ! isEmpty )
		return 0;

	if ( isEmpty )
	{
		for ( auto i = 0u; i < columns; ++i )
			draw ( border );

		if ( ! s.isIdle )
		{
			s.column = uint8_t ( s.column + columns - 1 );
			s.vc = ( s.vc + columns - 1 ) & 0x3FF;
			s.graphics = readGraphics ();
			++s.column;
			s.vc = ( s.vc + 1 ) & 0x3FF;
		}
		else
		{
			s.graphics = idleByte;
		}

		s.shown = s.next = s.fetched;
		s.pixelFlipFlop = ( s.xScroll & 1 ) == 0;
		s.drawnColumn = 0;
	}
	else
	{
		for ( auto i = 0u; i < columns; ++i )
		{
			if ( s.isIdle )
			{
				s.graphics = idleByte;
			}
			else
			{
				s.graphics = readGraphics ();
				++s.column;
				s.vc = ( s.vc + 1 ) & 0x3FF;
			}

			const auto	cell = drawSettledGraphics ();

			loadGraphics ( cycle );
			draw ( s.isBorder ? border : cell.colors );

			if ( s.isBadLine )
			{
				s.matrix[ s.column ] = read ( ( layout & 0xF0u ) << 6 | s.vc );
				s.colors[ s.column ] = machine.getColorRam ().read ( s.vc );
				colorPages |= 1u << ( s.vc >> 8 );
			}
		}

		if ( recordedLine )
		{
			recordedLine->pages |= pages;
			recordedLine->colorPages |= uint8_t ( colorPages );
		}
	}

	if ( isForC128 && isFast () )
		s.graphics = machine.getFastCpuByte ( clockedTime + columns, EVENT_CLOCK_PHI1 ).value_or ( s.graphics );

	s.lastReadByte = s.graphics;
	s.lineCycle += columns;
	s.linePosition += columns * 8;

	return columns;
}
//-----------------------------------------------------------------------------

template unsigned Vic::drawColumns<false> ( unsigned ) noexcept;
template unsigned Vic::drawColumns<true> ( unsigned ) noexcept;
//-----------------------------------------------------------------------------

// Nothing else can happen in this line, whatever the VIC still has on its way is the border already
bool Vic::isOnlyBorder () const noexcept
{
	if ( ! s.isVerticalBorder || ! s.willBeVerticalBorder || ! s.isBorder || ! s.wasBorder || ! s.isIdle || s.isBadLine )
		return false;

	if ( s.spriteDma | s.spriteDisplay | s.spritesPending | s.spritesActive | s.shown.pixels | s.next.pixels | s.fetched.pixels | s.pixel )
		return false;

	// One that starts here is already on its way
	for ( auto i = size_t ( 0 ); i < numSprites; ++i )
		if ( s.sprites[ i ].mc != s.sprites[ i ].mcBase || ( ( s.regs[ 0x15 ] >> i & 1 ) && s.regs[ i * 2 + 1 ] == uint8_t ( s.line ) ) )
			return false;

	return true;
}
//-----------------------------------------------------------------------------

/**
* Whole lines in the closed upper and lower border, only at the start of a line
*
* @return how many cycles it has done, 0 = none because something else is going on
*/
unsigned Vic::drawBorderLines ( const unsigned maxCycles ) noexcept
{
	const auto	cyclesPerLine = timing->cyclesPerLine;

	if ( maxCycles < cyclesPerLine || s.cyclesUntilSettled || s.isLightpenPending || isBusTaken || ! isOnlyBorder () )
		return 0;

	const auto	color = s.colorTable[ borderColor ];
	const auto	pixels = color * allPixels;

	auto	numCycles = 0u;

	// The color may have changed in the line before, and a bit of that is still on its way
	auto	isOneColor = std::memcmp ( &s.cyclePixels, &pixels, 8 ) == 0 && std::memcmp ( s.linePixels.data (), &pixels, 8 ) == 0;

	do
	{
		if ( isOneColor )
		{
			fillLine ( color );
		}
		else
		{
			std::memcpy ( &s.linePixels[ 8 ], &s.cyclePixels, 8 );
			std::fill ( s.linePixels.begin () + 16, s.linePixels.end (), color );
			copyLine ();

			isOneColor = true;
		}

		lines[ s.line ].isValid = false;

		s.refreshCounter -= numRefreshs;
		s.vc = s.vcBase;

		s.lineCycle = 0;
		startLine ();
		checkLine ();

		s.lineCycle = lineStart;

		if ( s.isFrameStart )
			startFrame ();

		checkLine ();

		numCycles += cyclesPerLine;
	}
	while ( numCycles + cyclesPerLine <= maxCycles && isOnlyBorder () );

	//
	// What's left behind by all the cycles
	//
	s.cyclePixels.fill ( color );
	std::fill_n ( s.linePixels.begin (), 8, color );
	s.linePosition = 8;

	s.column = 0;
	s.graphics = readMemory ( ( s.regs[ 0x11 ] & 0x40 ) ? 0x39FF : 0x3FFF );
	s.shown = s.next = s.fetched;
	s.pixelFlipFlop = ( s.xScroll & 1 ) == 0;
	s.drawnColumn = 0;

	fetchIdleSprites ( 0xFF, clockedTime + numCycles );

	s.lastReadByte = fetchFirstHalfAt ( timing->cycles[ lineStart ], clockedTime + numCycles );
	s.oldControl = s.regs[ 0x11 ];

	return numCycles;
}
//-----------------------------------------------------------------------------

// The characters start with the 18th cycle, and the border next to them is 32 pixels wide
Vic::Area Vic::getVisibleArea () const noexcept
{
	return { 17 * 8 - 32, timing->visibleTop, 384, timing->visibleHeight };
}
//-----------------------------------------------------------------------------

}
