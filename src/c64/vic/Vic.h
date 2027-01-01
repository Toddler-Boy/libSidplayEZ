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
#include "../Mmu.h"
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
* So in between, the registers and the memory are always the same, and many cycles can be drawn at once. Lines that look
* like in the last frame aren't drawn at all
*/
class Vic final : private Event, public VideoChip
{
public:
	Vic ( Machine& machine, EventScheduler& scheduler ) noexcept;

	void setModel ( Model model ) noexcept override;
	void reset () noexcept override;

	void setMemoryBank ( uint16_t address, bool isByDirection ) noexcept override;
	void memoryChanged () noexcept override;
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

	// The upper border ends and the lower one starts with these, for 25 and 24 rows
	static constexpr auto	openLine25 = 0x33u;
	static constexpr auto	openLine24 = 0x37u;
	static constexpr auto	closeLine25 = 0xFBu;
	static constexpr auto	closeLine24 = 0xF7u;

	// In every line
	static constexpr auto	numRefreshs = 5;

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

		// A C128's CPU at 2 MHz
		bool		followsCpu = false;		// any of this matters in the next cycle
		bool		wasFast = false;		// in the last cycle
		bool		isMatrixFromCpu = false;	// the character comes at the end of the cycle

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

	/**
	* All a line depends on when it starts, apart from the memory. What makes no difference to it stays 0, a sprite that
	* isn't on this line for example. It gets compared byte by byte, so there can't be any gaps
	*/
	struct LineStart final
	{
		// Only of the sprites on this line
		std::array<uint32_t, numSprites>	spriteShift = {};
		std::array<uint32_t, numSprites>	spriteData = {};
		std::array<uint16_t, numSprites>	spriteX = {};
		std::array<uint8_t, numSprites>		spriteColors = {};
		std::array<uint8_t, numSprites>		spritePixel = {};
		std::array<uint8_t, numSprites>		spritePointer = {};
		std::array<uint8_t, numSprites>		mc = {};
		std::array<uint8_t, numSprites>		mcBase = {};
		uint8_t		expansionFlipFlops = 0;
		uint8_t		expandedY = 0;
		uint8_t		expandedX = 0;
		uint8_t		multicolor = 0;
		uint8_t		priority = 0;
		uint8_t		spriteDma = 0;
		uint8_t		spriteDisplay = 0;
		uint8_t		spritesStarting = 0;
		uint8_t		spritesPending = 0;
		uint8_t		spritesActive = 0;
		uint8_t		spritesHalted = 0;
		uint8_t		spriteExpansionFlipFlops = 0;
		uint8_t		spritePixelFlipFlops = 0;
		uint8_t		spriteSpriteCollisions = 0;
		uint8_t		spriteBackgroundCollisions = 0;

		// Registers
		uint8_t		control = 0;
		uint8_t		control2 = 0;
		uint8_t		layout = 0;
		std::array<uint8_t, 7>	registerColors = {};
		bool		isRasterLineNext = false;

		uint16_t	memoryBank = 0;
		uint16_t	vcBase = 0;
		uint8_t		rc = 0;
		uint8_t		cyclesUntilBus = 0;
		bool		isBusTaken = false;
		bool		areBadLinesEnabled = false;
		bool		isBadLine = false;
		bool		isIdle = false;
		bool		isVerticalBorder = false;
		bool		willBeVerticalBorder = false;
		bool		isBorder = false;
		bool		wasBorder = false;

		Graphics	fetched;
		Graphics	next;
		Graphics	shown;
		uint8_t		xScroll = 0;
		uint8_t		pixel = 0;
		bool		pixelFlipFlop = false;

		std::array<uint8_t, numColumns>	matrix = {};
		std::array<uint8_t, numColumns>	colors = {};

		// The line's first 8 pixels are drawn already, and the next ones are on their way
		std::array<uint8_t, 8>	firstPixels = {};
		std::array<uint8_t, 8>	cyclePixels = {};

		[[ nodiscard ]] uint8_t getSprites () const noexcept	{	return spriteDma | spriteDisplay | spritesStarting | spritesPending | spritesActive;	}
	};

	// What others notice in a cycle of a line: bits 0 to 3 are an InterruptFlag, the others are the bus
	struct Signal final
	{
		static constexpr uint8_t	takesBus = 0x10;
		static constexpr uint8_t	returnsBus = 0x20;
		static constexpr uint8_t	isLate = 0x40;

		uint8_t	cycle = 0;		// from the line's start
		uint8_t	flags = 0;
	};

	/**
	* A line of the last frame. If it starts the same way again and nobody has written to the pages it was made of, it
	* looks the same and sends the same signals. It ends the way the next one starts
	*/
	struct KeptLine final
	{
		LineStart		start;
		event_clock_t	time = 0;			// when it started
		uint64_t		pages = 0;			// one bit for each in the memory bank
		uint8_t			colorPages = 0;		// the same for the color RAM

		static constexpr auto	maxSignals = 12;
		std::array<Signal, maxSignals>	signals;
		uint8_t			numSignals = 0;

		uint8_t			spriteSpriteCollisions = 0;		// at its end
		uint8_t			spriteBackgroundCollisions = 0;

		bool	isValid = false;
		bool	isInBothPictures = false;
	};

	State	s;

	const VicTiming*	timing = nullptr;
	EventScheduler&		eventScheduler;
	Machine&			machine;

	// The last cycle that was clocked
	event_clock_t	clockedTime = 0;

	// Behind the closed border it doesn't matter what's in the memory
	event_clock_t	blindUntil = 0;

	bool	isInterruptActive = false;
	bool	isBusTaken = false;
	bool	hasSprite0Started = false;	// in this cycle

	// Where these start in a line
	unsigned	refreshStart = 0;
	unsigned	matrixBusStart = 0;
	unsigned	matrixBusEnd = 0;
	unsigned	spriteDmaStart = 0;

	// From this one on a sprite can be drawn in the line it starts in
	unsigned	spriteDisplayX = 0;

	std::array<unsigned, numSprites>	spriteFetchStart = {};

	Palette		palette;

	static constexpr auto	maxLines = 312;

	std::array<std::array<uint8_t, 65 * 8 * maxLines>, 2>	pictures = {};
	unsigned	drawnPicture = 0;

	// Rows that are completely in one color have it here, all others mixedColors
	static constexpr auto	mixedColors = uint8_t ( 0xFF );
	std::array<std::array<uint8_t, maxLines>, 2>	rowColors;
	uint32_t	pictureNumber = 0;

	// Lines start and end in this cycle here, then the one before is complete and a new frame has started
	static constexpr auto	lineStart = 1u;

	std::array<KeptLine, maxLines>	lines;
	KeptLine*	recordedLine = nullptr;		// gets drawn right now, nullptr = something has changed in the middle of it

	// The beam is somewhere in a line that looks like in the last frame, but everything here is still at its start
	bool		isKeepingLine = false;
	unsigned	nextSignal = 0;

	// From the start of a line to the present, where all signals are out already
	bool		isDrawingAgain = false;

	// The pages it can see since the frame has started, and the time of the last write to each of all pages
	Mmu::PageSet	usedPages = {};
	std::array<event_clock_t, 0x100>	pageWrites = {};

	void event () noexcept override;
	void catchUpLines () noexcept;
	void clockUntil ( event_clock_t time, bool canWaitInLine ) noexcept;

	// There are two of everything that's in the loops, only the one for the C128 knows about 2 MHz
	template <bool isForC128>
	void clockLines ( event_clock_t time, bool canWaitInLine ) noexcept;
	template <bool isForC128>
	void clockSome ( unsigned maxCycles ) noexcept;
	template <bool followsCpu>
	void clock () noexcept;

	[[ nodiscard ]] unsigned getQuietCycles () const noexcept;

	// All lines an enabled sprite starts in. They only compare 8 bits, so there can be two for each
	template <typename Function>
	void forSpriteLines ( Function&& function ) const noexcept
	{
		for ( auto i = size_t ( 0 ); i < numSprites; ++i )
			if ( s.regs[ 0x15 ] >> i & 1 )
				for ( auto line = unsigned ( s.regs[ i * 2 + 1 ] ); line < timing->numLines; line += 0x100 )
					function ( line );
	}

	// Where the beam is in this moment, without catching up
	struct Beam final
	{
		unsigned	line;
		unsigned	cycle;
	};

	[[ nodiscard ]] Beam getBeam () const noexcept;
	[[ nodiscard ]] bool hasNoEffect ( size_t reg, uint8_t value ) const noexcept;

	static constexpr auto	speedRegister = 0x30u;

	/**
	* At 2 MHz the CPU also has the bus in the first half of a cycle. The VIC goes on as always, but doesn't get anything
	* from the memory, it reads what the CPU does. Then no line is like any other
	*/
	[[ nodiscard ]] bool isFast () const noexcept	{	return ( s.regs[ speedRegister ] & 1 ) != 0;	}
	void pokeForC128 ( size_t reg, uint8_t value ) noexcept;
	void fetchFromCpu ( const VicCycle& cycle, uint8_t data ) noexcept;
	void fetchMatrixFromCpu () noexcept;

	/**
	* What the CPU sends through a register in a cycle in which a sprite reads. Without the bus the sprite gets that
	* instead of its data. One for each cycle of a line, the VIC takes it when it gets there
	*/
	struct RegisterByte final
	{
		event_clock_t	time = -1;
		uint8_t			value = 0xFF;
	};

	std::array<RegisterByte, 65>	registerBytes;

	void keepRegisterByte ( unsigned cycle, uint8_t value ) noexcept;
	[[ nodiscard ]] uint8_t getRegisterByte ( unsigned cycle, event_clock_t time ) const noexcept	{	return registerBytes[ cycle ].time == time ? registerBytes[ cycle ].value : uint8_t ( 0xFF );	}
	void wakeUp () noexcept;
	void unsettle () noexcept;
	void settle () noexcept;

	// Lines that look like in the last frame
	[[ nodiscard ]] uint8_t getStartingSprites () const noexcept;
	[[ nodiscard ]] LineStart getLineStart () const noexcept;
	[[ nodiscard ]] bool canKeepLine () noexcept;
	void recordLine () noexcept;
	[[ nodiscard ]] bool showsIdleData ( const LineStart& start ) const noexcept;
	[[ nodiscard ]] bool isMemoryUnchanged ( const KeptLine& line ) const noexcept;
	[[ nodiscard ]] static bool dependsOn ( const KeptLine& line, uint16_t address ) noexcept;
	void recordSignal ( uint8_t flags ) noexcept;
	void sendSignals ( unsigned cycles ) noexcept;
	[[ nodiscard ]] unsigned getCyclesToSignal ( unsigned cycle ) const noexcept;
	template <bool isForC128>
	void drawLineAgain ( event_clock_t time ) noexcept;
	void keepPixels ( KeptLine& line ) noexcept;
	void keepLine () noexcept;
	void keepSprites ( const KeptLine& line, const LineStart& end ) noexcept;
	void fetchIdleSprites ( uint8_t sprites, event_clock_t time ) noexcept;

	void setInterrupt ( InterruptFlag flag ) noexcept;
	void updateInterrupts () noexcept;
	void latchLightpen ( bool isFrameStart ) noexcept;

	void startLine () noexcept;
	void startFrame () noexcept;
	void checkLine () noexcept;
	[[ nodiscard ]] unsigned getRasterLine () const noexcept	{	return s.regs[ 0x12 ] | ( s.regs[ 0x11 ] & 0x80u ) << 1;	}
	void checkRaster () noexcept;
	void checkVerticalBorder () noexcept;
	void checkSideBorders ( const VicCycle& cycle ) noexcept;
	void clockSprites ( const VicCycle& cycle ) noexcept;
	void updateBadLine () noexcept;
	void clockGraphics ( const VicCycle& cycle ) noexcept;
	template <bool followsCpu>
	void clockBus ( const VicCycle& cycle ) noexcept;
	void crunchSprites ( uint8_t expansion ) noexcept;

	// Memory
	// The first and the third bank have the character ROM at $1000
	[[ nodiscard ]] static bool isCharacterRom ( const uint16_t address, const uint16_t bank ) noexcept	{	return ( ( address | bank ) & 0x7000 ) == 0x1000;	}
	void watch ( uint16_t bank, uint64_t pages ) noexcept;
	void watchMemory () noexcept;
	[[ nodiscard ]] static bool isColorRam ( const uint16_t address ) noexcept		{	return ( address & 0xFC00 ) == 0xD800;	}
	[[ nodiscard ]] bool isInUse ( uint16_t address ) const noexcept;
	void forgetPage ( uint16_t address ) noexcept;
	[[ nodiscard ]] event_clock_t findBlindEnd () const noexcept;
	[[ nodiscard ]] uint8_t readMemory ( uint16_t address ) const noexcept		{	return readMemory ( address, s.memoryBank );	}
	[[ nodiscard ]] uint8_t readMemory ( uint16_t address, uint16_t bank ) const noexcept;

	// For something that can get on the screen, the line depends on it
	[[ nodiscard ]] uint8_t readForLine ( uint16_t address ) noexcept;
	[[ nodiscard ]] uint16_t getGraphicsAddress ( uint8_t control ) const noexcept;
	[[ nodiscard ]] uint8_t fetchFirstHalf ( const VicCycle& cycle ) noexcept;

	// From a fast CPU if that had the bus at this time
	[[ nodiscard ]] uint8_t fetchFirstHalfAt ( const VicCycle& cycle, event_clock_t time ) noexcept;
	[[ nodiscard ]] uint8_t fetchGraphicsByte () noexcept;
	void goToNextColumn () noexcept;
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
	void fillLine ( uint8_t color ) noexcept;
	[[ nodiscard ]] unsigned getRow () const noexcept	{	return ( s.line + timing->numLines - timing->firstLine ) % timing->numLines;	}
	void finishRow ( unsigned row ) noexcept;

	// The fast way, when everything is settled. The result is the same
	void updatePalette () noexcept;
	[[ nodiscard ]] bool isMulticolor ( const Graphics& graphics ) const noexcept;
	[[ nodiscard ]] Cell getCell ( const Graphics& graphics, uint64_t kinds ) const noexcept;
	[[ nodiscard ]] Cell drawSettledGraphics () noexcept;
	[[ nodiscard ]] uint8_t getSpritesAt ( unsigned x ) const noexcept;
	[[ nodiscard ]] uint8_t getSpritesToStart ( unsigned x ) const noexcept;
	[[ nodiscard ]] bool canDrawSpriteCells () const noexcept;
	[[ nodiscard ]] uint64_t shiftSprite ( size_t index, unsigned first ) noexcept;
	void drawSpriteCell ( unsigned x, uint8_t starting, Cell& cell ) noexcept;
	void loadHiddenSprite ( const VicCycle& cycle ) noexcept;
	void drawSettledSprites ( const VicCycle& cycle, Cell& cell ) noexcept;
	void drawSettledBorder ( Cell& cell ) noexcept;
	void drawSettled ( const VicCycle& cycle ) noexcept;
	template <typename DrawColumn>
	[[ nodiscard ]] unsigned drawColumnsWithSprites ( unsigned x, unsigned maxColumns, DrawColumn&& drawColumn ) noexcept;
	template <bool isForC128>
	[[ nodiscard ]] unsigned drawColumns ( unsigned maxColumns ) noexcept;
	[[ nodiscard ]] bool isOnlyBorder () const noexcept;
	[[ nodiscard ]] unsigned drawBorderLines ( unsigned maxCycles ) noexcept;
};
//-----------------------------------------------------------------------------

}
