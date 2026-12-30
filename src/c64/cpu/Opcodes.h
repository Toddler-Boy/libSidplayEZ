#pragma once
/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2013 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2000 Simon White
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

namespace libUltraSID::c64
{

/**
* The suffixes: n = no operand, b = byte, w = address, r = relative, i = indirect, z = zero page, zx zy = with
* an index, a = absolute, ax ay = with an index, ix = ( zp,X ), iy = ( zp ),Y
*
* What's not here halts the CPU: 02 12 22 32 42 52 62 72 92 B2 D2 F2
*/
enum Opcode : uint8_t
{
	BRKn = 0x00,	BPLr = 0x10,	JSRw = 0x20,	BMIr = 0x30,	RTIn = 0x40,	BVCr = 0x50,	RTSn = 0x60,	BVSr = 0x70,
	NOPb = 0x80,	BCCr = 0x90,	LDYb = 0xA0,	BCSr = 0xB0,	CPYb = 0xC0,	BNEr = 0xD0,	CPXb = 0xE0,	BEQr = 0xF0,

	ORAix = 0x01,	ORAiy = 0x11,	ANDix = 0x21,	ANDiy = 0x31,	EORix = 0x41,	EORiy = 0x51,	ADCix = 0x61,	ADCiy = 0x71,
	STAix = 0x81,	STAiy = 0x91,	LDAix = 0xA1,	LDAiy = 0xB1,	CMPix = 0xC1,	CMPiy = 0xD1,	SBCix = 0xE1,	SBCiy = 0xF1,

	LDXb = 0xA2,

	SLOix = 0x03,	SLOiy = 0x13,	RLAix = 0x23,	RLAiy = 0x33,	SREix = 0x43,	SREiy = 0x53,	RRAix = 0x63,	RRAiy = 0x73,
	SAXix = 0x83,	SHAiy = 0x93,	LAXix = 0xA3,	LAXiy = 0xB3,	DCPix = 0xC3,	DCPiy = 0xD3,	ISBix = 0xE3,	ISBiy = 0xF3,

	NOPz = 0x04,	NOPzx = 0x14,	BITz = 0x24,
	STYz = 0x84,	STYzx = 0x94,	LDYz = 0xA4,	LDYzx = 0xB4,	CPYz = 0xC4,	CPXz = 0xE4,

	ORAz = 0x05,	ORAzx = 0x15,	ANDz = 0x25,	ANDzx = 0x35,	EORz = 0x45,	EORzx = 0x55,	ADCz = 0x65,	ADCzx = 0x75,
	STAz = 0x85,	STAzx = 0x95,	LDAz = 0xA5,	LDAzx = 0xB5,	CMPz = 0xC5,	CMPzx = 0xD5,	SBCz = 0xE5,	SBCzx = 0xF5,

	ASLz = 0x06,	ASLzx = 0x16,	ROLz = 0x26,	ROLzx = 0x36,	LSRz = 0x46,	LSRzx = 0x56,	RORz = 0x66,	RORzx = 0x76,
	STXz = 0x86,	STXzy = 0x96,	LDXz = 0xA6,	LDXzy = 0xB6,	DECz = 0xC6,	DECzx = 0xD6,	INCz = 0xE6,	INCzx = 0xF6,

	SLOz = 0x07,	SLOzx = 0x17,	RLAz = 0x27,	RLAzx = 0x37,	SREz = 0x47,	SREzx = 0x57,	RRAz = 0x67,	RRAzx = 0x77,
	SAXz = 0x87,	SAXzy = 0x97,	LAXz = 0xA7,	LAXzy = 0xB7,	DCPz = 0xC7,	DCPzx = 0xD7,	ISBz = 0xE7,	ISBzx = 0xF7,

	PHPn = 0x08,	CLCn = 0x18,	PLPn = 0x28,	SECn = 0x38,	PHAn = 0x48,	CLIn = 0x58,	PLAn = 0x68,	SEIn = 0x78,
	DEYn = 0x88,	TYAn = 0x98,	TAYn = 0xA8,	CLVn = 0xB8,	INYn = 0xC8,	CLDn = 0xD8,	INXn = 0xE8,	SEDn = 0xF8,

	ORAb = 0x09,	ORAay = 0x19,	ANDb = 0x29,	ANDay = 0x39,	EORb = 0x49,	EORay = 0x59,	ADCb = 0x69,	ADCay = 0x79,
					STAay = 0x99,	LDAb = 0xA9,	LDAay = 0xB9,	CMPb = 0xC9,	CMPay = 0xD9,	SBCb = 0xE9,	SBCay = 0xF9,

	ASLn = 0x0A,	ROLn = 0x2A,	LSRn = 0x4A,	RORn = 0x6A,
	TXAn = 0x8A,	TXSn = 0x9A,	TAXn = 0xAA,	TSXn = 0xBA,	DEXn = 0xCA,	NOPn = 0xEA,

	ANCb = 0x0B,	SLOay = 0x1B,	RLAay = 0x3B,	ASRb = 0x4B,	SREay = 0x5B,	ARRb = 0x6B,	RRAay = 0x7B,
	ANEb = 0x8B,	SHSay = 0x9B,	LXAb = 0xAB,	LASay = 0xBB,	SBXb = 0xCB,	DCPay = 0xDB,	ISBay = 0xFB,

	NOPa = 0x0C,	NOPax = 0x1C,	BITa = 0x2C,	JMPw = 0x4C,	JMPi = 0x6C,
	STYa = 0x8C,	SHYax = 0x9C,	LDYa = 0xAC,	LDYax = 0xBC,	CPYa = 0xCC,	CPXa = 0xEC,

	ORAa = 0x0D,	ORAax = 0x1D,	ANDa = 0x2D,	ANDax = 0x3D,	EORa = 0x4D,	EORax = 0x5D,	ADCa = 0x6D,	ADCax = 0x7D,
	STAa = 0x8D,	STAax = 0x9D,	LDAa = 0xAD,	LDAax = 0xBD,	CMPa = 0xCD,	CMPax = 0xDD,	SBCa = 0xED,	SBCax = 0xFD,

	ASLa = 0x0E,	ASLax = 0x1E,	ROLa = 0x2E,	ROLax = 0x3E,	LSRa = 0x4E,	LSRax = 0x5E,	RORa = 0x6E,	RORax = 0x7E,
	STXa = 0x8E,	SHXay = 0x9E,	LDXa = 0xAE,	LDXay = 0xBE,	DECa = 0xCE,	DECax = 0xDE,	INCa = 0xEE,	INCax = 0xFE,

	SLOa = 0x0F,	SLOax = 0x1F,	RLAa = 0x2F,	RLAax = 0x3F,	SREa = 0x4F,	SREax = 0x5F,	RRAa = 0x6F,	RRAax = 0x7F,
	SAXa = 0x8F,	SHAay = 0x9F,	LAXa = 0xAF,	LAXay = 0xBF,	DCPa = 0xCF,	DCPax = 0xDF,	ISBa = 0xEF,	ISBax = 0xFF,
};
//-----------------------------------------------------------------------------

// Some have the same instruction in more than one place, this gives the one with a name
[[ nodiscard ]] constexpr uint8_t withoutDuplicates ( const uint8_t opcode ) noexcept
{
	switch ( opcode )
	{
		case 0x1A: case 0x3A: case 0x5A: case 0x7A: case 0xDA: case 0xFA:	return NOPn;
		case 0x82: case 0x89: case 0xC2: case 0xE2:							return NOPb;
		case 0x44: case 0x64:												return NOPz;
		case 0x34: case 0x54: case 0x74: case 0xD4: case 0xF4:				return NOPzx;
		case 0x3C: case 0x5C: case 0x7C: case 0xDC: case 0xFC:				return NOPax;
		case 0x2B:															return ANCb;
		case 0xEB:															return SBCb;
	}

	return opcode;
}
//-----------------------------------------------------------------------------

}
