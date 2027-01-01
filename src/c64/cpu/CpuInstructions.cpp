/*
* This file is part of libUltra64, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2020 Leandro Nini <drfiemost@users.sourceforge.net>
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

#include "Cpu.h"

#include <algorithm>

namespace libUltra64::c64
{

/**
* Whole instructions at once instead of cycle by cycle, for as long as no event comes in between and they
* only access plain memory. The result is the same. Starts and ends right after the fetch of an opcode,
* one that isn't in here or gets near a chip is left to the table
*
* @tparam isFast at 2 MHz the cycles are half as long, and the VIC wants to know every byte
*/
template <bool isFast>
void Cpu::runInstructions () noexcept
{
	constexpr auto	longestInstruction = 7;
	constexpr auto	chunkBits = CpuMemory::chunkBits;
	constexpr auto	chunkMask = unsigned ( CpuMemory::chunkMask );

	const auto	freeCycles = isFast ? getFreeHalfCycles () : eventScheduler.freeCycles ();

	if ( freeCycles < longestInstruction )
		return;

	const auto	readMap = cpuMemory.getReadMap ();
	const auto	writeMap = cpuMemory.getWriteMap ();
	const auto	ram = writeMap[ 0 ];
	const auto	stack = writeMap[ stackPage ];

	if ( ! ram || ! stack )
		return;

	updateOverflow ( 0 );

	if ( isOverflowPending )
		return;

	auto	cyclesLeft = freeCycles;

	auto	opcode = unsigned ( cycle ) >> 3;
	auto	pc = unsigned ( programCounter );

	auto	a = unsigned ( accumulator );
	auto	x = unsigned ( this->x );
	auto	y = unsigned ( this->y );
	auto	sp = stackPointer;

	auto	negative = flags.getN ();
	auto	zero = flags.getZ ();
	auto	carry = unsigned ( flags.getC () );
	auto	overflow = flags.getV ();

	const auto	isDecimal = flags.getD ();

	// Each cycle puts a byte on the bus, so the calls have to be in the right order. What an instruction that doesn't
	// work out leaves behind gets overwritten when the table does it
	[[ maybe_unused ]] auto	busTime = eventScheduler.getHalfCycle () + 1;

	auto onBus = [ & ] ( [[ maybe_unused ]] const unsigned value ) sidinline_lambda
	{
		if constexpr ( isFast )
			busLog.add ( busTime++, uint8_t ( value ) );
	};

	while ( cyclesLeft >= longestInstruction )
	{
		// Up to two operand bytes and the next opcode have to be in the same chunk
		const auto	code = readMap[ pc >> chunkBits ];
		const auto	offset = pc & chunkMask;

		if ( ! code || offset > chunkMask - 2 || pc < 2 ) [[ unlikely ]]
			break;

		const auto	op1 = unsigned ( code[ offset ] );
		const auto	op2 = unsigned ( code[ offset + 1 ] );

		// Instructions without an operand read it, too
		if constexpr ( isFast )
			busTime = eventScheduler.getHalfCycle () + 1 + ( freeCycles - cyclesLeft );

		onBus ( op1 );

		// The addressing modes set these
		auto	length = 0u;
		auto	cycles = 2;
		auto	address = 0u;
		auto	v = 0u;

		// The CPU port isn't plain memory
		auto isPort = [] ( const unsigned addr ) sidinline_lambda	{	return addr < 2;	};

		auto immediate = [ & ] () sidinline_lambda
		{
			length = 1;
			v = op1;
		};

		auto zeroPage = [ & ] ( const unsigned index ) sidinline_lambda
		{
			length = 1;
			cycles = 3;
			address = ( op1 + index ) & 0xFF;
			return true;
		};

		// The address without the index gets read first. In the port that isn't the byte from the RAM
		auto readUnindexed = [ & ] () sidinline_lambda
		{
			if constexpr ( isFast )
				onBus ( ram[ op1 ] );

			return ! isFast || ! isPort ( op1 );
		};

		auto zeroPageIndexed = [ & ] ( const unsigned index ) sidinline_lambda
		{
			zeroPage ( index );
			cycles = 4;
			return readUnindexed ();
		};

		auto absolute = [ & ] () sidinline_lambda
		{
			length = 2;
			cycles = 4;
			address = op1 | op2 << 8;
			onBus ( op2 );
			return true;
		};

		// Into another page there's a read from the wrong one first, instructions that write (isFixed) always do it
		auto addIndex = [ & ] ( const unsigned base, const unsigned index, const bool isFixed ) sidinline_lambda
		{
			address = ( base + index ) & 0xFFFF;

			const auto	first = ( base & 0xFF00 ) | ( address & 0xFF );

			if ( isFixed || first != address )
			{
				const auto	memory = readMap[ first >> chunkBits ];

				++cycles;

				if ( ! memory || isPort ( first ) )
					return false;

				if constexpr ( isFast )
					onBus ( memory[ first & chunkMask ] );
			}
			return true;
		};

		auto absoluteIndexed = [ & ] ( const unsigned index, const bool isFixed = false ) sidinline_lambda
		{
			length = 2;
			cycles = 4;
			onBus ( op2 );
			return addIndex ( op1 | op2 << 8, index, isFixed );
		};

		auto pointer = [ & ] ( const unsigned addr ) sidinline_lambda	{	return ram[ addr ] | unsigned ( ram[ ( addr + 1 ) & 0xFF ] ) << 8;	};

		auto isPointer = [ & ] ( const unsigned addr ) sidinline_lambda	{	return ! isPort ( addr ) && addr != 0xFF;	};

		auto indirectX = [ & ] () sidinline_lambda
		{
			const auto	addr = ( op1 + x ) & 0xFF;

			length = 1;
			cycles = 6;
			address = pointer ( addr );

			const auto	isPlain = readUnindexed ();

			onBus ( address );
			onBus ( address >> 8 );
			return isPlain && isPointer ( addr );
		};

		auto indirectY = [ & ] ( const bool isFixed = false ) sidinline_lambda
		{
			const auto	base = pointer ( op1 );

			length = 1;
			cycles = 5;
			onBus ( base );
			onBus ( base >> 8 );
			return isPointer ( op1 ) && addIndex ( base, y, isFixed );
		};

		auto load = [ & ] () sidinline_lambda
		{
			const auto	memory = readMap[ address >> chunkBits ];

			if ( ! memory || isPort ( address ) )
				return false;

			v = memory[ address & chunkMask ];
			onBus ( v );
			return true;
		};

		auto store = [ & ] ( const unsigned value ) sidinline_lambda
		{
			const auto	memory = writeMap[ address >> 8 ];

			if ( ! memory || isPort ( address ) )
				return false;

			memory[ address & 0xFF ] = uint8_t ( value );
			onBus ( value );
			return true;
		};

		// The write of the old value in between has no effect on plain memory
		auto modify = [ & ] ( auto&& operation ) sidinline_lambda
		{
			cycles += 2;

			if ( ! writeMap[ address >> 8 ] || ! load () )
				return false;

			onBus ( v );
			return store ( operation ( v ) );
		};

		auto nz = [ & ] ( const unsigned value ) sidinline_lambda
		{
			const auto	result = value & 0xFF;

			zero = ! result;
			negative = result & 0x80;
			return result;
		};

		auto add = [ & ] ( const unsigned value ) sidinline_lambda
		{
			const auto	sum = a + value + carry;

			carry = sum >> 8;
			overflow = ( sum ^ a ) & ~( a ^ value ) & 0x80;
			a = nz ( sum );
		};

		auto subtract = [ & ] ( const unsigned value ) sidinline_lambda	{	add ( value ^ 0xFF );	};

		auto compareTo = [ & ] ( const unsigned reg, const unsigned value ) sidinline_lambda
		{
			carry = reg >= value;
			nz ( reg - value );
		};

		auto testBits = [ & ] ( const unsigned value ) sidinline_lambda
		{
			zero = ! ( a & value );
			negative = value & 0x80;
			overflow = value & 0x40;
		};

		auto shiftLeft = [ & ] ( const unsigned value ) sidinline_lambda	{	carry = value >> 7;	return nz ( value << 1 );	};
		auto shiftRight = [ & ] ( const unsigned value ) sidinline_lambda	{	carry = value & 1;	return nz ( value >> 1 );	};
		auto rotateLeft = [ & ] ( const unsigned value ) sidinline_lambda	{	const auto	result = value << 1 | carry;		carry = value >> 7;	return nz ( result );	};
		auto rotateRight = [ & ] ( const unsigned value ) sidinline_lambda	{	const auto	result = value >> 1 | carry << 7;	carry = value & 1;	return nz ( result );	};
		auto increment = [ & ] ( const unsigned value ) sidinline_lambda	{	return nz ( value + 1 );	};
		auto decrement = [ & ] ( const unsigned value ) sidinline_lambda	{	return nz ( value - 1 );	};

		auto jump = [ & ] ( const unsigned target ) sidinline_lambda
		{
			const auto	memory = readMap[ target >> chunkBits ];

			if ( ! memory || isPort ( target ) )
				return false;

			opcode = memory[ target & chunkMask ];
			pc = ( target + 1 ) & 0xFFFF;
			return true;
		};

		auto push = [ & ] ( const unsigned value ) sidinline_lambda
		{
			stack[ sp-- ] = uint8_t ( value );
			onBus ( value );
		};

		// All that come back from the stack read the place below first
		auto pull = [ & ] () sidinline_lambda
		{
			onBus ( stack[ sp ] );

			const auto	value = unsigned ( stack[ ++sp ] );

			onBus ( value );
			return value;
		};

		switch ( opcode )
		{
			case 0xA9:	immediate ();	a = nz ( v );	break;
			case 0xA5:	if ( ! zeroPage ( 0 ) || ! load () )	goto out;	a = nz ( v );	break;
			case 0xB5:	if ( ! zeroPageIndexed ( x ) || ! load () )	goto out;	a = nz ( v );	break;
			case 0xAD:	if ( ! absolute () || ! load () )	goto out;	a = nz ( v );	break;
			case 0xBD:	if ( ! absoluteIndexed ( x ) || ! load () )	goto out;	a = nz ( v );	break;
			case 0xB9:	if ( ! absoluteIndexed ( y ) || ! load () )	goto out;	a = nz ( v );	break;
			case 0xA1:	if ( ! indirectX () || ! load () )	goto out;	a = nz ( v );	break;
			case 0xB1:	if ( ! indirectY () || ! load () )	goto out;	a = nz ( v );	break;

			case 0xA2:	immediate ();	x = nz ( v );	break;
			case 0xA6:	if ( ! zeroPage ( 0 ) || ! load () )	goto out;	x = nz ( v );	break;
			case 0xB6:	if ( ! zeroPageIndexed ( y ) || ! load () )	goto out;	x = nz ( v );	break;
			case 0xAE:	if ( ! absolute () || ! load () )	goto out;	x = nz ( v );	break;
			case 0xBE:	if ( ! absoluteIndexed ( y ) || ! load () )	goto out;	x = nz ( v );	break;

			case 0xA0:	immediate ();	y = nz ( v );	break;
			case 0xA4:	if ( ! zeroPage ( 0 ) || ! load () )	goto out;	y = nz ( v );	break;
			case 0xB4:	if ( ! zeroPageIndexed ( x ) || ! load () )	goto out;	y = nz ( v );	break;
			case 0xAC:	if ( ! absolute () || ! load () )	goto out;	y = nz ( v );	break;
			case 0xBC:	if ( ! absoluteIndexed ( x ) || ! load () )	goto out;	y = nz ( v );	break;

			case 0x09:	immediate ();	a = nz ( a | v );	break;
			case 0x05:	if ( ! zeroPage ( 0 ) || ! load () )	goto out;	a = nz ( a | v );	break;
			case 0x15:	if ( ! zeroPageIndexed ( x ) || ! load () )	goto out;	a = nz ( a | v );	break;
			case 0x0D:	if ( ! absolute () || ! load () )	goto out;	a = nz ( a | v );	break;
			case 0x1D:	if ( ! absoluteIndexed ( x ) || ! load () )	goto out;	a = nz ( a | v );	break;
			case 0x19:	if ( ! absoluteIndexed ( y ) || ! load () )	goto out;	a = nz ( a | v );	break;
			case 0x01:	if ( ! indirectX () || ! load () )	goto out;	a = nz ( a | v );	break;
			case 0x11:	if ( ! indirectY () || ! load () )	goto out;	a = nz ( a | v );	break;

			case 0x29:	immediate ();	a = nz ( a & v );	break;
			case 0x25:	if ( ! zeroPage ( 0 ) || ! load () )	goto out;	a = nz ( a & v );	break;
			case 0x35:	if ( ! zeroPageIndexed ( x ) || ! load () )	goto out;	a = nz ( a & v );	break;
			case 0x2D:	if ( ! absolute () || ! load () )	goto out;	a = nz ( a & v );	break;
			case 0x3D:	if ( ! absoluteIndexed ( x ) || ! load () )	goto out;	a = nz ( a & v );	break;
			case 0x39:	if ( ! absoluteIndexed ( y ) || ! load () )	goto out;	a = nz ( a & v );	break;
			case 0x21:	if ( ! indirectX () || ! load () )	goto out;	a = nz ( a & v );	break;
			case 0x31:	if ( ! indirectY () || ! load () )	goto out;	a = nz ( a & v );	break;

			case 0x49:	immediate ();	a = nz ( a ^ v );	break;
			case 0x45:	if ( ! zeroPage ( 0 ) || ! load () )	goto out;	a = nz ( a ^ v );	break;
			case 0x55:	if ( ! zeroPageIndexed ( x ) || ! load () )	goto out;	a = nz ( a ^ v );	break;
			case 0x4D:	if ( ! absolute () || ! load () )	goto out;	a = nz ( a ^ v );	break;
			case 0x5D:	if ( ! absoluteIndexed ( x ) || ! load () )	goto out;	a = nz ( a ^ v );	break;
			case 0x59:	if ( ! absoluteIndexed ( y ) || ! load () )	goto out;	a = nz ( a ^ v );	break;
			case 0x41:	if ( ! indirectX () || ! load () )	goto out;	a = nz ( a ^ v );	break;
			case 0x51:	if ( ! indirectY () || ! load () )	goto out;	a = nz ( a ^ v );	break;

			case 0x69:	if ( isDecimal )	goto out;	immediate ();	add ( v );	break;
			case 0x65:	if ( isDecimal || ! zeroPage ( 0 ) || ! load () )	goto out;	add ( v );	break;
			case 0x75:	if ( isDecimal || ! zeroPageIndexed ( x ) || ! load () )	goto out;	add ( v );	break;
			case 0x6D:	if ( isDecimal || ! absolute () || ! load () )	goto out;	add ( v );	break;
			case 0x7D:	if ( isDecimal || ! absoluteIndexed ( x ) || ! load () )	goto out;	add ( v );	break;
			case 0x79:	if ( isDecimal || ! absoluteIndexed ( y ) || ! load () )	goto out;	add ( v );	break;
			case 0x61:	if ( isDecimal || ! indirectX () || ! load () )	goto out;	add ( v );	break;
			case 0x71:	if ( isDecimal || ! indirectY () || ! load () )	goto out;	add ( v );	break;

			case 0xE9:	if ( isDecimal )	goto out;	immediate ();	subtract ( v );	break;
			case 0xE5:	if ( isDecimal || ! zeroPage ( 0 ) || ! load () )	goto out;	subtract ( v );	break;
			case 0xF5:	if ( isDecimal || ! zeroPageIndexed ( x ) || ! load () )	goto out;	subtract ( v );	break;
			case 0xED:	if ( isDecimal || ! absolute () || ! load () )	goto out;	subtract ( v );	break;
			case 0xFD:	if ( isDecimal || ! absoluteIndexed ( x ) || ! load () )	goto out;	subtract ( v );	break;
			case 0xF9:	if ( isDecimal || ! absoluteIndexed ( y ) || ! load () )	goto out;	subtract ( v );	break;
			case 0xE1:	if ( isDecimal || ! indirectX () || ! load () )	goto out;	subtract ( v );	break;
			case 0xF1:	if ( isDecimal || ! indirectY () || ! load () )	goto out;	subtract ( v );	break;

			case 0xC9:	immediate ();	compareTo ( a, v );	break;
			case 0xC5:	if ( ! zeroPage ( 0 ) || ! load () )	goto out;	compareTo ( a, v );	break;
			case 0xD5:	if ( ! zeroPageIndexed ( x ) || ! load () )	goto out;	compareTo ( a, v );	break;
			case 0xCD:	if ( ! absolute () || ! load () )	goto out;	compareTo ( a, v );	break;
			case 0xDD:	if ( ! absoluteIndexed ( x ) || ! load () )	goto out;	compareTo ( a, v );	break;
			case 0xD9:	if ( ! absoluteIndexed ( y ) || ! load () )	goto out;	compareTo ( a, v );	break;
			case 0xC1:	if ( ! indirectX () || ! load () )	goto out;	compareTo ( a, v );	break;
			case 0xD1:	if ( ! indirectY () || ! load () )	goto out;	compareTo ( a, v );	break;

			case 0xE0:	immediate ();	compareTo ( x, v );	break;
			case 0xE4:	if ( ! zeroPage ( 0 ) || ! load () )	goto out;	compareTo ( x, v );	break;
			case 0xEC:	if ( ! absolute () || ! load () )	goto out;	compareTo ( x, v );	break;

			case 0xC0:	immediate ();	compareTo ( y, v );	break;
			case 0xC4:	if ( ! zeroPage ( 0 ) || ! load () )	goto out;	compareTo ( y, v );	break;
			case 0xCC:	if ( ! absolute () || ! load () )	goto out;	compareTo ( y, v );	break;

			case 0x24:	if ( ! zeroPage ( 0 ) || ! load () )	goto out;	testBits ( v );	break;
			case 0x2C:	if ( ! absolute () || ! load () )	goto out;	testBits ( v );	break;

			case 0xA7:	if ( ! zeroPage ( 0 ) || ! load () )	goto out;	a = x = nz ( v );	break;
			case 0xB7:	if ( ! zeroPageIndexed ( y ) || ! load () )	goto out;	a = x = nz ( v );	break;
			case 0xAF:	if ( ! absolute () || ! load () )	goto out;	a = x = nz ( v );	break;
			case 0xBF:	if ( ! absoluteIndexed ( y ) || ! load () )	goto out;	a = x = nz ( v );	break;
			case 0xA3:	if ( ! indirectX () || ! load () )	goto out;	a = x = nz ( v );	break;
			case 0xB3:	if ( ! indirectY () || ! load () )	goto out;	a = x = nz ( v );	break;

			case 0x85:	if ( ! zeroPage ( 0 ) || ! store ( a ) )	goto out;	break;
			case 0x95:	if ( ! zeroPageIndexed ( x ) || ! store ( a ) )	goto out;	break;
			case 0x8D:	if ( ! absolute () || ! store ( a ) )	goto out;	break;
			case 0x9D:	if ( ! absoluteIndexed ( x, true ) || ! store ( a ) )	goto out;	break;
			case 0x99:	if ( ! absoluteIndexed ( y, true ) || ! store ( a ) )	goto out;	break;
			case 0x81:	if ( ! indirectX () || ! store ( a ) )	goto out;	break;
			case 0x91:	if ( ! indirectY ( true ) || ! store ( a ) )	goto out;	break;

			case 0x86:	if ( ! zeroPage ( 0 ) || ! store ( x ) )	goto out;	break;
			case 0x96:	if ( ! zeroPageIndexed ( y ) || ! store ( x ) )	goto out;	break;
			case 0x8E:	if ( ! absolute () || ! store ( x ) )	goto out;	break;

			case 0x84:	if ( ! zeroPage ( 0 ) || ! store ( y ) )	goto out;	break;
			case 0x94:	if ( ! zeroPageIndexed ( x ) || ! store ( y ) )	goto out;	break;
			case 0x8C:	if ( ! absolute () || ! store ( y ) )	goto out;	break;

			case 0x87:	if ( ! zeroPage ( 0 ) || ! store ( a & x ) )	goto out;	break;
			case 0x97:	if ( ! zeroPageIndexed ( y ) || ! store ( a & x ) )	goto out;	break;
			case 0x8F:	if ( ! absolute () || ! store ( a & x ) )	goto out;	break;
			case 0x83:	if ( ! indirectX () || ! store ( a & x ) )	goto out;	break;

			case 0x06:	if ( ! zeroPage ( 0 ) || ! modify ( shiftLeft ) )	goto out;	break;
			case 0x16:	if ( ! zeroPageIndexed ( x ) || ! modify ( shiftLeft ) )	goto out;	break;
			case 0x0E:	if ( ! absolute () || ! modify ( shiftLeft ) )	goto out;	break;
			case 0x1E:	if ( ! absoluteIndexed ( x, true ) || ! modify ( shiftLeft ) )	goto out;	break;

			case 0x26:	if ( ! zeroPage ( 0 ) || ! modify ( rotateLeft ) )	goto out;	break;
			case 0x36:	if ( ! zeroPageIndexed ( x ) || ! modify ( rotateLeft ) )	goto out;	break;
			case 0x2E:	if ( ! absolute () || ! modify ( rotateLeft ) )	goto out;	break;
			case 0x3E:	if ( ! absoluteIndexed ( x, true ) || ! modify ( rotateLeft ) )	goto out;	break;

			case 0x46:	if ( ! zeroPage ( 0 ) || ! modify ( shiftRight ) )	goto out;	break;
			case 0x56:	if ( ! zeroPageIndexed ( x ) || ! modify ( shiftRight ) )	goto out;	break;
			case 0x4E:	if ( ! absolute () || ! modify ( shiftRight ) )	goto out;	break;
			case 0x5E:	if ( ! absoluteIndexed ( x, true ) || ! modify ( shiftRight ) )	goto out;	break;

			case 0x66:	if ( ! zeroPage ( 0 ) || ! modify ( rotateRight ) )	goto out;	break;
			case 0x76:	if ( ! zeroPageIndexed ( x ) || ! modify ( rotateRight ) )	goto out;	break;
			case 0x6E:	if ( ! absolute () || ! modify ( rotateRight ) )	goto out;	break;
			case 0x7E:	if ( ! absoluteIndexed ( x, true ) || ! modify ( rotateRight ) )	goto out;	break;

			case 0xC6:	if ( ! zeroPage ( 0 ) || ! modify ( decrement ) )	goto out;	break;
			case 0xD6:	if ( ! zeroPageIndexed ( x ) || ! modify ( decrement ) )	goto out;	break;
			case 0xCE:	if ( ! absolute () || ! modify ( decrement ) )	goto out;	break;
			case 0xDE:	if ( ! absoluteIndexed ( x, true ) || ! modify ( decrement ) )	goto out;	break;

			case 0xE6:	if ( ! zeroPage ( 0 ) || ! modify ( increment ) )	goto out;	break;
			case 0xF6:	if ( ! zeroPageIndexed ( x ) || ! modify ( increment ) )	goto out;	break;
			case 0xEE:	if ( ! absolute () || ! modify ( increment ) )	goto out;	break;
			case 0xFE:	if ( ! absoluteIndexed ( x, true ) || ! modify ( increment ) )	goto out;	break;

			case 0x0A:	a = shiftLeft ( a );	break;
			case 0x2A:	a = rotateLeft ( a );	break;
			case 0x4A:	a = shiftRight ( a );	break;
			case 0x6A:	a = rotateRight ( a );	break;

			case 0xCA:	x = nz ( x - 1 );	break;
			case 0x88:	y = nz ( y - 1 );	break;
			case 0xE8:	x = nz ( x + 1 );	break;
			case 0xC8:	y = nz ( y + 1 );	break;

			case 0xAA:	x = nz ( a );	break;
			case 0xA8:	y = nz ( a );	break;
			case 0x8A:	a = nz ( x );	break;
			case 0x98:	a = nz ( y );	break;
			case 0xBA:	x = nz ( sp );	break;
			case 0x9A:	sp = uint8_t ( x );	break;

			case 0x18:	carry = 0;			break;
			case 0x38:	carry = 1;			break;
			case 0xB8:	overflow = false;	break;
			case 0xEA:						break;

			case 0x48:	push ( a );			cycles = 3;	break;
			case 0x68:	a = nz ( pull () );	cycles = 4;	break;

			// Branches
			case 0x10: case 0x30: case 0x50: case 0x70: case 0x90: case 0xB0: case 0xD0: case 0xF0:
			{
				const bool	conditions[ 4 ] = { negative, overflow, carry != 0, zero };

				length = 1;

				if ( conditions[ opcode >> 6 ] == bool ( opcode & 0x20 ) )
				{
					const auto	next = pc + 1;
					const auto	target = ( next + unsigned ( int8_t ( op1 ) ) ) & 0xFFFF;
					const auto	isFar = ( ( next ^ target ) & 0xFF00 ) != 0;

					if ( ! jump ( target ) )
						goto out;

					onBus ( op2 );

					// From the same page first, then from the right one
					if constexpr ( isFast )
						if ( isFar )
							onBus ( cpuRead ( uint16_t ( ( next & 0xFF00 ) | ( target & 0xFF ) ) ) );

					onBus ( opcode );

					cyclesLeft -= isFar ? 4 : 3;
					continue;
				}
			}
			break;

			case 0x4C:
			{
				const auto	target = op1 | op2 << 8;

				// jmp () has a shortcut for the endless loop of an idle CPU
				if ( ( ! isFast && target == pc - 1 ) || ! jump ( target ) )
					goto out;

				onBus ( op2 );
				onBus ( opcode );

				cyclesLeft -= 3;
				continue;
			}

			case 0x6C:
			{
				const auto	low = op1 | op2 << 8;
				const auto	high = ( low & 0xFF00 ) | ( ( low + 1 ) & 0xFF );
				const auto	memory = readMap[ low >> chunkBits ];

				if ( ! memory || isPort ( low ) || isPort ( high ) || ! jump ( memory[ low & chunkMask ] | unsigned ( memory[ high & chunkMask ] ) << 8 ) )
					goto out;

				if constexpr ( isFast )
				{
					onBus ( op2 );
					onBus ( memory[ low & chunkMask ] );
					onBus ( memory[ high & chunkMask ] );
					onBus ( opcode );
				}

				cyclesLeft -= 5;
				continue;
			}

			case 0x20:
			{
				const auto	returnAddress = pc + 1;

				// On the stack page it could overwrite its own operand before it's read
				if ( pc < 0x200 || ! jump ( op1 | op2 << 8 ) )
					goto out;

				onBus ( stack[ sp ] );
				push ( returnAddress >> 8 );
				push ( returnAddress );
				onBus ( op2 );
				onBus ( opcode );

				cyclesLeft -= 6;
				continue;
			}

			case 0x60:
			{
				const auto	low = unsigned ( stack[ uint8_t ( sp + 1 ) ] );
				const auto	address = low | unsigned ( stack[ uint8_t ( sp + 2 ) ] ) << 8;

				const auto	memory = readMap[ address >> chunkBits ];

				// RTS reads from the return address before it goes on to the next one
				if ( ! memory || isPort ( address ) || ! jump ( ( address + 1 ) & 0xFFFF ) )
					goto out;

				if constexpr ( isFast )
				{
					onBus ( stack[ sp ] );
					onBus ( address );
					onBus ( address >> 8 );
					onBus ( memory[ address & chunkMask ] );
					onBus ( opcode );
				}

				sp += 2;

				cyclesLeft -= 6;
				continue;
			}

			default:
				goto out;
		}

		opcode = code[ offset + length ];
		pc = ( pc + length + 1 ) & 0xFFFF;
		cyclesLeft -= cycles;
		onBus ( opcode );
	}

out:
	if ( cyclesLeft == freeCycles )
		return;

	if constexpr ( isFast )
	{
		eventScheduler.skipHalfCycles ( unsigned ( freeCycles - cyclesLeft ) );

		lastFastCycle = eventScheduler.getHalfCycle ();
		cyclesUntilIrqRemoval = std::max ( cyclesUntilIrqRemoval - ( freeCycles - cyclesLeft ), 0 );
		recorder.setLastByte ( uint8_t ( opcode ) );
	}
	else
	{
		eventScheduler.skipCycles ( freeCycles - cyclesLeft );
	}

	cycle = firstCycle ( int ( opcode ) );
	programCounter = uint16_t ( pc );

	accumulator = uint8_t ( a );
	this->x = uint8_t ( x );
	this->y = uint8_t ( y );
	stackPointer = sp;

	flags.setN ( negative );
	flags.setZ ( zero );
	flags.setC ( carry != 0 );
	flags.setV ( overflow );
}
//-----------------------------------------------------------------------------

template void Cpu::runInstructions<false> () noexcept;
template void Cpu::runInstructions<true> () noexcept;
//-----------------------------------------------------------------------------

}
