/*
* This file is part of libsidplayfp, a SID player engine.
*
* Based on Nuked OPL2 Lite, Copyright 2026 Nuke.YKT (LGPL 2.1 or later)
*
*  This program is free software; you can redistribute it and/or modify
*  it under the terms of the GNU General Public License as published by
*  the Free Software Foundation; either version 2 of the License, or
*  (at your option) any later version.
*
*  This program is distributed in the hope that it will be useful,
*  but WITHOUT ANY WARRANTY; without even the implied warranty of
*  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
*  GNU General Public License for more details.
*
*  You should have received a copy of the GNU General Public License
*  along with this program; if not, write to the Free Software
*  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
*/

#include "YM3812.h"

#include <algorithm>
#include <bit>
#include <utility>

namespace libsidplayfp
{

// The chip's ROMs, as read from the die

static constexpr auto	logSinRom = std::to_array<uint16_t> ( {
	0x859, 0x6c3, 0x607, 0x58b, 0x52e, 0x4e4, 0x4a6, 0x471, 0x443, 0x41a, 0x3f5, 0x3d3, 0x3b5, 0x398, 0x37e, 0x365,
	0x34e, 0x339, 0x324, 0x311, 0x2ff, 0x2ed, 0x2dc, 0x2cd, 0x2bd, 0x2af, 0x2a0, 0x293, 0x286, 0x279, 0x26d, 0x261,
	0x256, 0x24b, 0x240, 0x236, 0x22c, 0x222, 0x218, 0x20f, 0x206, 0x1fd, 0x1f5, 0x1ec, 0x1e4, 0x1dc, 0x1d4, 0x1cd,
	0x1c5, 0x1be, 0x1b7, 0x1b0, 0x1a9, 0x1a2, 0x19b, 0x195, 0x18f, 0x188, 0x182, 0x17c, 0x177, 0x171, 0x16b, 0x166,
	0x160, 0x15b, 0x155, 0x150, 0x14b, 0x146, 0x141, 0x13c, 0x137, 0x133, 0x12e, 0x129, 0x125, 0x121, 0x11c, 0x118,
	0x114, 0x10f, 0x10b, 0x107, 0x103, 0x0ff, 0x0fb, 0x0f8, 0x0f4, 0x0f0, 0x0ec, 0x0e9, 0x0e5, 0x0e2, 0x0de, 0x0db,
	0x0d7, 0x0d4, 0x0d1, 0x0cd, 0x0ca, 0x0c7, 0x0c4, 0x0c1, 0x0be, 0x0bb, 0x0b8, 0x0b5, 0x0b2, 0x0af, 0x0ac, 0x0a9,
	0x0a7, 0x0a4, 0x0a1, 0x09f, 0x09c, 0x099, 0x097, 0x094, 0x092, 0x08f, 0x08d, 0x08a, 0x088, 0x086, 0x083, 0x081,
	0x07f, 0x07d, 0x07a, 0x078, 0x076, 0x074, 0x072, 0x070, 0x06e, 0x06c, 0x06a, 0x068, 0x066, 0x064, 0x062, 0x060,
	0x05e, 0x05c, 0x05b, 0x059, 0x057, 0x055, 0x053, 0x052, 0x050, 0x04e, 0x04d, 0x04b, 0x04a, 0x048, 0x046, 0x045,
	0x043, 0x042, 0x040, 0x03f, 0x03e, 0x03c, 0x03b, 0x039, 0x038, 0x037, 0x035, 0x034, 0x033, 0x031, 0x030, 0x02f,
	0x02e, 0x02d, 0x02b, 0x02a, 0x029, 0x028, 0x027, 0x026, 0x025, 0x024, 0x023, 0x022, 0x021, 0x020, 0x01f, 0x01e,
	0x01d, 0x01c, 0x01b, 0x01a, 0x019, 0x018, 0x017, 0x017, 0x016, 0x015, 0x014, 0x014, 0x013, 0x012, 0x011, 0x011,
	0x010, 0x00f, 0x00f, 0x00e, 0x00d, 0x00d, 0x00c, 0x00c, 0x00b, 0x00a, 0x00a, 0x009, 0x009, 0x008, 0x008, 0x007,
	0x007, 0x007, 0x006, 0x006, 0x005, 0x005, 0x005, 0x004, 0x004, 0x004, 0x003, 0x003, 0x003, 0x002, 0x002, 0x002,
	0x002, 0x001, 0x001, 0x001, 0x001, 0x001, 0x001, 0x001, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000,
} );

static constexpr auto	expRom = std::to_array<uint16_t> ( {
	0x7fa, 0x7f5, 0x7ef, 0x7ea, 0x7e4, 0x7df, 0x7da, 0x7d4, 0x7cf, 0x7c9, 0x7c4, 0x7bf, 0x7b9, 0x7b4, 0x7ae, 0x7a9,
	0x7a4, 0x79f, 0x799, 0x794, 0x78f, 0x78a, 0x784, 0x77f, 0x77a, 0x775, 0x770, 0x76a, 0x765, 0x760, 0x75b, 0x756,
	0x751, 0x74c, 0x747, 0x742, 0x73d, 0x738, 0x733, 0x72e, 0x729, 0x724, 0x71f, 0x71a, 0x715, 0x710, 0x70b, 0x706,
	0x702, 0x6fd, 0x6f8, 0x6f3, 0x6ee, 0x6e9, 0x6e5, 0x6e0, 0x6db, 0x6d6, 0x6d2, 0x6cd, 0x6c8, 0x6c4, 0x6bf, 0x6ba,
	0x6b5, 0x6b1, 0x6ac, 0x6a8, 0x6a3, 0x69e, 0x69a, 0x695, 0x691, 0x68c, 0x688, 0x683, 0x67f, 0x67a, 0x676, 0x671,
	0x66d, 0x668, 0x664, 0x65f, 0x65b, 0x657, 0x652, 0x64e, 0x649, 0x645, 0x641, 0x63c, 0x638, 0x634, 0x630, 0x62b,
	0x627, 0x623, 0x61e, 0x61a, 0x616, 0x612, 0x60e, 0x609, 0x605, 0x601, 0x5fd, 0x5f9, 0x5f5, 0x5f0, 0x5ec, 0x5e8,
	0x5e4, 0x5e0, 0x5dc, 0x5d8, 0x5d4, 0x5d0, 0x5cc, 0x5c8, 0x5c4, 0x5c0, 0x5bc, 0x5b8, 0x5b4, 0x5b0, 0x5ac, 0x5a8,
	0x5a4, 0x5a0, 0x59c, 0x599, 0x595, 0x591, 0x58d, 0x589, 0x585, 0x581, 0x57e, 0x57a, 0x576, 0x572, 0x56f, 0x56b,
	0x567, 0x563, 0x560, 0x55c, 0x558, 0x554, 0x551, 0x54d, 0x549, 0x546, 0x542, 0x53e, 0x53b, 0x537, 0x534, 0x530,
	0x52c, 0x529, 0x525, 0x522, 0x51e, 0x51b, 0x517, 0x514, 0x510, 0x50c, 0x509, 0x506, 0x502, 0x4ff, 0x4fb, 0x4f8,
	0x4f4, 0x4f1, 0x4ed, 0x4ea, 0x4e7, 0x4e3, 0x4e0, 0x4dc, 0x4d9, 0x4d6, 0x4d2, 0x4cf, 0x4cc, 0x4c8, 0x4c5, 0x4c2,
	0x4be, 0x4bb, 0x4b8, 0x4b5, 0x4b1, 0x4ae, 0x4ab, 0x4a8, 0x4a4, 0x4a1, 0x49e, 0x49b, 0x498, 0x494, 0x491, 0x48e,
	0x48b, 0x488, 0x485, 0x482, 0x47e, 0x47b, 0x478, 0x475, 0x472, 0x46f, 0x46c, 0x469, 0x466, 0x463, 0x460, 0x45d,
	0x45a, 0x457, 0x454, 0x451, 0x44e, 0x44b, 0x448, 0x445, 0x442, 0x43f, 0x43c, 0x439, 0x436, 0x433, 0x430, 0x42d,
	0x42a, 0x428, 0x425, 0x422, 0x41f, 0x41c, 0x419, 0x416, 0x414, 0x411, 0x40e, 0x40b, 0x408, 0x406, 0x403, 0x400,
} );

static_assert ( logSinRom.size () == 256 && expRom.size () == 256 );

// Frequency multipliers, doubled so the first can be a half
static constexpr std::array<uint8_t, 16>	multipliers = { 1, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 20, 24, 24, 30, 30 };

static constexpr std::array<uint8_t, 16>	levelScales = { 0, 32, 40, 45, 48, 51, 53, 55, 56, 58, 59, 60, 61, 62, 63, 64 };
static constexpr std::array<uint8_t, 4>		levelScaleShifts = { 8, 1, 2, 0 };

// The decoder ignores some address bits, so the first channels answer more than once
static constexpr std::array<int8_t, 16>		latchMap = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, -1, -1, 0, 1 };

static constexpr uint8_t	keyChannel = 1 << 0;
static constexpr uint8_t	keyRhythm = 1 << 1;

// Operators of the rhythm section
static constexpr auto	bassDrumModulator = 12;
static constexpr auto	hihat = 13;
static constexpr auto	tom = 14;
static constexpr auto	bassDrumCarrier = 15;
static constexpr auto	snareDrum = 16;
static constexpr auto	cymbal = 17;

// Operators run in groups of six: the modulators of three channels, then their carriers
static constexpr int channelOf ( const int operatorNo )			{	return operatorNo / 6 * 3 + operatorNo % 3;	}
static constexpr int modulatorOf ( const int channelNo )		{	return channelNo / 3 * 6 + channelNo % 3;	}
static constexpr bool isCarrier ( const int operatorNo )		{	return operatorNo % 6 >= 3;					}
//-----------------------------------------------------------------------------

// All four waves with 1024 steps each: the attenuation, and the sign in the top bit
static constexpr auto	waves = []
{
	constexpr uint16_t	silence = 0x1000;
	constexpr uint16_t	negative = 0x8000;

	std::array<std::array<uint16_t, 1024>, 4>	table = {};

	for ( auto phase = size_t ( 0 ); phase < 1024; ++phase )
	{
		const auto	isSecondHalf = ( phase & 0x200 ) != 0;
		const auto	isFalling = ( phase & 0x100 ) != 0;
		const auto	quarter = logSinRom[ ( isFalling ? ~phase : phase ) & 0xFF ];

		table[ 0 ][ phase ] = uint16_t ( quarter | ( isSecondHalf ? negative : 0 ) );
		table[ 1 ][ phase ] = isSecondHalf ? silence : quarter;
		table[ 2 ][ phase ] = quarter;
		table[ 3 ][ phase ] = isFalling ? silence : quarter;
	}

	return table;
} ();
//-----------------------------------------------------------------------------

static sidinline int waveformOutput ( const int waveform, const int phase, const int attenuation ) noexcept
{
	const auto	step = int ( waves[ size_t ( waveform ) ][ size_t ( phase & 0x3FF ) ] );
	const auto	level = std::min ( ( step & 0x7FFF ) + ( attenuation << 3 ), 0x1FFF );
	const auto	size = ( expRom[ size_t ( level & 0xFF ) ] << 1 ) >> ( level >> 8 );

	return size ^ -( step >> 15 );
}
//-----------------------------------------------------------------------------

// The YM3014 takes a 10 bit mantissa and a 3 bit exponent
static int16_t dacOutput ( const int mix )
{
	const auto	sample = std::clamp<int> ( mix, INT16_MIN, INT16_MAX );
	const auto	lostBits = std::bit_width ( uint32_t ( sample < 0 ? ~sample : sample ) >> 9 );

	return int16_t ( sample >> lostBits << lostBits );
}
//-----------------------------------------------------------------------------

bool YM3812::Timer::clock () noexcept
{
	if ( ! running || ++count != 0 )
		return false;

	count = preset;
	expired |= ! masked;

	return true;
}
//-----------------------------------------------------------------------------

void YM3812::Timer::control ( const bool start, const bool mask ) noexcept
{
	if ( start && ! running )
		count = preset;

	running = start;
	masked = mask;
	expired &= mask;
}
//-----------------------------------------------------------------------------

void YM3812::reset () noexcept
{
	state = {};
	updateMixGains ();
}
//-----------------------------------------------------------------------------

uint8_t YM3812::readStatus () const noexcept
{
	// The YM3812 reads back two fixed bits, software tells it from the YM3526 by them
	constexpr auto	chipId = 0x06;

	return uint8_t ( chipId | ( state.timers[ 0 ].expired ? 0xC0 : 0 ) | ( state.timers[ 1 ].expired ? 0xA0 : 0 ) );
}
//-----------------------------------------------------------------------------

void YM3812::write ( const uint8_t reg, const uint8_t value ) noexcept
{
	// Sample playback writes thousands of frequencies per second, they only concern their own channel
	if ( const auto group = reg & 0xF0; reg != 0xBD && ( group == 0xA0 || group == 0xB0 ) )
	{
		writeFrequency ( reg, value );
		return;
	}

	wakeChannels ( allChannels, state.sampleCount );
	state.steady = 0;

	switch ( reg )
	{
		case 0x01:
			state.phaseHeld = value & 0x04;
			state.waveformSelect = value & 0x20;
			return;

		case 0x02:	state.timers[ 0 ].preset = value;		return;
		case 0x03:	state.timers[ 1 ].preset = value;		return;

		case 0x04:
			if ( value & 0x80 )
			{
				for ( auto& timer : state.timers )
					timer.expired = false;

				return;
			}
			state.timers[ 0 ].control ( value & 0x01, value & 0x40 );
			state.timers[ 1 ].control ( value & 0x02, value & 0x20 );
			return;

		case 0x08:
			state.noteSelect = value & 0x40;
			state.compositeSpeech = value & 0x80;
			return;

		case 0xBD:
			writeRhythm ( value );
			return;

		default:
			break;
	}

	// Per channel
	if ( ( reg & 0xF0 ) == 0xC0 )
	{
		const auto	latchNo = latchMap[ reg & 0x0F ];
		if ( latchNo < 0 )
			return;

		auto&		channel = state.channels[ size_t ( latchNo % numChannels ) ];
		const auto	feedback = value >> 1 & 7;

		channel.feedbackShift = uint8_t ( feedback ? 9 - feedback : 0 );
		channel.additive = value & 1;
		updateMixGains ();
		return;
	}

	// Per operator, with holes after every sixth
	const auto	offset = reg & 0x1F;
	if ( offset >= 0x18 || ( offset & 7 ) >= 6 )
		return;

	const auto	operatorNo = ( offset >> 3 ) * 6 + ( offset & 7 );
	auto&		op = state.operators[ size_t ( operatorNo ) ];

	switch ( reg & 0xE0 )
	{
		case 0x20:
			op.tremolo = value & 0x80 ? 0xFF : 0;
			op.vibrato = value & 0x40;
			op.sustained = value & 0x20;
			op.keyScaleRate = value & 0x10;
			op.multiplier = value & 0x0F;
			break;

		case 0x40:
			op.keyScaleLevel = value >> 6;
			op.totalLevel = value & 0x3F;
			break;

		case 0x60:
			op.attack = value >> 4;
			op.decay = value & 0x0F;
			break;

		case 0x80:
			op.sustainLevel = value >> 4;
			op.release = value & 0x0F;

			// The last step goes all the way down
			if ( op.sustainLevel == 0x0F )
				op.sustainLevel = 0x1F;
			break;

		case 0xE0:
			if ( state.waveformSelect )
				op.waveform = value & 3;
			break;

		default:
			break;
	}

	updateOperator ( operatorNo );
}
//-----------------------------------------------------------------------------

void YM3812::writeFrequency ( const uint8_t reg, const uint8_t value ) noexcept
{
	const auto	latchNo = latchMap[ reg & 0x0F ];
	if ( latchNo < 0 )
		return;

	wakeChannels ( 1u << latchNo % numChannels, state.sampleCount );

	auto&	latch = state.latches[ size_t ( latchNo ) ];

	if ( ( reg & 0xF0 ) == 0xA0 )
	{
		latch.hasLow = true;
		latch.low = value;
	}
	else
	{
		latch.hasHigh = true;
		latch.high = value;
	}
	state.hasLatched = true;
}
//-----------------------------------------------------------------------------

void YM3812::writeRhythm ( const uint8_t value ) noexcept
{
	state.deepTremolo = value & 0x80;
	state.deepVibrato = value & 0x40;
	state.rhythm = value & 0x20;
	updateMixGains ();
	updateVibratos ();

	auto setKey = [ this, value ] ( const int operatorNo, const int bit )
	{
		auto&	keys = state.operators[ size_t ( operatorNo ) ].keys;

		if ( state.rhythm && ( value & bit ) )
			keys |= keyRhythm;
		else
			keys &= ~keyRhythm;
	};

	setKey ( hihat, 0x01 );
	setKey ( cymbal, 0x02 );
	setKey ( tom, 0x04 );
	setKey ( snareDrum, 0x08 );
	setKey ( bassDrumModulator, 0x10 );
	setKey ( bassDrumCarrier, 0x10 );
}
//-----------------------------------------------------------------------------

void YM3812::updateFrequency ( const int channelNo ) noexcept
{
	auto&	channel = state.channels[ size_t ( channelNo ) ];

	channel.keyScale = uint8_t ( channel.block << 1 | ( channel.frequency >> ( state.noteSelect ? 8 : 9 ) & 1 ) );
	channel.levelScale = uint8_t ( std::max ( 0, levelScales[ channel.frequency >> 6 ] * 4 - ( 8 - channel.block ) * 32 ) );

	updateOperator ( modulatorOf ( channelNo ) );
	updateOperator ( modulatorOf ( channelNo ) + 3 );
}
//-----------------------------------------------------------------------------

static uint32_t phaseStep ( const int frequency, const int block, const int multiplier )
{
	return uint32_t ( ( ( frequency << block ) >> 1 ) * multipliers[ size_t ( multiplier ) ] ) >> 1;
}
//-----------------------------------------------------------------------------

// The vibrato moves the frequency up and down, the step follows it
void YM3812::updateVibrato ( Operator& op, const Channel& channel ) const noexcept
{
	op.vibratoStep = op.phaseStep;

	if ( ! op.vibrato || ! ( state.vibratoPos & 3 ) )
		return;

	const auto	range = ( channel.frequency >> 7 ) >> ( state.vibratoPos & 1 ) >> ( state.deepVibrato ? 0 : 1 );
	op.vibratoStep = phaseStep ( channel.frequency + ( state.vibratoPos & 4 ? -range : range ), channel.block, op.multiplier );
}
//-----------------------------------------------------------------------------

void YM3812::updateVibratos () noexcept
{
	for ( auto operatorNo = 0; operatorNo < numOperators; ++operatorNo )
		updateVibrato ( state.operators[ size_t ( operatorNo ) ], state.channels[ size_t ( channelOf ( operatorNo ) ) ] );
}
//-----------------------------------------------------------------------------

// Everything that only changes with a register, worked out once
void YM3812::updateOperator ( const int operatorNo ) noexcept
{
	auto&		op = state.operators[ size_t ( operatorNo ) ];
	const auto&	channel = state.channels[ size_t ( channelOf ( operatorNo ) ) ];

	op.phaseStep = phaseStep ( channel.frequency, channel.block, op.multiplier );
	updateVibrato ( op, channel );
	op.level = uint16_t ( ( op.totalLevel << 2 ) + ( channel.levelScale >> levelScaleShifts[ op.keyScaleLevel ] ) );

	auto scaled = [ &op, &channel ] ( const int rate ) -> uint8_t
	{
		if ( rate == 0 )
			return 0;

		// Past the end only the upper part stops, the lower two bits go on
		const auto	sum = rate * 4 + ( channel.keyScale >> ( op.keyScaleRate ? 0 : 2 ) );
		return uint8_t ( sum < 64 ? sum : 60 | ( sum & 3 ) );
	};

	op.rates[ size_t ( Stage::attack ) ] = scaled ( op.attack );
	op.rates[ size_t ( Stage::decay ) ] = scaled ( op.decay );
	op.rates[ size_t ( Stage::sustain ) ] = scaled ( op.sustained ? 0 : op.release );
	op.rates[ size_t ( Stage::release ) ] = scaled ( op.release );
}
//-----------------------------------------------------------------------------

void YM3812::updateMixGains () noexcept
{
	for ( auto operatorNo = 0; operatorNo < numOperators; ++operatorNo )
	{
		const auto	channelNo = channelOf ( operatorNo );

		auto&	gain = state.mixGains[ size_t ( operatorNo ) ];

		if ( state.rhythm && channelNo >= 6 )
			gain = operatorNo == bassDrumModulator ? 0 : 2;
		else
			gain = isCarrier ( operatorNo ) || state.channels[ size_t ( channelNo ) ].additive;
	}
}
//-----------------------------------------------------------------------------

void YM3812::applyLatch ( const int latchNo ) noexcept
{
	const auto	channelNo = latchNo % numChannels;

	auto&	latch = state.latches[ size_t ( latchNo ) ];
	auto&	channel = state.channels[ size_t ( channelNo ) ];

	if ( latch.hasLow )
	{
		channel.frequency = uint16_t ( ( channel.frequency & 0x300 ) | latch.low );
		updateFrequency ( channelNo );
	}

	if ( latch.hasHigh )
	{
		channel.frequency = uint16_t ( ( channel.frequency & 0xFF ) | ( latch.high & 3 ) << 8 );
		channel.block = latch.high >> 2 & 7;
		updateFrequency ( channelNo );

		const auto	modulator = modulatorOf ( channelNo );
		for ( const auto operatorNo : { modulator, modulator + 3 } )
		{
			auto&	keys = state.operators[ size_t ( operatorNo ) ].keys;

			if ( latch.high & 0x20 )
				keys |= keyChannel;
			else
				keys &= ~keyChannel;
		}
	}

	latch = {};
	state.steady &= ~( 0b1001u << modulatorOf ( channelNo ) );
}
//-----------------------------------------------------------------------------

// How far the envelope moves, as a power of two, 0 = it stays
int YM3812::envelopeStep ( const int rate ) const noexcept
{
	const auto	rateHigh = rate >> 2;
	const auto	rateLow = rate & 3;

	if ( rateHigh < 12 )
	{
		if ( ! state.envelopeTick || rate == 0 )
			return 0;

		switch ( rateHigh + state.envelopeShift )
		{
			case 12:	return 1;
			case 13:	return rateLow >> 1;
			case 14:	return rateLow & 1;
			default:	return 0;
		}
	}

	// Which of four steps get an extra push
	constexpr std::array<uint8_t, 4>	extraSteps = { 0b0000, 0b0001, 0b0101, 0b0111 };

	const auto	size = std::min ( ( rateHigh & 3 ) + ( extraSteps[ size_t ( rateLow ) ] >> state.envelopeStep & 1 ), 3 );
	return size ? size : int ( state.envelopeTick );
}
//-----------------------------------------------------------------------------

/**
* One sample of the envelope. When it's steady afterwards, it stays like that until the
* next step or register write
*
* @return true if a new note starts
*/
sidinline bool YM3812::clockEnvelope ( Operator& op ) const noexcept
{
	const auto	envelope = int ( op.envelope );
	const auto	stage = op.stage;
	const auto	isKeyOn = op.keys != 0 || state.compositeSpeechKey;
	const auto	isStarting = isKeyOn && stage == Stage::release;
	const auto	isSilent = ( envelope & 0x1F8 ) == 0x1F8;
	const auto	rate = int ( op.rates[ size_t ( isStarting ? Stage::attack : stage ) ] );

	op.isMuted = isSilent && ! isStarting && stage != Stage::attack;

	auto	next = op.isMuted ? 0x1FF : envelope;
	auto	nextStage = stage;

	if ( isStarting )
	{
		nextStage = Stage::attack;

		if ( rate >= 60 )
			next = 0;
	}
	else if ( stage == Stage::attack )
	{
		if ( envelope == 0 )
			nextStage = Stage::decay;
		else if ( isKeyOn && rate < 60 )
			if ( const auto size = envelopeStep ( rate ) )
				next += ~envelope >> ( 4 - size );
	}
	else if ( stage == Stage::decay && envelope >> 4 == op.sustainLevel )
	{
		nextStage = Stage::sustain;
	}
	else if ( ! isSilent )
	{
		if ( const auto size = envelopeStep ( rate ) )
			next += 1 << ( size - 1 );
	}

	op.envelope = uint16_t ( next & 0x1FF );
	op.stage = isKeyOn ? nextStage : Stage::release;
	op.isSteady = ! isStarting && op.stage == stage && op.envelope == envelope;
	op.envelopeRate = uint8_t ( rate >> 2 );

	return isStarting;
}
//-----------------------------------------------------------------------------

template <int operatorNo>
int YM3812::rhythmPhase ( const int phase ) noexcept
{
	auto bit = [ phase ] ( const int number ) { return ( phase >> number & 1 ) != 0; };

	if constexpr ( operatorNo == hihat )
	{
		state.hihatNoise = bit ( 2 ) != bit ( 7 );
		state.hihatBit3 = bit ( 3 );
		state.hihatBit8 = bit ( 8 );
	}

	if ( ! state.rhythm )
		return phase;

	if constexpr ( operatorNo == cymbal )
	{
		state.cymbalBit3 = bit ( 3 );
		state.cymbalBit5 = bit ( 5 );
	}

	const auto	metal = state.hihatNoise || state.hihatBit3 != state.cymbalBit5 || state.cymbalBit3 != state.cymbalBit5;

	// The noise moves on with every operator
	const auto	noise = ( state.noise >> operatorNo & 1 ) != 0;

	if constexpr ( operatorNo == hihat )
		return ( metal ? 0x200 : 0 ) | ( metal != noise ? 0xD0 : 0x34 );
	else if constexpr ( operatorNo == snareDrum )
		return ( state.hihatBit8 ? 0x200 : 0 ) | ( state.hihatBit8 != noise ? 0x100 : 0 );
	else if constexpr ( operatorNo == cymbal )
		return ( metal ? 0x200 : 0 ) | 0x100;
	else
		return phase;
}
//-----------------------------------------------------------------------------

sidinline int YM3812::feedbackOffset ( const Operator& modulator, const Channel& channel ) noexcept
{
	return channel.feedbackShift ? ( modulator.previousOut + modulator.out ) >> channel.feedbackShift : 0;
}
//-----------------------------------------------------------------------------

// All that's left of an idle operator is the sign of its wave
sidinline int16_t YM3812::idleOutput ( const Operator& op, const int phaseOffset ) noexcept
{
	constexpr auto	silent = 0x1FF;

	return int16_t ( waveformOutput ( op.waveform, int ( op.phase >> 9 & 0xFFFF ) + phaseOffset, silent ) );
}
//-----------------------------------------------------------------------------

// Of two idle operators nothing can be heard, only their phases go on
sidinline void YM3812::sleepIfIdle ( const int channelNo ) noexcept
{
	// The rhythm section reads the phases of the last two channels
	if ( state.hasLatched || state.compositeSpeechKey || ( state.rhythm && channelNo >= 7 ) )
		return;

	const auto&	modulator = state.operators[ size_t ( modulatorOf ( channelNo ) ) ];
	const auto&	carrier = state.operators[ size_t ( modulatorOf ( channelNo ) + 3 ) ];

	if ( ! modulator.isIdle () || ! carrier.isIdle () )
		return;

	// With a held phase the output depends on all the ones before, until it repeats itself
	if ( state.phaseHeld )
	{
		const auto&	channel = state.channels[ size_t ( channelNo ) ];
		const auto	hasSettled = modulator.previousOut == modulator.out
								&& idleOutput ( modulator, feedbackOffset ( modulator, channel ) ) == modulator.out
								&& idleOutput ( carrier, channel.additive ? 0 : modulator.out ) == carrier.out;
		if ( ! hasSettled )
			return;
	}

	state.asleep |= 1u << channelNo;
	state.asleepSince[ size_t ( channelNo ) ] = state.sampleCount + 1;
}
//-----------------------------------------------------------------------------

void YM3812::wakeChannels ( const uint32_t channels, const uint32_t nextSample ) noexcept
{
	for ( auto sleepers = state.asleep & channels; sleepers; sleepers &= sleepers - 1 )
	{
		const auto	channelNo = std::countr_zero ( sleepers );

		catchUp ( channelNo, nextSample - state.asleepSince[ size_t ( channelNo ) ] );
	}

	state.asleep &= ~channels;
}
//-----------------------------------------------------------------------------

/**
* Bring an idle channel to where it would be by now. Its operators only put out the sign
* of the wave, and that depends on nothing older than the last few samples
*/
void YM3812::catchUp ( const int channelNo, const uint32_t samples ) noexcept
{
	constexpr auto	replayed = 8u;

	const auto&	channel = state.channels[ size_t ( channelNo ) ];
	auto&		modulator = state.operators[ size_t ( modulatorOf ( channelNo ) ) ];
	auto&		carrier = state.operators[ size_t ( modulatorOf ( channelNo ) + 3 ) ];

	// Held, it stays at the first step
	const auto	stepMask = state.phaseHeld ? 0u : ~0u;

	auto clockIdle = [ stepMask ] ( Operator& op, const int phaseOffset )
	{
		op.previousOut = op.out;
		op.out = idleOutput ( op, phaseOffset );
		op.phase += op.vibratoStep & stepMask;
	};

	const auto	skipped = samples - std::min ( samples, replayed );
	modulator.phase += skipped * ( modulator.vibratoStep & stepMask );
	carrier.phase += skipped * ( carrier.vibratoStep & stepMask );

	for ( auto i = skipped; i < samples; ++i )
	{
		clockIdle ( modulator, feedbackOffset ( modulator, channel ) );
		clockIdle ( carrier, channel.additive ? 0 : modulator.out );
	}
}
//-----------------------------------------------------------------------------

/**
* @return what the operator adds to the mix, before its gain
*/
template <int operatorNo>
sidinline int YM3812::clockOperator () noexcept
{
	if ( state.asleep >> channelOf ( operatorNo ) & 1 )
		return 0;

	auto&		op = state.operators[ size_t ( operatorNo ) ];
	const auto&	channel = state.channels[ size_t ( channelOf ( operatorNo ) ) ];

	// The rhythm section's last two channels are four separate operators
	auto	phaseOffset = 0;
	if ( channelOf ( operatorNo ) < 7 || ! state.rhythm )
	{
		if constexpr ( isCarrier ( operatorNo ) )
			phaseOffset = channel.additive ? 0 : state.operators[ size_t ( operatorNo - 3 ) ].out;
		else
			phaseOffset = feedbackOffset ( op, channel );
	}
	op.previousOut = op.out;

	const auto	envelope = int ( op.envelope );
	auto		isStarting = false;

	if ( ! ( state.steady >> operatorNo & 1 ) || ( state.movingRates >> op.envelopeRate & 1 ) )
	{
		isStarting = clockEnvelope ( op );
		state.steady = ( state.steady & ~( 1u << operatorNo ) ) | uint32_t ( op.isSteady ) << operatorNo;
	}

	//
	// Phase
	//
	auto	phase = int ( op.phase >> 9 & 0xFFFF );
	op.phase = ( isStarting || state.phaseHeld ? 0 : op.phase ) + op.vibratoStep;

	if constexpr ( operatorNo >= hihat )
		phase = rhythmPhase<operatorNo> ( phase );

	const auto	attenuation = envelope + op.level + ( state.tremolo & op.tremolo );
	const auto	out = int16_t ( waveformOutput ( op.waveform, phase + phaseOffset, attenuation ) );

	op.out = out;

	if constexpr ( isCarrier ( operatorNo ) )
		if ( op.isIdle () )
			sleepIfIdle ( channelOf ( operatorNo ) );

	return op.isMuted ? 0 : out;
}
//-----------------------------------------------------------------------------

template <int operatorNo>
sidinline int YM3812::clockAndMix () noexcept
{
	const auto	level = clockOperator<operatorNo> ();

	if constexpr ( operatorNo < numLatches )
		if ( state.hasLatched ) [[ unlikely ]]
			applyLatch ( operatorNo );

	return level * state.mixGains[ size_t ( operatorNo ) ];
}
//-----------------------------------------------------------------------------

FmVoices YM3812::getVoices () const noexcept
{
	FmVoices	voices;

	// In steps of 0.1875 dB
	auto attenuation = [] ( const Operator& op ) { return op.envelope + op.level; };

	for ( auto channelNo = 0; auto& voice : voices )
	{
		const auto&	modulator = state.operators[ size_t ( modulatorOf ( channelNo ) ) ];
		const auto&	carrier = state.operators[ size_t ( modulatorOf ( channelNo ) + 3 ) ];

		const auto	hasTwoDrums = state.rhythm && channelNo >= 7;
		const auto&	op = hasTwoDrums && attenuation ( modulator ) < attenuation ( carrier ) ? modulator : carrier;

		voice.phaseStep = op.phaseStep;
		voice.isDrum = state.rhythm && channelNo >= 6;
		voice.volume = uint32_t ( 0xFF - std::min ( attenuation ( op ), 0xFF ) );

		++channelNo;
	}

	return voices;
}
//-----------------------------------------------------------------------------

// A 23 bit shift register that moves on by one per operator, here nine at a time
void YM3812::clockNoise () noexcept
{
	for ( auto i = 0; i < numOperators / 9; ++i )
		state.noise = state.noise >> 9 | ( ( state.noise >> 14 ^ state.noise ) & 0x1FF ) << 14;
}
//-----------------------------------------------------------------------------

void YM3812::clockLfos () noexcept
{
	constexpr auto	tremoloLength = 210;

	if ( ( state.sampleCount & 0x3F ) == 0x3F )
		state.tremoloPos = uint8_t ( ( state.tremoloPos + 1 ) % tremoloLength );

	const auto	triangle = std::min<int> ( state.tremoloPos, tremoloLength - state.tremoloPos );
	state.tremolo = uint8_t ( triangle >> ( state.deepTremolo ? 2 : 4 ) );

	if ( ( state.sampleCount & 0x3FF ) == 0x3FF )
	{
		wakeChannels ( allChannels, state.sampleCount + 1 );
		state.vibratoPos = ( state.vibratoPos + 1 ) & 7;
		updateVibratos ();
	}
}
//-----------------------------------------------------------------------------

void YM3812::clockEnvelopeCounter () noexcept
{
	if ( state.envelopeTick )
	{
		const auto	zeros = std::countr_zero ( state.envelopeCount );

		state.envelopeShift = uint8_t ( zeros > 12 ? 0 : zeros + 1 );
		state.envelopeStep = state.envelopeCount & 3;

		// An 18 bit counter that feeds its carry back in one tick later
		state.envelopeCount += 1 + state.envelopeCarry;
		state.envelopeCarry = state.envelopeCount == 0x40000;
		state.envelopeCount &= 0x3FFFF;
	}

	state.envelopeTick = ! state.envelopeTick;

	// The slow rates only move in the samples where envelopeStep () finds them
	constexpr auto	fastRates = 0xF000u;
	state.movingRates = fastRates | ( state.envelopeTick ? ( 0x7000u >> state.envelopeShift ) & 0x0FFF : 0 );
}
//-----------------------------------------------------------------------------

int16_t YM3812::clock () noexcept
{
	const auto	sample = dacOutput ( state.mix );

	// The chip sums up its output before it gets to the last three operators, so those count in the next sample
	constexpr auto	operatorsBeforeMix = numOperators - numLateOperators;

	auto	mix = 0;
	for ( auto i = size_t ( 0 ); i < numLateOperators; ++i )
		mix += state.lateLevels[ i ] * state.mixGains[ operatorsBeforeMix + i ];

	// Unrolled, each operator compiles into code of its own without any checks for its position
	[ & ]<int... operatorNo> ( std::integer_sequence<int, operatorNo...> ) sidinline_lambda
	{
		( ( mix += clockAndMix<operatorNo> () ), ... );
	} ( std::make_integer_sequence<int, operatorsBeforeMix> () );

	state.mix = mix;
	state.lateLevels = { clockOperator<operatorsBeforeMix> (), clockOperator<operatorsBeforeMix + 1> (), clockOperator<operatorsBeforeMix + 2> () };
	state.hasLatched = false;
	clockNoise ();

	// The timers count in steps of 80 and 320 us
	if ( state.compositeSpeechKey ) [[ unlikely ]]
	{
		state.compositeSpeechKey = false;
		state.steady = 0;
	}

	if ( ( state.sampleCount & 0x03 ) == 0x03 && state.timers[ 0 ].clock () )
		state.compositeSpeechKey = state.compositeSpeech;

	if ( state.compositeSpeechKey ) [[ unlikely ]]
	{
		wakeChannels ( allChannels, state.sampleCount + 1 );
		state.steady = 0;
	}

	if ( ( state.sampleCount & 0x0F ) == 0x0F )
		[[ maybe_unused ]] const auto	hasExpired = state.timers[ 1 ].clock ();

	clockLfos ();
	++state.sampleCount;
	clockEnvelopeCounter ();

	return sample;
}
//-----------------------------------------------------------------------------

}
