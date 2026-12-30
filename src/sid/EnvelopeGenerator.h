#pragma once
/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2022 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2018 VICE Project
* Copyright 2007-2010 Antti Lankila
* Copyright 2004, 2010 Dag Lem <resid@nimrod.no>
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

#include <algorithm>
#include <cstdint>

#include "../config.h"

namespace libUltraSID::sid
{

/**
* The envelope: an 8 bit counter that goes up in the attack and down after it.
*
* The chip counts the cycles of a step in a 15 bit LFSR and compares it with a fixed value per rate.
* The shift register always takes the same way through its values, so counting the steps down does the
* same. A second counter of 5 bits makes the decay and the release exponential: the lower the
* envelope, the more rounds of the first one it takes for a step
*/
class EnvelopeGenerator final
{
public:
	void reset () noexcept;

	void writeControl ( uint8_t control ) noexcept;
	void writeAttackDecay ( uint8_t value ) noexcept;
	void writeSustainRelease ( uint8_t value ) noexcept;

	/**
	* Clocks at least one cycle and as many more as the output stays the same
	*
	* @param cycles the most to clock
	* @return the cycles clocked
	*/
	[[ nodiscard ]] sidinline unsigned clockSteady ( unsigned cycles ) noexcept;

	// How many cycles the output stays the same for sure
	[[ nodiscard ]] sidinline unsigned steadyCycles () const noexcept
	{
		if ( resting )
			return ~0u;

		if ( hasPending )
			return 0;

		// Every round of the rate counter but the last one leaves the envelope alone
		if (	exponentialCounter + 1 < exponentialCounterPeriod && isCounterEnabled
			&& ( state == State::release || ( state == State::decaySustain && envelopeCounter != sustain ) ) )
			return stepsLeft + 1 + ( exponentialCounterPeriod - exponentialCounter - 1 ) * ( period + 1 );

		return stepsLeft;
	}

	// Clocks that many of them, or less
	sidinline void skipSteady ( const unsigned cycles ) noexcept
	{
		env3 = envelopeCounter;

		if ( resting )
		{
			restingCycles += cycles;
		}
		else if ( cycles <= stepsLeft )
		{
			stepsLeft -= cycles;
		}
		else
		{
			// A round takes one cycle more than its steps, the first of them only finds the counter at its end
			const auto	passed = cycles - stepsLeft - 1;
			const auto	inRound = passed % ( period + 1 );

			exponentialCounter += passed / ( period + 1 ) + ( inRound != 0 );
			stepsLeft = inRound ? period - inRound : 0;
			resetLfsr = hasPending = ! inRound;
		}
	}

	// Nothing changes until the next register write
	[[ nodiscard ]] bool isResting () const noexcept			{	return resting;	}

	[[ nodiscard ]] sidinline uint8_t output () const noexcept	{	return envelopeCounter;	}

	// ENV3, sampled in the first half of a cycle
	[[ nodiscard ]] sidinline uint8_t readEnv3 () const noexcept	{	return env3;	}

private:
	// At zero there's also a hold, it freezes the counter there
	enum class State : uint8_t	{	attack, decaySustain, release	};

	// Steps the rate counter takes through all its values, one less than 2^15
	static constexpr auto	lfsrLength = 0x7FFFu;

	// Steps from the reset of the rate counter to its comparison value, for each value of the attack,
	// decay and release registers. See http://blog.kevtris.org/?p=13
	static constexpr unsigned	ratePeriods[ 16 ] =
	{
		8, 31, 62, 94, 148, 219, 266, 312,
		391, 976, 1953, 3125, 3906, 11719, 19531, 31250
	};

	// Steps the rate counter still has to go, and all of them for the current rate
	unsigned	stepsLeft = ratePeriods[ 0 ];
	unsigned	period = ratePeriods[ 0 ];

	unsigned	exponentialCounter = 0;
	unsigned	exponentialCounterPeriod = 1;
	unsigned	newExponentialCounterPeriod = 0;	// for the next cycle, 0 = no change

	// Cycles until something happens, 0 = nothing on its way
	unsigned	statePipeline = 0;
	unsigned	envelopePipeline = 0;
	unsigned	exponentialPipeline = 0;

	State		state = State::release;
	State		nextState = State::release;

	// Off once the envelope has come down to zero, only an attack turns it on again
	bool		isCounterEnabled = true;

	bool		gate = false;
	bool		resetLfsr = false;

	// Any of the pipelines, resetLfsr or a new exponential period
	bool		hasPending = true;

	// The output stays as it is until the next register write. wakeUp () catches up on the cycles since then
	bool		resting = false;
	uint64_t	restingCycles = 0;

	uint8_t		envelopeCounter = 0xAA;

	uint8_t		attack = 0;
	uint8_t		decay = 0;
	uint8_t		sustain = 0;
	uint8_t		release = 0;

	uint8_t		env3 = 0;

	// A single cycle, not while resting
	sidinline void clock () noexcept;
	sidinline void clockPending () noexcept;

	sidinline void stateChange () noexcept;
	sidinline void setExponentialCounter () noexcept;

	void setRate ( uint8_t value ) noexcept;

	[[ nodiscard ]] sidinline bool canRest () const noexcept;

	// Has to come before anything changes the state
	void wakeUp () noexcept;
};
//-----------------------------------------------------------------------------

sidinline void EnvelopeGenerator::clock () noexcept
{
	env3 = envelopeCounter;

	// Nothing but the rate counter runs in most cycles
	if ( hasPending ) [[ unlikely ]]
		clockPending ();

	if ( stepsLeft ) [[ likely ]]
	{
		--stepsLeft;
	}
	else [[ unlikely ]]
	{
		resetLfsr = true;
		hasPending = true;
	}
}
//-----------------------------------------------------------------------------

sidinline unsigned EnvelopeGenerator::clockSteady ( const unsigned cycles ) noexcept
{
	if ( resting ) [[ likely ]]
	{
		env3 = envelopeCounter;
		restingCycles += cycles;
		return cycles;
	}

	auto	done = 0u;

	do
	{
		if ( hasPending || ! stepsLeft ) [[ unlikely ]]
		{
			// The next cycle steps the envelope counter
			if ( envelopePipeline == 1 && done )
				break;

			clock ();
			++done;
		}
		else
		{
			const auto	quiet = std::min ( cycles - done, stepsLeft );

			env3 = envelopeCounter;
			stepsLeft -= quiet;
			done += quiet;
		}
	}
	while ( done < cycles );

	return done;
}
//-----------------------------------------------------------------------------

// What's marked with ENV3 is verified by sampling that register
sidinline void EnvelopeGenerator::clockPending () noexcept
{
	if ( newExponentialCounterPeriod > 0 ) [[ unlikely ]]
	{
		exponentialCounterPeriod = newExponentialCounterPeriod;
		newExponentialCounterPeriod = 0;
	}

	if ( statePipeline ) [[ unlikely ]]
		stateChange ();

	if ( envelopePipeline != 0 && --envelopePipeline == 0 ) [[ unlikely ]]
	{
		if ( isCounterEnabled ) [[ likely ]]
		{
			if ( state == State::attack )
			{
				if ( ++envelopeCounter == 0xFF )
				{
					nextState = State::decaySustain;
					statePipeline = 3;
				}
			}
			else
			{
				if ( --envelopeCounter == 0x00 )
					isCounterEnabled = false;
			}

			setExponentialCounter ();
		}
	}
	else if ( exponentialPipeline != 0 && --exponentialPipeline == 0 ) [[ unlikely ]]
	{
		exponentialCounter = 0;

		if (	( state == State::decaySustain && envelopeCounter != sustain )
			||	state == State::release )
		{
			// An attack and then a release can take the counter from 0x00 to 0xFF, it goes on counting down
			// from there (ENV3)
			envelopePipeline = 1;
		}
	}
	else if ( resetLfsr ) [[ unlikely ]]
	{
		stepsLeft = period;
		resetLfsr = false;

		if ( state == State::attack )
		{
			// The first step of an attack also resets the exponential counter (ENV3), on the chip one cycle later
			exponentialCounter = 0;

			// A release and then an attack can take the counter from 0xFF to 0x00. It's frozen there until
			// the next release and attack (ENV3)
			envelopePipeline = 2;
		}
		else
		{
			if ( isCounterEnabled && ( ++exponentialCounter == exponentialCounterPeriod ) )
				exponentialPipeline = exponentialCounterPeriod != 1 ? 2 : 1;
		}
	}

	hasPending = newExponentialCounterPeriod || statePipeline || envelopePipeline || exponentialPipeline || resetLfsr;
	resting = canRest ();
}
//-----------------------------------------------------------------------------

// At zero or at the sustain level only the rate counter and the exponential counter go on, in a loop
// that brings them back to where they are now
sidinline bool EnvelopeGenerator::canRest () const noexcept
{
	if ( hasPending || state == State::attack || stepsLeft > period )
		return false;

	return		! isCounterEnabled
			||	( state == State::decaySustain && envelopeCounter == sustain && exponentialCounter < exponentialCounterPeriod );
}
//-----------------------------------------------------------------------------

/**
* What happens on the chip cycle by cycle, from die reverse engineering and transistor level emulation:
*
* Attack
*  0 - Gate on
*  1 - The counting direction changes. In this cycle the decay rate is active "by accident"
*  2 - The counter is being inverted and gets enabled. Now it's the attack rate
*  3 - The counter counts up from now on
*
* Decay
*  0 - The counter is at 0xFF
*  1 - The counting direction changes, the attack is still active
*  2 - The counter is being inverted, the decay becomes active
*  3 - The counter counts down from now on
*
* Release
*  0 - Gate off
*  1 - Coming from decay or sustain: the release becomes active
*  2 - Coming from the attack: the counter is being inverted, the release becomes active
*  3 - Coming from the attack: the counter counts down from now on
*
* Freeze
*  0 - The counter is at 0x00
*  1 - Nothing
*  2 - The counter is disabled
*/
sidinline void EnvelopeGenerator::stateChange () noexcept
{
	--statePipeline;

	switch ( nextState )
	{
		case State::attack:
			if ( statePipeline == 1 )
			{
				setRate ( decay );
			}
			else if ( statePipeline == 0 )
			{
				state = State::attack;
				setRate ( attack );
				isCounterEnabled = true;
			}
			break;

		case State::decaySustain:
			if ( statePipeline == 0 )
			{
				state = State::decaySustain;
				setRate ( decay );
			}
			break;

		case State::release:
			if (	( state == State::attack		&&	statePipeline == 0 )
				||	( state == State::decaySustain	&&	statePipeline == 1 ) )
			{
				state = State::release;
				setRate ( release );
			}
			break;
	}
}
//-----------------------------------------------------------------------------

// See http://ploguechipsounds.blogspot.it/2010/03/sid-6581r3-adsr-tables-up-close.html
sidinline void EnvelopeGenerator::setExponentialCounter () noexcept
{
	switch ( envelopeCounter )
	{
		case 0xFF:
		case 0x00:	newExponentialCounterPeriod = 1;	break;
		case 0x5D:	newExponentialCounterPeriod = 2;	break;
		case 0x36:	newExponentialCounterPeriod = 4;	break;
		case 0x1A:	newExponentialCounterPeriod = 8;	break;
		case 0x0E:	newExponentialCounterPeriod = 16;	break;
		case 0x06:	newExponentialCounterPeriod = 30;	break;
	}
}
//-----------------------------------------------------------------------------

}
