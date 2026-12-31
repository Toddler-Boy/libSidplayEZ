#pragma once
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

#include <array>
#include <cstdint>
#include <span>

#include "../../EventScheduler.h"
#include "../VideoChip.h"
#include "VicTiming.h"

namespace libUltra64::c64
{

class Machine;

/**
* The complete video chip, it draws 8 pixels in every cycle. A picture is made of color numbers, 0 to 15.
* For music without a picture there's FastVic
*
* It sleeps until it needs the bus or an interrupt, and catches up when the CPU changes something it can see.
* So in between, the registers and the memory are always the same, and many cycles can be drawn at once
*/
class Vic final : private Event, public VideoChip
{
public:
	Vic ( Machine& machine, EventScheduler& scheduler ) noexcept;

	void setModel ( Model model ) noexcept override;
	void reset () noexcept override;

	void setMemoryBank ( uint16_t address, bool isByDirection ) noexcept override;
	void memoryChanged () noexcept override					{	watchMemory ();	}
	[[ nodiscard ]] uint8_t getLastReadByte () noexcept override;

	void catchUp () noexcept override;
	void beforeWrite ( uint16_t address, uint8_t value ) noexcept override;

	void triggerLightpen () noexcept override;
	void clearLightpen () noexcept override;

	void poke ( uint16_t address, uint8_t value ) noexcept override;
	[[ nodiscard ]] uint8_t peek ( uint16_t address ) noexcept override;

	//
	// The last complete picture has everything the VIC does in a frame, 8 pixels for each cycle. The visible part is
	// what a TV shows
	//
	struct Area final
	{
		unsigned	x;
		unsigned	y;
		unsigned	width;
		unsigned	height;
	};

	[[ nodiscard ]] const uint8_t* getPicture () const noexcept		{	return pictures[ 1 - drawnPicture ].data ();	}
	[[ nodiscard ]] unsigned getPictureWidth () const noexcept		{	return timing->cyclesPerLine * 8;				}
	[[ nodiscard ]] unsigned getPictureHeight () const noexcept		{	return timing->numLines;						}
	[[ nodiscard ]] Area getVisibleArea () const noexcept;

	// Goes up with every new one
	[[ nodiscard ]] uint32_t getPictureNumber () const noexcept		{	return pictureNumber;	}

	// Where the beam is
	[[ nodiscard ]] unsigned getLine () const noexcept							{	return s.line;		}
	[[ nodiscard ]] unsigned getLineCycle () const noexcept						{	return s.lineCycle;	}

private:
	static constexpr auto	numSprites = 8;
	static constexpr auto	numColumns = 40;

	// Bad lines are only possible in between
	static constexpr auto	firstDmaLine = 0x30u;
	static constexpr auto	lastDmaLine = 0xF7u;

	enum InterruptFlag : uint8_t
	{
		rasterInterrupt = 1,
		spriteBackgroundInterrupt = 2,
		spriteSpriteInterrupt = 4,
		lightpenInterrupt = 8,
	};

	struct Sprite final
	{
		uint32_t	data = 0;		// 3 bytes
		uint8_t		mc = 0;			// counts its 63 bytes
		uint8_t		mcBase = 0;		// where the line starts
		uint8_t		pointer = 0;
		bool		expansionFlipFlop = false;
		uint16_t	x = 0;
	};

	// What a character or 8 pixels of a bitmap are made of, on its way to the screen
	struct Graphics final
	{
		uint8_t	pixels = 0;
		uint8_t	matrix = 0;
		uint8_t	color = 0;
	};

	// To one of the registers from $D020 on, 0 = none
	struct ColorWrite final
	{
		uint8_t	reg = 0;
		uint8_t	value = 0;
	};

	// All the VIC knows, a copy of it is a complete save-state
	struct State final
	{
		std::array<uint8_t, 0x40>	regs = {};

		unsigned	lineCycle = 0;
		unsigned	line = 0;
		bool		isFrameStart = false;

		uint16_t	memoryBank = 0;
		uint16_t	nextMemoryBank = 0;
		uint8_t		lastReadByte = 0;		// in the first half of the cycle
		uint8_t		lastRegisterByte = 0xFF;	// what went through a register in the second one
		uint8_t		refreshCounter = 0;

		// Interrupts
		uint8_t		interruptFlags = 0;
		bool		wasRasterLine = false;

		// The video matrix
		std::array<uint8_t, numColumns>	matrix = {};
		std::array<uint8_t, numColumns>	colors = {};
		uint8_t		graphics = 0;
		uint16_t	vc = 0;					// the character that gets drawn, 0 to 999
		uint16_t	vcBase = 0;
		uint8_t		column = 0;
		uint8_t		rc = 0;					// the line in the character
		bool		areBadLinesEnabled = false;
		bool		isBadLine = false;
		bool		isIdle = false;
		uint8_t		oldControl = 0;			// $D011 one cycle ago
		uint8_t		cyclesUntilBus = 0;		// the CPU gets three more after BA went low

		// Borders
		bool		isVerticalBorder = true;
		bool		willBeVerticalBorder = true;
		bool		isBorder = true;

		// Sprites
		std::array<Sprite, numSprites>	sprites;
		uint8_t		spriteDma = 0;
		uint8_t		spriteDisplay = 0;
		uint8_t		spriteSpriteCollisions = 0;
		uint8_t		spriteBackgroundCollisions = 0;
		uint8_t		readCollisions = 0;		// the register that gets cleared after it was read, 0 = none

		// Light pen
		bool		isLightpenLow = false;
		bool		isLightpenTriggered = false;
		bool		isLightpenPending = false;
		uint8_t		lightpenX = 0;
		uint8_t		lightpenY = 0;

		//
		// The drawing part, always one cycle behind
		//
		Graphics	fetched;
		Graphics	next;
		Graphics	shown;
		uint8_t		drawnColumn = 0;
		uint8_t		xScroll = 0;
		uint8_t		videoMode = 0;			// extended color and bitmap from $D011
		uint8_t		multicolorMode = 0;		// from $D016
		uint8_t		oldMulticolorMode = 0;
		uint8_t		pixel = 0;
		bool		pixelFlipFlop = false;

		std::array<uint16_t, numSprites>	spriteX = {};
		std::array<uint32_t, numSprites>	spriteShift = {};
		std::array<uint8_t, numSprites>		spritePixel = {};
		uint8_t		spritePriority = 0;
		uint8_t		spriteMulticolor = 0;
		uint8_t		spriteExpansion = 0;
		uint8_t		spritesPending = 0;
		uint8_t		spritesActive = 0;
		uint8_t		spritesHalted = 0;
		uint8_t		spriteExpansionFlipFlops = 0;
		uint8_t		spritePixelFlipFlops = 0;

		bool		wasBorder = false;

		// Numbers of the registers with the colors, or colors already
		std::array<uint8_t, 8>		cyclePixels = {};
		std::array<uint8_t, 0x2F>	colorTable = {};
		ColorWrite	colorWrite;
		ColorWrite	oldColorWrite;

		std::array<uint8_t, 65 * 8>	linePixels = {};
		unsigned	linePosition = 0;

		// A write to a register takes this long to get everywhere
		uint8_t		cyclesUntilSettled = 2;
	};

	// The colors of a character's four kinds of pixels are a sum of products, one byte for each kind
	struct Palette final
	{
		uint32_t	fixed = 0;
		uint32_t	matrixLow = 0;
		uint32_t	matrixHigh = 0;
		uint32_t	color = 0;
		uint32_t	background = 0;
		uint8_t		colorMask = 0;

		std::array<uint8_t, 4>	backgrounds = {};	// the character selects one of them
	};

	// 8 pixels, the first one is in the lowest byte. Their kinds are 0 to 3, from 2 on it's foreground
	struct Cell final
	{
		uint64_t	colors;
		uint64_t	kinds;
	};

	State	s;

	const VicTiming*	timing = nullptr;
	EventScheduler&		eventScheduler;
	Machine&			machine;

	// The last cycle that was clocked
	event_clock_t	clockedTime = 0;

	bool	isInterruptActive = false;
	bool	isBusTaken = false;
	bool	hasSprite0Started = false;	// in this cycle

	// Where these start in a line
	unsigned	matrixBusStart = 0;
	unsigned	matrixBusEnd = 0;
	unsigned	spriteDmaStart = 0;

	Palette		palette;

	std::array<std::array<uint8_t, 65 * 8 * 312>, 2>	pictures = {};
	unsigned	drawnPicture = 0;
	uint32_t	pictureNumber = 0;

	void event () noexcept override;
	void clockUntil ( event_clock_t time ) noexcept;
	void clock () noexcept;

	[[ nodiscard ]] unsigned getQuietCycles () const noexcept;
	void wakeUp () noexcept;
	void settle () noexcept;

	void setInterrupt ( InterruptFlag flag ) noexcept;
	void updateInterrupts () noexcept;
	void latchLightpen ( bool isFrameStart ) noexcept;

	void startLine () noexcept;
	void startFrame () noexcept;
	void checkRaster () noexcept;
	void checkVerticalBorder () noexcept;
	void checkSideBorders ( const VicCycle& cycle ) noexcept;
	void clockSprites ( const VicCycle& cycle ) noexcept;
	void updateBadLine () noexcept;
	void clockGraphics ( const VicCycle& cycle ) noexcept;
	void clockBus ( const VicCycle& cycle ) noexcept;
	void crunchSprites ( uint8_t expansion ) noexcept;

	// Memory
	// The first and the third bank have the character ROM at $1000
	[[ nodiscard ]] static bool isCharacterRom ( const uint16_t address, const uint16_t bank ) noexcept	{	return ( ( address | bank ) & 0x7000 ) == 0x1000;	}
	void watch ( uint16_t bank, uint64_t pages ) noexcept;
	void watchMemory () noexcept;
	[[ nodiscard ]] uint8_t readMemory ( uint16_t address ) const noexcept		{	return readMemory ( address, s.memoryBank );	}
	[[ nodiscard ]] uint8_t readMemory ( uint16_t address, uint16_t bank ) const noexcept;
	[[ nodiscard ]] uint16_t getGraphicsAddress ( uint8_t control ) const noexcept;
	[[ nodiscard ]] uint8_t fetchFirstHalf ( const VicCycle& cycle ) noexcept;
	[[ nodiscard ]] uint8_t fetchGraphicsByte () noexcept;
	[[ nodiscard ]] uint8_t fetchSpriteByte ( Sprite& sprite ) noexcept;
	void fetchSpritesSecondHalf ( const VicCycle& cycle ) noexcept;
	void fetchMatrixAndColor () noexcept;

	// Drawing
	struct Pixels final
	{
		std::array<uint8_t, 8>	colors;
		std::array<bool, 8>		areForeground;
	};

	void draw ( const VicCycle& cycle ) noexcept;
	void drawGraphics ( const VicCycle& cycle, Pixels& pixels ) noexcept;
	void drawGraphicsPixel ( int position, Pixels& pixels ) noexcept;
	void loadGraphics ( const VicCycle& cycle ) noexcept;
	void drawSprites ( const VicCycle& cycle, Pixels& pixels ) noexcept;
	void drawSpritesPixel ( int position, Pixels& pixels ) noexcept;
	void startSprites ( unsigned x ) noexcept;
	void drawBorder ( Pixels& pixels ) noexcept;
	void drawColors ( const Pixels& pixels ) noexcept;
	void copyLine () noexcept;

	// The fast way, when everything is settled. The result is the same
	void updatePalette () noexcept;
	[[ nodiscard ]] bool isMulticolor ( const Graphics& graphics ) const noexcept;
	[[ nodiscard ]] Cell getCell ( const Graphics& graphics, uint64_t kinds ) const noexcept;
	[[ nodiscard ]] Cell drawSettledGraphics () noexcept;
	[[ nodiscard ]] bool canSpriteStart ( unsigned x ) const noexcept;
	void drawSettledSprites ( const VicCycle& cycle, Cell& cell ) noexcept;
	void drawSettledBorder ( Cell& cell ) noexcept;
	void drawSettled ( const VicCycle& cycle ) noexcept;
	[[ nodiscard ]] unsigned drawColumns ( unsigned maxColumns ) noexcept;
};
//-----------------------------------------------------------------------------

}
