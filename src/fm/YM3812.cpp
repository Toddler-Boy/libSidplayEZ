/*
* This file is part of libUltraSID
*
* Copyright 2026 Michael Hartmann
* Based on Nuked OPL2 Lite, Copyright 2026 Nuke.YKT (LGPL 2.1 or later)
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

#include "YM3812.h"

#include <algorithm>
#include <bit>
#include <functional>
#include <utility>

namespace libUltraSID::fm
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

static constexpr auto	tremoloLength = 210;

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
[[ nodiscard ]] static constexpr int channelOf ( const int operatorNo ) noexcept	{	return operatorNo / 6 * 3 + operatorNo % 3;	}
[[ nodiscard ]] static constexpr int modulatorOf ( const int channelNo ) noexcept	{	return channelNo / 3 * 6 + channelNo % 3;	}
[[ nodiscard ]] static constexpr bool isCarrier ( const int operatorNo ) noexcept	{	return operatorNo % 6 >= 3;	}
//-----------------------------------------------------------------------------

// From this attenuation on nothing is left but the sign. Both the wave and what gets added to it stop here
static constexpr auto	silent = 12 << 8;

// The outputs for all attenuations, first the positive ones and then the negative ones
static constexpr auto	numLevels = 2 * silent + 1;

static constexpr auto	outputs = []
{
	std::array<int16_t, 2 * numLevels>	table = {};

	for ( auto level = 0; level < numLevels; ++level )
	{
		const auto	size = ( expRom[ size_t ( level & 0xFF ) ] << 1 ) >> ( level >> 8 );

		table[ size_t ( level ) ] = int16_t ( size );
		table[ size_t ( level + numLevels ) ] = int16_t ( ~size );
	}

	return table;
} ();
//-----------------------------------------------------------------------------

// All four waves with 1024 steps each, as positions in the table above
static constexpr auto	waves = []
{
	std::array<std::array<uint16_t, 1024>, 4>	table = {};

	for ( auto phase = size_t ( 0 ); phase < 1024; ++phase )
	{
		const auto	isSecondHalf = ( phase & 0x200 ) != 0;
		const auto	isFalling = ( phase & 0x100 ) != 0;
		const auto	quarter = logSinRom[ ( isFalling ? ~phase : phase ) & 0xFF ];

		table[ 0 ][ phase ] = uint16_t ( quarter + ( isSecondHalf ? numLevels : 0 ) );
		table[ 1 ][ phase ] = isSecondHalf ? silent : quarter;
		table[ 2 ][ phase ] = quarter;
		table[ 3 ][ phase ] = isFalling ? silent : quarter;
	}

	return table;
} ();
//-----------------------------------------------------------------------------

// The outputs with this attenuation, in the envelope's steps
[[ nodiscard ]] static sidinline const int16_t* outputsAt ( const int attenuation ) noexcept
{
	return outputs.data () + std::min ( attenuation << 3, silent );
}
//-----------------------------------------------------------------------------

[[ nodiscard ]] static sidinline int waveformOutput ( const uint16_t* const wave, const int16_t* const levels, const uint32_t phase ) noexcept
{
	return levels[ wave[ phase & 0x3FF ] ];
}
//-----------------------------------------------------------------------------

// The YM3014 takes a 10 bit mantissa and a 3 bit exponent
[[ nodiscard ]] static sidinline int dacOutput ( const int mix ) noexcept
{
	const auto	sample = std::clamp<int> ( mix, INT16_MIN, INT16_MAX );

	// All bits up to the highest one that doesn't fit
	auto	lost = ( sample ^ sample >> 31 ) >> 9;
	lost |= lost >> 1;
	lost |= lost >> 2;
	lost |= lost >> 4;

	return sample & ~lost;
}
//-----------------------------------------------------------------------------

bool YM3812::Timer::clock ( const uint32_t ticks ) noexcept
{
	constexpr auto	range = 0x100u;

	if ( ! running )
		return false;

	const auto	total = count + ticks;
	if ( total < range )
	{
		count = uint8_t ( total );
		return false;
	}

	count = uint8_t ( preset + ( total - range ) % ( range - preset ) );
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

	switch ( reg )
	{
		case 0x01:
			wakeChannels ( allChannels, state.sampleCount );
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

		wakeChannels ( 1u << latchNo % numChannels, state.sampleCount );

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

	wakeChannels ( 1u << channelOf ( operatorNo ), state.sampleCount );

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

	updatePitch ( operatorNo );
	updateRates ( operatorNo );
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
	state.latched |= 1u << latchNo;
}
//-----------------------------------------------------------------------------

void YM3812::writeRhythm ( const uint8_t value ) noexcept
{
	wakeChannels ( allChannels, state.sampleCount );
	state.steady = 0;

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
	auto&		channel = state.channels[ size_t ( channelNo ) ];
	const auto	modulator = modulatorOf ( channelNo );

	channel.levelScale = uint8_t ( std::max ( 0, levelScales[ channel.frequency >> 6 ] * 4 - ( 8 - channel.block ) * 32 ) );

	// Sample playback only changes the lower bits, those don't get this far
	const auto	keyScale = uint8_t ( channel.block << 1 | ( channel.frequency >> ( state.noteSelect ? 8 : 9 ) & 1 ) );
	const auto	hasNewRates = keyScale != channel.keyScale;
	channel.keyScale = keyScale;

	for ( const auto operatorNo : { modulator, modulator + 3 } )
	{
		updatePitch ( operatorNo );

		if ( hasNewRates )
			updateRates ( operatorNo );
	}
}
//-----------------------------------------------------------------------------

[[ nodiscard ]] static uint32_t phaseStep ( const int frequency, const int block, const int multiplier ) noexcept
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

// What only changes with a register is worked out once: the phase step and the level
void YM3812::updatePitch ( const int operatorNo ) noexcept
{
	auto&		op = state.operators[ size_t ( operatorNo ) ];
	const auto&	channel = state.channels[ size_t ( channelOf ( operatorNo ) ) ];

	op.phaseStep = phaseStep ( channel.frequency, channel.block, op.multiplier );
	updateVibrato ( op, channel );
	op.level = uint16_t ( ( op.totalLevel << 2 ) + ( channel.levelScale >> levelScaleShifts[ op.keyScaleLevel ] ) );
}
//-----------------------------------------------------------------------------

void YM3812::updateRates ( const int operatorNo ) noexcept
{
	auto&		op = state.operators[ size_t ( operatorNo ) ];
	const auto&	channel = state.channels[ size_t ( channelOf ( operatorNo ) ) ];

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

	state.steady &= ~( 1u << operatorNo );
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
		channel.frequency = uint16_t ( ( channel.frequency & 0x300 ) | latch.low );

	if ( latch.hasHigh )
	{
		channel.frequency = uint16_t ( ( channel.frequency & 0xFF ) | ( latch.high & 3 ) << 8 );
		channel.block = latch.high >> 2 & 7;

		const auto	modulator = modulatorOf ( channelNo );
		for ( const auto operatorNo : { modulator, modulator + 3 } )
		{
			auto&	keys = state.operators[ size_t ( operatorNo ) ].keys;

			if ( latch.high & 0x20 )
				keys |= keyChannel;
			else
				keys &= ~keyChannel;
		}

		state.steady &= ~( 0b1001u << modulator );
	}

	updateFrequency ( channelNo );

	latch = {};
	state.latched &= ~( 1u << latchNo );
}
//-----------------------------------------------------------------------------

// How far the envelope moves, as a power of two, 0 = it stays
int YM3812::envelopeStep ( const int rate, const EnvelopeClock clock ) noexcept
{
	const auto	rateHigh = rate >> 2;
	const auto	rateLow = rate & 3;

	if ( rateHigh < 12 )
	{
		if ( ! clock.isTick || rate == 0 )
			return 0;

		switch ( rateHigh + clock.shift )
		{
			case 12:	return 1;
			case 13:	return rateLow >> 1;
			case 14:	return rateLow & 1;
			default:	return 0;
		}
	}

	// Which of four steps get an extra push
	constexpr std::array<uint8_t, 4>	extraSteps = { 0b0000, 0b0001, 0b0101, 0b0111 };

	const auto	size = std::min ( ( rateHigh & 3 ) + ( extraSteps[ size_t ( rateLow ) ] >> clock.step & 1 ), 3 );
	return size ? size : int ( clock.isTick );
}
//-----------------------------------------------------------------------------

/**
* One sample of the envelope. When it's steady afterwards, it stays like that until the
* next step or register write
*
* @return true if a new note starts
*/
sidinline bool YM3812::clockEnvelope ( Operator& op, const EnvelopeClock clock ) const noexcept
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
			if ( const auto size = envelopeStep ( rate, clock ) )
				next += ~envelope >> ( 4 - size );
	}
	else if ( stage == Stage::decay && envelope >> 4 == op.sustainLevel )
	{
		nextStage = Stage::sustain;
	}
	else if ( ! isSilent )
	{
		if ( const auto size = envelopeStep ( rate, clock ) )
			next += 1 << ( size - 1 );
	}

	op.envelope = uint16_t ( next & 0x1FF );
	op.stage = isKeyOn ? nextStage : Stage::release;

	const auto	reachesEnd = ( stage == Stage::attack && op.envelope == 0 )
							|| ( stage == Stage::decay && op.envelope >> 4 == op.sustainLevel )
							|| ( stage != Stage::attack && ( op.envelope & 0x1F8 ) == 0x1F8 && ! op.isMuted );
	op.isSteady = ! isStarting && op.stage == stage && ! reachesEnd;
	op.envelopeRate = op.isMuted || rate == 0 ? noRate : uint8_t ( rate >> 2 );

	return isStarting;
}
//-----------------------------------------------------------------------------

// The hi-hat's and the cymbal's phases go into three of the four drums, the noise into two
template <int operatorNo>
sidinline uint32_t YM3812::drumPhase ( const uint32_t phase ) noexcept
{
	auto bit = [ phase ] ( const int number )	{	return ( phase >> number & 1 ) != 0;	};

	if constexpr ( operatorNo == hihat )
	{
		state.hihatNoise = bit ( 2 ) != bit ( 7 );
		state.hihatBit3 = bit ( 3 );
		state.hihatBit8 = bit ( 8 );
	}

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
	return int16_t ( waveformOutput ( waves[ op.waveform ].data (), outputsAt ( 0x1FF ), ( op.phase >> 9 ) + uint32_t ( phaseOffset ) ) );
}
//-----------------------------------------------------------------------------

// Of two idle operators nothing can be heard, only their phases go on
bool YM3812::sleepIfIdle ( const int channelNo ) noexcept
{
	if ( state.compositeSpeechKey )
		return false;

	const auto&	modulator = state.operators[ size_t ( modulatorOf ( channelNo ) ) ];
	const auto&	carrier = state.operators[ size_t ( modulatorOf ( channelNo ) + 3 ) ];

	if ( ! modulator.isIdle () || ! carrier.isIdle () )
		return false;

	// With a held phase the feedback depends on all the outputs before, until it repeats itself
	if ( state.phaseHeld )
	{
		const auto	hasSettled = modulator.phase == modulator.vibratoStep && carrier.phase == carrier.vibratoStep
								&& modulator.previousOut == modulator.out
								&& idleOutput ( modulator, feedbackOffset ( modulator, state.channels[ size_t ( channelNo ) ] ) ) == modulator.out;
		if ( ! hasSettled )
			return false;
	}

	state.asleep |= 1u << channelNo;
	state.asleepSince[ size_t ( channelNo ) ] = state.sampleCount;

	return true;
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
* Brings an idle channel to where it would be by now. Its modulator only puts out the sign
* of the wave, and that depends on nothing older than the last few samples
*/
void YM3812::catchUp ( const int channelNo, const uint32_t samples ) noexcept
{
	// Held, they stay at the first step
	if ( state.phaseHeld )
		return;

	constexpr auto	replayed = 8u;

	const auto&	channel = state.channels[ size_t ( channelNo ) ];
	auto&		modulator = state.operators[ size_t ( modulatorOf ( channelNo ) ) ];
	auto&		carrier = state.operators[ size_t ( modulatorOf ( channelNo ) + 3 ) ];

	const auto	skipped = samples - std::min ( samples, replayed );

	modulator.phase += skipped * modulator.vibratoStep;
	carrier.phase += samples * carrier.vibratoStep;

	for ( auto i = skipped; i < samples; ++i )
	{
		const auto	out = idleOutput ( modulator, feedbackOffset ( modulator, channel ) );

		modulator.previousOut = modulator.out;
		modulator.out = out;
		modulator.phase += modulator.vibratoStep;
	}
}
//-----------------------------------------------------------------------------

// One sample of one operator, with everything that can happen
template <typename Fn>
sidinline void YM3812::clockOperator ( const Block& block, const int i, const int operatorNo, const int phaseOffset, Fn&& changePhase ) noexcept
{
	auto&	op = state.operators[ size_t ( operatorNo ) ];

	const auto	envelope = int ( op.envelope );
	auto		isStarting = false;

	if ( ! ( state.steady >> operatorNo & 1 ) || ( block.moves[ op.envelopeRate ] >> i & 1 ) )
	{
		isStarting = clockEnvelope ( op, block.clocks[ size_t ( i ) ] );
		state.steady = ( state.steady & ~( 1u << operatorNo ) ) | uint32_t ( op.isSteady ) << operatorNo;
	}

	const auto	phase = changePhase ( op.phase >> 9 );
	op.phase = ( isStarting || state.phaseHeld ? 0 : op.phase ) + op.vibratoStep;

	op.previousOut = op.out;
	op.out = int16_t ( waveformOutput ( waves[ op.waveform ].data (), outputsAt ( envelope + op.level + ( state.tremolo & op.tremolo ) ), phase + uint32_t ( phaseOffset ) ) );
}
//-----------------------------------------------------------------------------

sidinline void YM3812::clockModulator ( const Block& block, const int i, const int channelNo ) noexcept
{
	const auto	operatorNo = modulatorOf ( channelNo );

	clockOperator ( block, i, operatorNo, feedbackOffset ( state.operators[ size_t ( operatorNo ) ], state.channels[ size_t ( channelNo ) ] ), std::identity () );
}
//-----------------------------------------------------------------------------

sidinline void YM3812::clockCarrier ( const Block& block, const int i, const int channelNo ) noexcept
{
	const auto	operatorNo = modulatorOf ( channelNo );
	const auto	phaseOffset = state.channels[ size_t ( channelNo ) ].additive ? 0 : state.operators[ size_t ( operatorNo ) ].out;

	clockOperator ( block, i, operatorNo + 3, phaseOffset, std::identity () );
}
//-----------------------------------------------------------------------------

sidinline void YM3812::addToMix ( Block& block, const int i, const int operatorNo ) const noexcept
{
	const auto	isLate = operatorNo >= numOperators - numLateOperators;

	block.mix[ size_t ( i + isLate ) ] += state.operators[ size_t ( operatorNo ) ].audibleOut () * state.mixGains[ size_t ( operatorNo ) ];
}
//-----------------------------------------------------------------------------

// How many samples from here on the envelope stands still
sidinline int YM3812::steadySamples ( const Block& block, const int i, const int operatorNo ) const noexcept
{
	const auto&	op = state.operators[ size_t ( operatorNo ) ];

	// A held phase gets to its first step in one sample, from there on it stands still, too
	if ( ! ( state.steady >> operatorNo & 1 ) || ( state.phaseHeld && op.phase != op.vibratoStep ) )
		return 0;

	const auto	moves = block.moves[ op.envelopeRate ] >> i;
	return moves ? std::countr_zero ( moves ) : maxBlock;
}
//-----------------------------------------------------------------------------

/**
* Samples in which no envelope moves. Several channels take turns: while one waits for its own
* feedback, the CPU works on the next
*/
template <bool hasFeedback, bool isAdditive, size_t count>
sidinline void YM3812::playSteady ( Block& block, const int* const channelNos, const int start, const int end ) noexcept
{
	struct Voice
	{
		uint32_t		modulatorPhase, carrierPhase;
		int				out, previousOut, carrierOut;

		// These stay the same
		uint32_t		modulatorStep, carrierStep;
		const uint16_t*	modulatorWave;
		const uint16_t*	carrierWave;
		const int16_t*	modulatorLevels;
		const int16_t*	carrierLevels;
		int				modulatorGain, carrierGain;
		int				feedbackShift;
		int*			carrierMix;
	};

	auto levels = [ this ] ( const Operator& op )	{	return outputsAt ( op.envelope + op.level + ( state.tremolo & op.tremolo ) );	};
	auto step = [ this ] ( const Operator& op )		{	return state.phaseHeld ? 0 : op.vibratoStep;	};

	std::array<Voice, count>	voices;

	for ( auto k = size_t ( 0 ); k < count; ++k )
	{
		const auto	modulatorNo = size_t ( modulatorOf ( channelNos[ k ] ) );
		const auto&	modulator = state.operators[ modulatorNo ];
		const auto&	carrier = state.operators[ modulatorNo + 3 ];
		const auto	isLate = modulatorNo + 3 >= numOperators - numLateOperators;

		voices[ k ] = {
			.modulatorPhase = modulator.phase,
			.carrierPhase = carrier.phase,
			.out = modulator.out,
			.previousOut = modulator.previousOut,
			.carrierOut = carrier.out,
			.modulatorStep = step ( modulator ),
			.carrierStep = step ( carrier ),
			.modulatorWave = waves[ modulator.waveform ].data (),
			.carrierWave = waves[ carrier.waveform ].data (),
			.modulatorLevels = levels ( modulator ),
			.carrierLevels = levels ( carrier ),
			.modulatorGain = modulator.isMuted ? 0 : state.mixGains[ modulatorNo ],
			.carrierGain = carrier.isMuted ? 0 : state.mixGains[ modulatorNo + 3 ],
			.feedbackShift = state.channels[ size_t ( channelNos[ k ] ) ].feedbackShift,
			.carrierMix = block.mix.data () + isLate
		};
	}

	auto playSample = [ & ] ( Voice& voice, const int i ) sidinline_lambda
	{
		auto	phase = voice.modulatorPhase >> 9;
		if constexpr ( hasFeedback )
			phase += uint32_t ( ( voice.previousOut + voice.out ) >> voice.feedbackShift );

		voice.previousOut = voice.out;
		voice.out = waveformOutput ( voice.modulatorWave, voice.modulatorLevels, phase );
		voice.modulatorPhase += voice.modulatorStep;

		auto	carrierPhase = voice.carrierPhase >> 9;
		if constexpr ( isAdditive )
			block.mix[ size_t ( i ) ] += voice.out * voice.modulatorGain;
		else
			carrierPhase += uint32_t ( voice.out );

		voice.carrierOut = waveformOutput ( voice.carrierWave, voice.carrierLevels, carrierPhase );
		voice.carrierPhase += voice.carrierStep;
		voice.carrierMix[ i ] += voice.carrierOut * voice.carrierGain;
	};

	for ( auto i = start; i < end; ++i )
		[ & ]<size_t... k> ( std::index_sequence<k...> ) sidinline_lambda
		{
			( playSample ( voices[ k ], i ), ... );
		} ( std::make_index_sequence<count> () );

	for ( auto k = size_t ( 0 ); k < count; ++k )
	{
		const auto	modulatorNo = size_t ( modulatorOf ( channelNos[ k ] ) );
		auto&		modulator = state.operators[ modulatorNo ];
		auto&		carrier = state.operators[ modulatorNo + 3 ];

		modulator.phase = voices[ k ].modulatorPhase;
		modulator.out = int16_t ( voices[ k ].out );
		modulator.previousOut = int16_t ( voices[ k ].previousOut );

		carrier.phase = voices[ k ].carrierPhase;
		carrier.out = int16_t ( voices[ k ].carrierOut );
	}
}
//-----------------------------------------------------------------------------

template <bool hasFeedback, bool isAdditive, size_t count>
void YM3812::playGroup ( Block& block, const int* const channelNos, int i ) noexcept
{
	while ( i < block.length )
	{
		auto	steady = block.length - i;
		for ( auto k = size_t ( 0 ); k < count; ++k )
			for ( const auto operatorNo : { modulatorOf ( channelNos[ k ] ), modulatorOf ( channelNos[ k ] ) + 3 } )
				steady = std::min ( steady, steadySamples ( block, i, operatorNo ) );

		if ( steady )
		{
			playSteady<hasFeedback, isAdditive, count> ( block, channelNos, i, i + steady );
			i += steady;
			continue;
		}

		for ( auto k = size_t ( 0 ); k < count; ++k )
		{
			const auto	channelNo = channelNos[ k ];

			clockModulator ( block, i, channelNo );
			clockCarrier ( block, i, channelNo );
			addToMix ( block, i, modulatorOf ( channelNo ) );
			addToMix ( block, i, modulatorOf ( channelNo ) + 3 );
		}
		++i;
	}
}
//-----------------------------------------------------------------------------

void YM3812::playChannels ( Block& block, const ChannelList& list, const int start ) noexcept
{
	auto play = [ & ]<bool hasFeedback, bool isAdditive> ()
	{
		auto	i = size_t ( 0 );

		if constexpr ( hasFeedback )
			for ( ; i + 2 <= list.count; i += 2 )
				playGroup<hasFeedback, isAdditive, 2> ( block, &list.channelNos[ i ], start );

		for ( ; i < list.count; ++i )
			playGroup<hasFeedback, isAdditive, 1> ( block, &list.channelNos[ i ], start );
	};

	if ( list.count == 0 )
		return;

	const auto&	channel = state.channels[ size_t ( list.channelNos[ 0 ] ) ];

	if ( channel.feedbackShift )
		channel.additive ? play.template operator()<true, true> () : play.template operator()<true, false> ();
	else
		channel.additive ? play.template operator()<false, true> () : play.template operator()<false, false> ();
}
//-----------------------------------------------------------------------------

// The last two channels of the rhythm section are four separate operators
void YM3812::playDrums ( Block& block ) noexcept
{
	catchUpNoise ();

	for ( auto i = 0; i < block.length; ++i )
	{
		[ & ]<int... operatorNo> ( std::integer_sequence<int, operatorNo...> ) sidinline_lambda
		{
			( ( clockOperator ( block, i, operatorNo, 0, [ this ] ( const uint32_t phase ) sidinline_lambda { return drumPhase<operatorNo> ( phase ); } ), addToMix ( block, i, operatorNo ) ), ... );
		} ( std::integer_sequence<int, hihat, tom, snareDrum, cymbal> () );

		clockNoise ();
	}
}
//-----------------------------------------------------------------------------

Voices YM3812::getVoices () const noexcept
{
	Voices	voices;

	// In steps of 0.1875 dB
	auto attenuation = [] ( const Operator& op )	{	return op.envelope + op.level;	};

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
sidinline void YM3812::clockNoise () noexcept
{
	for ( auto i = 0; i < numOperators / 9; ++i )
		state.noise = state.noise >> 9 | ( ( state.noise >> 14 ^ state.noise ) & 0x1FF ) << 14;
}
//-----------------------------------------------------------------------------

// Only the drums use it, without them it stands still
void YM3812::catchUpNoise () noexcept
{
	// After as many samples it's back at the same bits
	constexpr auto	period = ( 1u << 23 ) - 1;

	for ( auto i = state.missedNoise % period; i > 0; --i )
		clockNoise ();

	state.missedNoise = 0;
}
//-----------------------------------------------------------------------------

uint8_t YM3812::getTremolo () const noexcept
{
	const auto	triangle = std::min<int> ( state.tremoloPos, tremoloLength - state.tremoloPos );

	return uint8_t ( triangle >> ( state.deepTremolo ? 2 : 4 ) );
}
//-----------------------------------------------------------------------------

// At the end of a block
void YM3812::clockLfos () noexcept
{
	if ( ( state.sampleCount & 0x3F ) == 0 )
		state.tremoloPos = uint8_t ( ( state.tremoloPos + 1 ) % tremoloLength );

	state.tremolo = getTremolo ();

	if ( ( state.sampleCount & 0x3FF ) == 0 )
	{
		wakeChannels ( allChannels, state.sampleCount );
		state.vibratoPos = ( state.vibratoPos + 1 ) & 7;
		updateVibratos ();
	}
}
//-----------------------------------------------------------------------------

// The envelopes' common counter for a whole block, and when the envelopes with each rate can move
void YM3812::clockEnvelopeCounter ( Block& block ) noexcept
{
	auto&	clock = state.envelopeClock;

	// The samples with a tick, one bit each, by the clock's shift
	std::array<uint64_t, 16>	ticks = {};

	auto	i = 0;
	if ( ! clock.isTick )
		block.clocks[ size_t ( i++ ) ] = clock;

	for ( ; i < block.length; i += 2 )
	{
		block.clocks[ size_t ( i ) ] = { true, clock.shift, clock.step };
		ticks[ clock.shift ] |= uint64_t ( 1 ) << i;

		const auto	zeros = std::countr_zero ( state.envelopeCount );

		clock.shift = uint8_t ( zeros > 12 ? 0 : zeros + 1 );
		clock.step = state.envelopeCount & 3;

		// An 18 bit counter that feeds its carry back in one tick later
		state.envelopeCount += 1 + state.envelopeCarry;
		state.envelopeCarry = state.envelopeCount == 0x40000;
		state.envelopeCount &= 0x3FFFF;

		block.clocks[ size_t ( i + 1 ) ] = { false, clock.shift, clock.step };
	}

	clock.isTick = i == block.length;

	// Where envelopeStep () lets the slow rates move, the fast ones can always do
	ticks[ 0 ] = 0;

	for ( auto rate = size_t ( 0 ); rate < 12; ++rate )
		block.moves[ rate ] = ticks[ 12 - rate ] | ticks[ 13 - rate ] | ticks[ 14 - rate ];

	std::fill_n ( block.moves.begin () + 12, 4, ~uint64_t ( 0 ) );
	block.moves[ noRate ] = 0;
}
//-----------------------------------------------------------------------------

// Samples until something changes that all operators share
int YM3812::blockLength () const noexcept
{
	// The timer presses all keys for a single sample, and a new tremolo depth counts one sample late
	if ( state.compositeSpeech || state.compositeSpeechKey || state.tremolo != getTremolo () )
		return 1;

	return maxBlock - int ( state.sampleCount & ( maxBlock - 1 ) );
}
//-----------------------------------------------------------------------------

void YM3812::clock ( int* out, int count ) noexcept
{
	while ( count > 0 )
	{
		const auto	length = std::min ( count, blockLength () );

		playBlock ( out, length );
		out += length;
		count -= length;
	}
}
//-----------------------------------------------------------------------------

void YM3812::playBlock ( int* const out, const int length ) noexcept
{
	Block	block;
	block.length = length;

	std::fill_n ( block.mix.begin (), length + 1, 0 );

	clockEnvelopeCounter ( block );

	// The chip sums up its output before it gets to the last three operators, so those count in the next sample
	constexpr auto	operatorsBeforeMix = numOperators - numLateOperators;

	for ( auto i = size_t ( 0 ); i < numLateOperators; ++i )
		block.mix[ 0 ] += state.lateLevels[ i ] * state.mixGains[ operatorsBeforeMix + i ];

	playAwake ( block );

	for ( auto i = size_t ( 0 ); i < size_t ( length ); ++i )
	{
		out[ i ] = dacOutput ( state.mix );
		state.mix = block.mix[ i ];
	}

	for ( auto i = 0; i < numLateOperators; ++i )
	{
		const auto	operatorNo = operatorsBeforeMix + i;

		state.lateLevels[ size_t ( i ) ] = state.asleep >> channelOf ( operatorNo ) & 1 ? 0 : state.operators[ size_t ( operatorNo ) ].audibleOut ();
	}

	const auto	start = state.sampleCount;
	state.sampleCount += uint32_t ( length );

	// Everything from here on counts for the next block
	if ( state.compositeSpeechKey ) [[ unlikely ]]
	{
		state.compositeSpeechKey = false;
		state.steady = 0;
	}

	// The timers count in steps of 80 and 320 us
	if ( state.timers[ 0 ].clock ( ( state.sampleCount >> 2 ) - ( start >> 2 ) ) && state.compositeSpeech ) [[ unlikely ]]
	{
		state.compositeSpeechKey = true;
		wakeChannels ( allChannels, state.sampleCount );
		state.steady = 0;
	}

	state.timers[ 1 ].clock ( ( state.sampleCount >> 4 ) - ( start >> 4 ) );

	clockLfos ();
}
//-----------------------------------------------------------------------------

void YM3812::playAwake ( Block& block ) noexcept
{
	const auto	hasDrums = state.rhythm;
	const auto	end = hasDrums ? numChannels - 2 : numChannels;

	// By feedback and connection
	std::array<ChannelList, 4>	lists;

	// The chip gets to the first three channels before their new frequencies, to the others after them
	constexpr auto	numEarlyChannels = 3;

	for ( auto latchNo = numEarlyChannels; latchNo < numChannels; ++latchNo )
		if ( state.latched >> latchNo & 1 )
			applyLatch ( latchNo );

	for ( auto channelNo = 0; channelNo < end; ++channelNo )
	{
		if ( state.asleep >> channelNo & 1 )
			continue;

		if ( const auto latches = ( 1u << channelNo | 1u << ( channelNo + numChannels ) ) & state.latched )
		{
			clockModulator ( block, 0, channelNo );
			if ( latches >> channelNo & 1 )
				applyLatch ( channelNo );

			clockCarrier ( block, 0, channelNo );
			if ( latches >> channelNo >> numChannels )
				applyLatch ( channelNo + numChannels );

			addToMix ( block, 0, modulatorOf ( channelNo ) );
			addToMix ( block, 0, modulatorOf ( channelNo ) + 3 );

			playChannels ( block, { { channelNo }, 1 }, 1 );
		}
		else if ( ! sleepIfIdle ( channelNo ) )
		{
			const auto&	channel = state.channels[ size_t ( channelNo ) ];
			auto&		list = lists[ size_t ( ( channel.feedbackShift ? 2 : 0 ) + channel.additive ) ];

			list.channelNos[ list.count++ ] = channelNo;
		}
	}

	for ( const auto& list : lists )
		playChannels ( block, list, 0 );

	if ( hasDrums )
		playDrums ( block );
	else
		state.missedNoise += uint32_t ( block.length );
}
//-----------------------------------------------------------------------------

}
