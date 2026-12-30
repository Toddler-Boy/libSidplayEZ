/*
* This file is part of libUltraSID
*
* Copyright 2026 Michael Hartmann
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

#include "DigiCapture.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <tuple>

#include "MahoneyLevels.h"
#include "Voice.h"

namespace libUltraSID::sid
{

// Where the smoothing starts, in the order of DigiMode. Tuned by eye to sit just above what each technique
// really plays, everything higher is the steps between the samples or the carrier
static constexpr std::array<int, size_t ( DigiMode::unknown ) + 1>	cornerHz =
{
	1500,	// nibble, played at a few kHz by a CIA timer
	3000,	// mahoney
	3000,	// freq1
	3000,	// freq2
	3000,	// freq3
	1500,	// pwLo1
	500,	// pwHi1
	1150,	// pwFull1
	500,	// filt1
	1150,	// voice3Out
	500,	// voice1Pwm
	1000,	// covox
	3000,	// carmina, that's voice 1
	1500,	// escos
	3000,	// output
	3000,	// output2x
	3000,	// output3x
	3000,	// output4x
	3000,	// speech2
	3000,	// speech3
	3000,	// sync3
	3000,	// fm
	3000,	// rawCtrl3
	3000,	// rawPw1
	1500,	// unknown, the same as nibble
};

static constexpr auto	carminaCornerHz = 500;		// voice 2
static constexpr auto	dcCornerHz = 70;

// About 2 kHz, music changes a register only a few times per block
static constexpr auto	busyChangesPerBlock = 32;

//-----------------------------------------------------------------------------

// For a low-pass with one pole
static float alphaFor ( const int hz, const double sampleRate ) noexcept
{
	return float ( 1.0 - std::exp ( -2.0 * std::numbers::pi * double ( hz ) / sampleRate ) );
}
//-----------------------------------------------------------------------------

DigiCapture::DigiCapture () noexcept
{
	setSampleRate ( 44100.0 );
}
//-----------------------------------------------------------------------------

void DigiCapture::setMode ( const DigiMode newMode ) noexcept
{
	mode = newMode;
	isCounting = mode == DigiMode::unknown;
	alpha = alphaFor ( cornerHz[ size_t ( mode ) ], sampleRate );

	lowPass1 = lowPass2 = dc = carminaLowPass = 0.0f;
	restingVolume = notResting;

	rates = {};
	lastValues.fill ( 0 );
	blockChanges.fill ( 0 );
	blockCountdown = blockSamples;
}
//-----------------------------------------------------------------------------

void DigiCapture::setScanMode ( const DigiMode newMode ) noexcept
{
	switch ( newMode )
	{
		case DigiMode::voice3Out:	setMode ( DigiMode::rawCtrl3 );	break;
		case DigiMode::voice1Pwm:	setMode ( DigiMode::rawPw1 );	break;
		default:					setMode ( newMode );			break;
	}
}
//-----------------------------------------------------------------------------

void DigiCapture::setSampleRate ( const double newSampleRate ) noexcept
{
	sampleRate = newSampleRate;
	restingVolume = notResting;

	alpha = alphaFor ( cornerHz[ size_t ( mode ) ], sampleRate );
	dcAlpha = alphaFor ( dcCornerHz, sampleRate );
	carminaAlpha = alphaFor ( carminaCornerHz, sampleRate );

	blockSamples = std::max ( 1, int ( sampleRate / 60.0 ) );
	blockCountdown = blockSamples;
}
//-----------------------------------------------------------------------------

template <bool is6581>
int8_t DigiCapture::captureLevel ( const uint8_t* const registers, const Voice<is6581>* const voices, const int mixedSample ) noexcept
{
	auto	level = 0.0f;

	switch ( mode )
	{
		default:
		case DigiMode::nibble:
			level = float ( ( ( registers[ 0x18 ] & 0x0F ) << 4 ) - 128 );
			break;

		case DigiMode::mahoney:
			level = float ( ( is6581 ? mahoney6581Levels : mahoney8580Levels )[ registers[ 0x18 ] ] );
			break;

		case DigiMode::freq1:
			level = float ( registers[ 0x01 ] - 128 );
			break;

		case DigiMode::freq2:
			level = float ( registers[ 0x08 ] - 128 );
			break;

		case DigiMode::freq3:
			level = float ( registers[ 0x0F ] - 128 );
			break;

		// Cyberbrain mixes 4 channels into it. The chip only uses 4 bits, but all 8 get written
		case DigiMode::pwHi1:
			level = float ( registers[ 0x03 ] - 128 );
			break;

		// StreetTuff: 8 inverted bits, the upper ones of the chip's 12
		case DigiMode::pwFull1:
			level = 127.0f - float ( ( ( registers[ 0x03 ] & 0x0F ) << 4 ) | ( registers[ 0x02 ] >> 4 ) );
			break;

		// Silas Warner's speech: the samples are the times between the flips, each one steps the mixer's DC. The
		// low-pass makes a waveform out of it
		case DigiMode::filt1:
			level = ( registers[ 0x17 ] & 0x01 ) ? 127.0f : -128.0f;
			break;

		// Censor: bits at 16 kHz over the full range, restarted by the test bit, with the volume in the envelope
		case DigiMode::pwLo1:
			level = float ( registers[ 0x02 ] - 128 ) * voices[ 0 ].getEnvelopeLevel ();
			break;

		case DigiMode::rawCtrl3:
			level = float ( registers[ 0x12 ] - 128 );
			break;

		case DigiMode::rawPw1:
			level = float ( registers[ 0x03 ] - 128 );
			break;

		// How much of the carrier's period is high. The carrier itself is audible, so the corner is very low
		case DigiMode::voice1Pwm:
			level = float ( ( ( registers[ 0x03 ] & 0x0F ) << 4 ) - 128 ) * voices[ 0 ].getEnvelopeLevel ();
			break;

		case DigiMode::voice3Out:
			if ( registers[ 0x0E ] == 0 && registers[ 0x0F ] == 0 )
				level = float ( voices[ 2 ].waveformGenerator.readOsc3 () - 128 ) * voices[ 2 ].getEnvelopeLevel ();
			break;

		// Carmina Burana: voice 1 plays samples in its frequency, clocked by short test bits. A long one mutes it in
		// the fade-ins. Voice 2 adds a choir by the times between its test bits, no register has a level for that.
		// Its envelope stays at half, so the sum fits
		case DigiMode::carmina:
			if ( ! ( registers[ 0x04 ] & 0x08 ) )
				level = float ( registers[ 0x01 ] - 128 ) * voices[ 0 ].getEnvelopeLevel ();
			carminaLowPass += carminaAlpha * ( float ( voices[ 1 ].waveformGenerator.readOsc3 () - 128 ) * voices[ 1 ].getEnvelopeLevel () - carminaLowPass );
			level = ( level + carminaLowPass ) * 0.85f;
			break;

		// 7 channels of 1 bit on voice 3: CIA timers set its test bit at the rate of the notes. The low-pass turns the
		// impulses into a chord
		case DigiMode::escos:
			level = float ( voices[ 2 ].waveformGenerator.readOsc3 () - 128 ) * voices[ 2 ].getEnvelopeLevel ();
			break;

		// FRODIGI and the like. The mix only uses about 12 of its 16 bits, so it's 4 times as loud here
		case DigiMode::output:
			level = float ( mixedSample ) * ( 1.0f / 64.0f );
			break;

		case DigiMode::output2x:
			level = float ( mixedSample ) * ( 2.0f / 64.0f );
			break;

		case DigiMode::output3x:
			level = float ( mixedSample ) * ( 3.0f / 64.0f );
			break;

		case DigiMode::output4x:
			level = float ( mixedSample ) * ( 4.0f / 64.0f );
			break;

		// Warp 8: voice 2 forms the vowels, hard-synced to the pitch on voice 1. The music on the same chip never syncs
		// it without ring modulation
		case DigiMode::speech2:
			if ( ( registers[ 0x0B ] & 0x06 ) == 0x02 )
				level = float ( mixedSample ) * ( 1.0f / 64.0f );
			break;

		// Linus: all voices form the words, with voice 3 hard-synced and the filter at band-pass plus high-pass. The
		// music uses either one, but never both together
		case DigiMode::speech3:
			if ( ( registers[ 0x12 ] & 0x02 ) && ( registers[ 0x18 ] & 0x70 ) == 0x60 )
				level = float ( mixedSample ) * ( 0.5f / 64.0f );
			break;

		// Single vowels: voice 3 has the resonance, hard-synced to the sliding pitch on voice 2
		case DigiMode::sync3:
			if ( registers[ 0x12 ] & 0x02 )
				level = float ( mixedSample ) * ( 1.0f / 64.0f );
			break;

		case DigiMode::fm:
			return 0;

		case DigiMode::unknown:
			if ( --blockCountdown <= 0 )
			{
				blockCountdown = blockSamples;

				for ( auto i = 0; i < watchedRegs; ++i )
				{
					rates.maxPerBlock[ i ] = std::max ( rates.maxPerBlock[ i ], blockChanges[ i ] );
					rates.busyBlocks[ i ] += blockChanges[ i ] >= busyChangesPerBlock;
					blockChanges[ i ] = 0;
				}
			}

			level = float ( ( ( registers[ 0x18 ] & 0x0F ) << 4 ) - 128 );
			break;

		// Speech: Voice Master (density of the bits, about 12.6 kHz, volume at about 100 Hz) and Reynolds (signs of the
		// samples, about 7 kHz, volume per block). Both leave the frequency at 0 and the envelope up, music doesn't
		case DigiMode::covox:
			if ( registers[ 0x00 ] == 0 && registers[ 0x01 ] == 0 )
				level = ( registers[ 0x04 ] & 0x08 ? 127.0f : -128.0f ) * float ( registers[ 0x18 ] & 0x0F ) * ( 1.0f / 15.0f );
			break;
	}

	const auto	before = std::tuple ( lowPass1, lowPass2, dc );
	const auto	result = condition ( level );

	if ( mode == DigiMode::nibble && before == std::tuple ( lowPass1, lowPass2, dc ) )
	{
		restingVolume = registers[ 0x18 ];
		restingSample = result;
	}

	return result;
}
//-----------------------------------------------------------------------------

int8_t DigiCapture::condition ( const float level ) noexcept
{
	restingVolume = notResting;

	if ( isSmoothing ) [[ likely ]]
	{
		lowPass1 += alpha * ( level - lowPass1 );
		lowPass2 += alpha * ( lowPass1 - lowPass2 );

		dc += dcAlpha * ( lowPass2 - dc );
	}
	else
	{
		lowPass2 = level;
		dc = 0.0f;
	}

	const auto	centered = int ( lowPass2 - dc );
	return int8_t ( std::clamp ( centered, -128, 127 ) );
}
//-----------------------------------------------------------------------------

template int8_t DigiCapture::captureLevel ( const uint8_t*, const Voice<true>*, int ) noexcept;
template int8_t DigiCapture::captureLevel ( const uint8_t*, const Voice<false>*, int ) noexcept;

}
