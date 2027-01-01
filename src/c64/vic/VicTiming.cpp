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

#include "VicTiming.h"

namespace libUltra64::c64
{

// 63 cycles
static constexpr VicCycle	palCycles[] =
{
	{ 0x190, fetchSpritePointer,     3, 0x18, 0 },
	{ 0x198, fetchSpriteData,        3, 0x38, 0 },
	{ 0x1A0, fetchSpritePointer,     4, 0x30, 0 },
	{ 0x1A8, fetchSpriteData,        4, 0x70, 0 },
	{ 0x1B0, fetchSpritePointer,     5, 0x60, 0 },
	{ 0x1B8, fetchSpriteData,        5, 0xE0, 0 },
	{ 0x1C0, fetchSpritePointer,     6, 0xC0, 0 },
	{ 0x1C8, fetchSpriteData,        6, 0xC0, 0 },
	{ 0x1D0, fetchSpritePointer,     7, 0x80, 0 },
	{ 0x1D8, fetchSpriteData,        7, 0x80, 0 },	// 10
	{ 0x1E0, fetchRefresh,           0, 0x00, 0 },
	{ 0x1E8, fetchRefresh,           0, 0x00, matrixBus },
	{ 0x1F0, fetchRefresh,           0, 0x00, matrixBus },
	{ 0x000, fetchRefresh,           0, 0x00, matrixBus | startRow },
	{ 0x008, fetchRefresh,           0, 0x00, matrixBus | matrixFetch | spriteCrunch },
	{ 0x010, fetchGraphics,          0, 0x00, matrixBus | matrixFetch | spriteEnd },
	{ 0x018, fetchGraphics,          0, 0x00, matrixBus | matrixFetch | openBorder40 },
	{ 0x020, fetchGraphics,          0, 0x00, matrixBus | matrixFetch | openBorder38 },
	{ 0x028, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x030, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },	// 20
	{ 0x038, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x040, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x048, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x050, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x058, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x060, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x068, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x070, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x078, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x080, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },	// 30
	{ 0x088, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x090, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x098, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0A0, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0A8, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0B0, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0B8, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0C0, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0C8, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0D0, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },	// 40
	{ 0x0D8, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0E0, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0E8, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0F0, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0F8, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x100, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x108, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x110, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x118, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x120, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },	// 50
	{ 0x128, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x130, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x138, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x140, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x148, fetchGraphics,          0, 0x01, spriteDma },
	{ 0x150, fetchIdle,              0, 0x01, spriteDma | closeBorder38 | spriteExpansion },
	{ 0x158, fetchIdle,              0, 0x03, closeBorder40 },
	{ 0x160, fetchSpritePointer,     0, 0x03, spriteDisplay | endRow },
	{ 0x168, fetchSpriteData,        0, 0x07, 0 },
	{ 0x170, fetchSpritePointer,     1, 0x06, 0 },	// 60
	{ 0x178, fetchSpriteData,        1, 0x0E, 0 },
	{ 0x180, fetchSpritePointer,     2, 0x0C, 0 },
	{ 0x188, fetchSpriteData,        2, 0x1C, 0 },
};
//-----------------------------------------------------------------------------

// 65 cycles, for NTSC, PAL-N and PAL-M
static constexpr VicCycle	ntscCycles[] =
{
	{ 0x198, fetchSpriteData,        3, 0x38, 0 },
	{ 0x1A0, fetchSpritePointer,     4, 0x30, 0 },
	{ 0x1A8, fetchSpriteData,        4, 0x70, 0 },
	{ 0x1B0, fetchSpritePointer,     5, 0x60, 0 },
	{ 0x1B8, fetchSpriteData,        5, 0xE0, 0 },
	{ 0x1C0, fetchSpritePointer,     6, 0xC0, 0 },
	{ 0x1C8, fetchSpriteData,        6, 0xC0, 0 },
	{ 0x1D0, fetchSpritePointer,     7, 0x80, 0 },
	{ 0x1D8, fetchSpriteData,        7, 0x80, 0 },
	{ 0x1E0, fetchIdle,              0, 0x00, 0 },	// 10
	{ 0x1E8, fetchRefresh,           0, 0x00, 0 },
	{ 0x1F0, fetchRefresh,           0, 0x00, matrixBus },
	{ 0x1F8, fetchRefresh,           0, 0x00, matrixBus },
	{ 0x000, fetchRefresh,           0, 0x00, matrixBus | startRow },
	{ 0x008, fetchRefresh,           0, 0x00, matrixBus | matrixFetch | spriteCrunch },
	{ 0x010, fetchGraphics,          0, 0x00, matrixBus | matrixFetch | spriteEnd },
	{ 0x018, fetchGraphics,          0, 0x00, matrixBus | matrixFetch | openBorder40 },
	{ 0x020, fetchGraphics,          0, 0x00, matrixBus | matrixFetch | openBorder38 },
	{ 0x028, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x030, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },	// 20
	{ 0x038, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x040, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x048, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x050, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x058, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x060, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x068, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x070, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x078, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x080, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },	// 30
	{ 0x088, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x090, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x098, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0A0, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0A8, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0B0, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0B8, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0C0, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0C8, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0D0, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },	// 40
	{ 0x0D8, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0E0, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0E8, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0F0, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0F8, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x100, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x108, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x110, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x118, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x120, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },	// 50
	{ 0x128, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x130, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x138, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x140, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x148, fetchGraphics,          0, 0x00, 0 },
	{ 0x150, fetchIdle,              0, 0x01, spriteDma | closeBorder38 | spriteExpansion },
	{ 0x158, fetchIdle,              0, 0x01, spriteDma | closeBorder40 },
	{ 0x160, fetchIdle,              0, 0x03, endRow },
	{ 0x168, fetchSpritePointer,     0, 0x03, spriteDisplay },
	{ 0x170, fetchSpriteData,        0, 0x07, 0 },	// 60
	{ 0x178, fetchSpritePointer,     1, 0x06, 0 },
	{ 0x180, fetchSpriteData,        1, 0x0E, 0 },
	{ 0x180, fetchSpritePointer,     2, 0x0C, 0 },
	{ 0x188, fetchSpriteData,        2, 0x1C, 0 },
	{ 0x190, fetchSpritePointer,     3, 0x18, 0 },
};
//-----------------------------------------------------------------------------

// 64 cycles
static constexpr VicCycle	oldNtscCycles[] =
{
	{ 0x198, fetchSpritePointer,     3, 0x18, 0 },
	{ 0x1A0, fetchSpriteData,        3, 0x38, 0 },
	{ 0x1A8, fetchSpritePointer,     4, 0x30, 0 },
	{ 0x1B0, fetchSpriteData,        4, 0x70, 0 },
	{ 0x1B8, fetchSpritePointer,     5, 0x60, 0 },
	{ 0x1C0, fetchSpriteData,        5, 0xE0, 0 },
	{ 0x1C8, fetchSpritePointer,     6, 0xC0, 0 },
	{ 0x1D0, fetchSpriteData,        6, 0xC0, 0 },
	{ 0x1D8, fetchSpritePointer,     7, 0x80, 0 },
	{ 0x1E0, fetchSpriteData,        7, 0x80, 0 },	// 10
	{ 0x1E8, fetchRefresh,           0, 0x00, 0 },
	{ 0x1F0, fetchRefresh,           0, 0x00, matrixBus },
	{ 0x1F8, fetchRefresh,           0, 0x00, matrixBus },
	{ 0x000, fetchRefresh,           0, 0x00, matrixBus | startRow },
	{ 0x008, fetchRefresh,           0, 0x00, matrixBus | matrixFetch | spriteCrunch },
	{ 0x010, fetchGraphics,          0, 0x00, matrixBus | matrixFetch | spriteEnd },
	{ 0x018, fetchGraphics,          0, 0x00, matrixBus | matrixFetch | openBorder40 },
	{ 0x020, fetchGraphics,          0, 0x00, matrixBus | matrixFetch | openBorder38 },
	{ 0x028, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x030, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },	// 20
	{ 0x038, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x040, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x048, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x050, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x058, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x060, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x068, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x070, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x078, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x080, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },	// 30
	{ 0x088, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x090, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x098, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0A0, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0A8, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0B0, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0B8, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0C0, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0C8, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0D0, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },	// 40
	{ 0x0D8, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0E0, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0E8, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0F0, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x0F8, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x100, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x108, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x110, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x118, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x120, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },	// 50
	{ 0x128, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x130, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x138, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x140, fetchGraphics,          0, 0x00, matrixBus | matrixFetch },
	{ 0x148, fetchGraphics,          0, 0x00, 0 },
	{ 0x150, fetchIdle,              0, 0x01, spriteDma | closeBorder38 | spriteExpansion },
	{ 0x158, fetchIdle,              0, 0x01, spriteDma | closeBorder40 },
	{ 0x160, fetchIdle,              0, 0x03, spriteDisplay | endRow },
	{ 0x168, fetchSpritePointer,     0, 0x03, 0 },
	{ 0x170, fetchSpriteData,        0, 0x07, 0 },	// 60
	{ 0x178, fetchSpritePointer,     1, 0x06, 0 },
	{ 0x180, fetchSpriteData,        1, 0x0E, 0 },
	{ 0x188, fetchSpritePointer,     2, 0x0C, 0 },
	{ 0x190, fetchSpriteData,        2, 0x1C, 0 },
};
//-----------------------------------------------------------------------------

const VicTiming& getVicTiming ( const VideoChip::Model model ) noexcept
{
	// In the order of VideoChip::Model
	static constexpr VicTiming	timings[] =
	{
		{ oldNtscCycles, 64, 262, 20, 8, 247, true, true, false },		// 6567R56A
		{ ntscCycles, 65, 263, 20, 8, 247, true, false, false },		// 6567R8
		{ palCycles, 63, 312, 0, 16, 272, true, false, false },			// 6569
		{ ntscCycles, 65, 312, 0, 16, 272, true, false, false },		// 6572
		{ ntscCycles, 65, 263, 20, 8, 247, true, false, false },		// 6573
		{ palCycles, 63, 312, 0, 16, 272, true, true, false },			// 6569R1
		{ ntscCycles, 65, 263, 20, 8, 247, false, false, false },		// 8562
		{ palCycles, 63, 312, 0, 16, 272, false, false, false },		// 8565
		{ ntscCycles, 65, 263, 20, 8, 247, false, false, true },		// 8564
		{ palCycles, 63, 312, 0, 16, 272, false, false, true },			// 8566
	};

	return timings[ size_t ( model ) ];
}
//-----------------------------------------------------------------------------

}
