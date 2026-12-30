#include "mos6510.h"

namespace libsidplayfp
{

/**
* Run whole instructions at once instead of cycle by cycle, for as long as no event comes in between
* and all they access is plain memory. The result is the same.
*
* Starts and ends right after the fetch of an opcode. What's not in here or gets near a chip
* stays untouched, the other functions take it from there.
*/
void MOS6510::runInstructions () noexcept
{
	constexpr auto	longestInstruction = 7;

	const auto	freeCycles = eventScheduler.freeCycles ();

	if ( freeCycles < longestInstruction )
		return;

	const auto	readMap = dataBus.getReadMap ();
	const auto	writeMap = dataBus.getWriteMap ();
	const auto	ram = writeMap[ 0 ];
	const auto	stack = ram + ( SP_PAGE << 8 );

	auto	cyclesLeft = freeCycles;

	auto	opcode = unsigned ( cycleCount ) >> 3;
	auto	pc = unsigned ( Register_ProgramCounter );

	auto	a = unsigned ( Register_Accumulator );
	auto	x = unsigned ( Register_X );
	auto	y = unsigned ( Register_Y );
	auto	sp = Register_StackPointer;

	auto	negative = flags.getN ();
	auto	zero = flags.getZ ();
	auto	carry = unsigned ( flags.getC () );
	auto	overflow = flags.getV ();

	const auto	isDecimal = flags.getD ();

	while ( cyclesLeft >= longestInstruction )
	{
		// Up to two bytes of operands and the next opcode have to be in the same chunk
		const auto	code = readMap[ pc >> 12 ];
		const auto	offset = pc & 0xfff;

		if ( ! code || offset > 0xffd || pc < 2 ) [[ unlikely ]]
			break;

		const auto	op1 = unsigned ( code[ offset ] );
		const auto	op2 = unsigned ( code[ offset + 1 ] );

		// What the addressing modes find out
		auto	length = 0u;
		auto	cycles = 2;
		auto	address = 0u;
		auto	v = 0u;

		// The CPU port at 0 and 1 is no plain memory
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
			address = ( op1 + index ) & 0xff;
			return true;
		};

		auto zeroPageIndexed = [ & ] ( const unsigned index ) sidinline_lambda
		{
			zeroPage ( index );
			return cycles = 4, true;
		};

		auto absolute = [ & ] () sidinline_lambda
		{
			length = 2;
			cycles = 4;
			address = op1 | op2 << 8;
			return true;
		};

		// Reads from the wrong page first if the index gets into another one, or in any case with isFixed
		auto addIndex = [ & ] ( const unsigned base, const unsigned index, const bool isFixed ) sidinline_lambda
		{
			address = ( base + index ) & 0xffff;

			const auto	first = ( base & 0xff00 ) | ( address & 0xff );

			if ( isFixed || first != address )
			{
				++cycles;
				return readMap[ first >> 12 ] && ! isPort ( first );
			}
			return true;
		};

		auto absoluteIndexed = [ & ] ( const unsigned index, const bool isFixed = false ) sidinline_lambda
		{
			length = 2;
			cycles = 4;
			return addIndex ( op1 | op2 << 8, index, isFixed );
		};

		auto pointer = [ & ] ( const unsigned addr ) sidinline_lambda	{	return ram[ addr ] | unsigned ( ram[ ( addr + 1 ) & 0xff ] ) << 8;	};

		auto isPointer = [ & ] ( const unsigned addr ) sidinline_lambda	{	return ! isPort ( addr ) && addr != 0xff;	};

		auto indirectX = [ & ] () sidinline_lambda
		{
			const auto	addr = ( op1 + x ) & 0xff;

			length = 1;
			cycles = 6;
			address = pointer ( addr );
			return isPointer ( addr );
		};

		auto indirectY = [ & ] ( const bool isFixed = false ) sidinline_lambda
		{
			length = 1;
			cycles = 5;
			return isPointer ( op1 ) && addIndex ( pointer ( op1 ), y, isFixed );
		};

		auto load = [ & ] () sidinline_lambda
		{
			const auto	memory = readMap[ address >> 12 ];

			if ( ! memory || isPort ( address ) )
				return false;

			v = memory[ address & 0xfff ];
			return true;
		};

		auto store = [ & ] ( const unsigned value ) sidinline_lambda
		{
			const auto	memory = writeMap[ address >> 12 ];

			if ( ! memory || isPort ( address ) )
				return false;

			memory[ address & 0xfff ] = uint8_t ( value );
			return true;
		};

		// Also writes the old value back first, nobody sees that here
		auto modify = [ & ] ( auto&& operation ) sidinline_lambda
		{
			cycles += 2;
			return writeMap[ address >> 12 ] && load () && store ( operation ( v ) );
		};

		auto nz = [ & ] ( const unsigned value ) sidinline_lambda
		{
			const auto	result = value & 0xff;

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

		auto subtract = [ & ] ( const unsigned value ) sidinline_lambda	{	add ( value ^ 0xff );	};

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

		// To anywhere but a chip
		auto jump = [ & ] ( const unsigned target ) sidinline_lambda
		{
			const auto	memory = readMap[ target >> 12 ];

			if ( ! memory || isPort ( target ) )
				return false;

			opcode = memory[ target & 0xfff ];
			pc = ( target + 1 ) & 0xffff;
			return true;
		};

		auto push = [ & ] ( const unsigned value ) sidinline_lambda	{	stack[ sp-- ] = uint8_t ( value );	};
		auto pull = [ & ] () sidinline_lambda						{	return unsigned ( stack[ ++sp ] );	};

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
					const auto	target = ( next + unsigned ( int8_t ( op1 ) ) ) & 0xffff;

					if ( ! jump ( target ) )
						goto out;

					cyclesLeft -= ( ( next ^ target ) & 0xff00 ) ? 4 : 3;
					continue;
				}
			}
			break;

			case 0x4C:
			{
				const auto	target = op1 | op2 << 8;

				// The endless loop of an idle CPU has a shortcut elsewhere
				if ( target == pc - 1 || ! jump ( target ) )
					goto out;

				cyclesLeft -= 3;
				continue;
			}

			case 0x6C:
			{
				const auto	low = op1 | op2 << 8;
				const auto	high = ( low & 0xff00 ) | ( ( low + 1 ) & 0xff );
				const auto	memory = readMap[ low >> 12 ];

				if ( ! memory || isPort ( low ) || isPort ( high ) || ! jump ( memory[ low & 0xfff ] | unsigned ( memory[ high & 0xfff ] ) << 8 ) )
					goto out;

				cyclesLeft -= 5;
				continue;
			}

			case 0x20:
			{
				const auto	returnAddress = pc + 1;

				// On the stack page it could overwrite its own operand
				if ( pc < 0x200 || ! jump ( op1 | op2 << 8 ) )
					goto out;

				push ( returnAddress >> 8 );
				push ( returnAddress );

				cyclesLeft -= 6;
				continue;
			}

			case 0x60:
			{
				const auto	low = unsigned ( stack[ uint8_t ( sp + 1 ) ] );
				const auto	address = low | unsigned ( stack[ uint8_t ( sp + 2 ) ] ) << 8;

				// It reads from there, too, before it goes to the next one
				if ( ! readMap[ address >> 12 ] || isPort ( address ) || ! jump ( ( address + 1 ) & 0xffff ) )
					goto out;

				sp += 2;

				cyclesLeft -= 6;
				continue;
			}

			default:
				goto out;
		}

		opcode = code[ offset + length ];
		pc = ( pc + length + 1 ) & 0xffff;
		cyclesLeft -= cycles;
	}

out:
	if ( cyclesLeft == freeCycles )
		return;

	eventScheduler.skipCycles ( freeCycles - cyclesLeft );

	cycleCount = int ( opcode << 3 );
	Register_ProgramCounter = uint16_t ( pc );

	Register_Accumulator = uint8_t ( a );
	Register_X = uint8_t ( x );
	Register_Y = uint8_t ( y );
	Register_StackPointer = sp;

	flags.setN ( negative );
	flags.setZ ( zero );
	flags.setC ( carry != 0 );
	flags.setV ( overflow );
}
//-----------------------------------------------------------------------------

}
