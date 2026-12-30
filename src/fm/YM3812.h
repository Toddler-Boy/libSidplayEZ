#pragma once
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

#include <array>
#include <cstdint>

#include "FmVoice.h"

#include "../EZ/config.h"

namespace libsidplayfp
{

/**
* Yamaha YM3812 (OPL2) FM synthesizer, with the YM3014 DAC behind it. Software for the
* older YM3526 (OPL) never enables the waveform selection, and sounds the same on it
*/
class YM3812 final
{
public:
	static constexpr auto	clockFrequency = 315.0e6 / 88.0;
	static constexpr auto	clocksPerSample = 72;
	static constexpr auto	sampleRate = clockFrequency / clocksPerSample;

	YM3812 () noexcept	{	reset ();	}

	void reset () noexcept;

	void write ( uint8_t reg, uint8_t value ) noexcept;
	[[ nodiscard ]] uint8_t readStatus () const noexcept;

	/**
	* Run the chip for one sample
	*/
	[[ nodiscard ]] int16_t clock () noexcept;

	/**
	* Pitch and volume of every voice, as its carrier plays them. The rhythm section has
	* two drums on each of its last two voices, the louder one counts
	*/
	[[ nodiscard ]] FmVoices getVoices () const noexcept;

private:
	static constexpr auto	numOperators = 18;
	static constexpr auto	numChannels = 9;
	static constexpr auto	numLatches = 12;
	static constexpr auto	numLateOperators = 3;
	static constexpr auto	allChannels = ( 1u << numChannels ) - 1;

	enum class Stage : uint8_t { attack, decay, sustain, release };

	struct Operator
	{
		uint32_t	phase = 0;
		uint32_t	phaseStep = 0;
		uint32_t	vibratoStep = 0;			// phaseStep with the vibrato
		int16_t		out = 0;
		int16_t		previousOut = 0;
		uint16_t	envelope = 0x1FF;		// attenuation, 9 bits
		uint16_t	level = 0;				// attenuation the envelope adds to
		Stage		stage = Stage::release;
		uint8_t		keys = 0;				// one bit for the channel, one for the rhythm section
		std::array<uint8_t, 4>	rates = {};	// per stage, 0 = the envelope stands still

		uint8_t		envelopeRate = 0;		// the current one, without its lower two bits
		bool		isMuted = true;
		bool		isSteady = false;		// the envelope, until its next step

		uint8_t		tremolo = 0;			// a mask for the current level
		bool		vibrato = false;
		bool		sustained = false;
		bool		keyScaleRate = false;
		uint8_t		multiplier = 0;
		uint8_t		keyScaleLevel = 0;
		uint8_t		totalLevel = 0;
		uint8_t		attack = 0;
		uint8_t		decay = 0;
		uint8_t		sustainLevel = 0;
		uint8_t		release = 0;
		uint8_t		waveform = 0;

		// Silent, and only a key can change that
		[[ nodiscard ]] sidinline bool isIdle () const noexcept	{	return keys == 0 && stage == Stage::release && envelope == 0x1FF;	}
	};

	struct Channel
	{
		uint16_t	frequency = 0;
		uint8_t		block = 0;
		uint8_t		feedbackShift = 0;		// 0 = no feedback
		bool		additive = false;
		uint8_t		keyScale = 0;			// for the envelope rates
		uint8_t		levelScale = 0;			// for the envelope levels
	};

	// A frequency write waits until the chip gets to its address. The first three channels have two each
	struct FrequencyLatch
	{
		bool		hasLow = false;
		bool		hasHigh = false;
		uint8_t		low = 0;
		uint8_t		high = 0;
	};

	struct Timer
	{
		uint8_t		preset = 0;
		uint8_t		count = 0;
		bool		running = false;
		bool		masked = false;
		bool		expired = false;

		[[ nodiscard ]] bool clock () noexcept;
		void control ( bool start, bool mask ) noexcept;
	};

	struct State
	{
		std::array<Operator, numOperators>	operators;
		std::array<Channel, numChannels>	channels;
		std::array<FrequencyLatch, numLatches>	latches;
		std::array<Timer, 2>				timers;

		// How much of each operator reaches the mix, and what the last ones put out
		std::array<int16_t, numOperators>	mixGains = {};
		std::array<int, numLateOperators>	lateLevels = {};

		// Operators whose envelope only changes with its next step, one bit each, and the rates that may step now
		uint32_t	steady = 0;
		uint32_t	movingRates = 0xF000;

		// Channels that get skipped, one bit each, and the first sample they missed
		uint32_t	asleep = 0;
		std::array<uint32_t, numChannels>	asleepSince = {};

		int32_t		mix = 0;
		uint32_t	noise = 1;
		uint32_t	sampleCount = 0;
		bool		hasLatched = false;

		uint32_t	envelopeCount = 0;
		bool		envelopeCarry = false;
		bool		envelopeTick = false;	// slow envelope rates only move on every other sample
		uint8_t		envelopeShift = 0;
		uint8_t		envelopeStep = 0;

		uint8_t		tremoloPos = 0;
		uint8_t		tremolo = 0;
		uint8_t		vibratoPos = 0;

		bool		waveformSelect = false;
		bool		phaseHeld = false;		// test bit, the frequency alone picks the point on the wave
		bool		noteSelect = false;
		bool		compositeSpeech = false;
		bool		compositeSpeechKey = false;
		bool		deepTremolo = false;
		bool		deepVibrato = false;
		bool		rhythm = false;

		// Phase bits the hi-hat and cymbal operators share
		bool		hihatNoise = false;		// bit 2 ^ bit 7
		bool		hihatBit3 = false;
		bool		hihatBit8 = false;
		bool		cymbalBit3 = false;
		bool		cymbalBit5 = false;
	};

	State	state;

	void updateFrequency ( int channelNo ) noexcept;
	void updateOperator ( int operatorNo ) noexcept;
	void updateMixGains () noexcept;
	void applyLatch ( int latchNo ) noexcept;
	void writeFrequency ( uint8_t reg, uint8_t value ) noexcept;
	void writeRhythm ( uint8_t value ) noexcept;

	template <int operatorNo> [[ nodiscard ]] int rhythmPhase ( int phase ) noexcept;
	[[ nodiscard ]] int envelopeStep ( int rate ) const noexcept;
	template <int operatorNo> [[ nodiscard ]] int clockOperator () noexcept;
	template <int operatorNo> [[ nodiscard ]] int clockAndMix () noexcept;
	void updateVibrato ( Operator& op, const Channel& channel ) const noexcept;
	void updateVibratos () noexcept;
	[[ nodiscard ]] bool clockEnvelope ( Operator& op ) const noexcept;
	[[ nodiscard ]] static int feedbackOffset ( const Operator& modulator, const Channel& channel ) noexcept;
	[[ nodiscard ]] static int16_t idleOutput ( const Operator& op, int phaseOffset ) noexcept;
	void sleepIfIdle ( int channelNo ) noexcept;
	void wakeChannels ( uint32_t channels, uint32_t nextSample ) noexcept;
	void catchUp ( int channelNo, uint32_t samples ) noexcept;
	void clockNoise () noexcept;
	void clockLfos () noexcept;
	void clockEnvelopeCounter () noexcept;
};
//-----------------------------------------------------------------------------

}
