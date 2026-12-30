#pragma once
/*
* This file is part of libsidplayfp, a SID player engine.
*
* Copyright 2011-2022 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2018 VICE Project
* Copyright 2007-2010 Antti Lankila
* Copyright 2004,2010 Dag Lem <resid@nimrod.no>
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

#include "../../EZ/config.h"

namespace reSIDfp
{
/**
* A 15 bit [LFSR] is used to implement the envelope rates, in effect dividing
* the clock to the envelope counter by the currently selected rate period.
*
* In addition, another 5 bit counter is used to implement the exponential envelope decay,
* in effect further dividing the clock to the envelope counter.
* The period of this counter is set to 1, 2, 4, 8, 16, 30 at the envelope counter
* values 255, 93, 54, 26, 14, 6, respectively.
*
* [LFSR]: https://en.wikipedia.org/wiki/Linear_feedback_shift_register
*/
class EnvelopeGenerator final
{
private:
	/**
	* The envelope state machine's distinct states. In addition to this,
	* envelope has a hold mode, which freezes envelope counter to zero.
	*/
	enum class State : uint8_t
	{
		ATTACK, DECAY_SUSTAIN, RELEASE
	};

private:
	// Steps the rate counter still has to go, and all of them for the current rate
	unsigned int stepsLeft = ratePeriods[ 0 ];
	unsigned int period = ratePeriods[ 0 ];

	/**
	* During release mode, the SID approximates envelope decay via piecewise
	* linear decay rate.
	*/
	unsigned int exponential_counter = 0;

	/**
	* Comparison value (period) of the exponential decay counter before next
	* decrement.
	*/
	unsigned int exponential_counter_period = 1;
	unsigned int new_exponential_counter_period = 0;

	unsigned int state_pipeline = 0;

	///
	unsigned int envelope_pipeline = 0;

	unsigned int exponential_pipeline = 0;

	// Current envelope state
	State state = State::RELEASE;
	State next_state = State::RELEASE;

	// Whether counter is enabled. Only switching to ATTACK can release envelope
	bool counter_enabled = true;

	/// Gate bit
	bool gate = false;

	///
	bool resetLfsr = false;

	// Any of the pipelines, resetLfsr or a new exponential period is waiting
	bool pending = true;

	// The output stays as it is until the next register write
	bool resting = false;

	// Cycles that passed since then, for wakeUp () to catch up on
	uint64_t restingCycles = 0;

	/// The current digital value of envelope output
	uint8_t envelope_counter = 0xaa;

	/// Attack register
	uint8_t attack = 0;

	/// Decay register
	uint8_t decay = 0;

	/// Sustain register
	uint8_t sustain = 0;

	/// Release register
	uint8_t release = 0;

	/// The ENV3 value, sampled at the first phase of the clock
	uint8_t env3 = 0;

private:
	// Steps the rate counter takes through all its values, one less than 2^15
	static constexpr unsigned	lfsrLength = 0x7fff;

	/**
	* Steps from the reset of the rate counter to its comparison value, for an attack,
	* decay, or release value.
	*
	* The chip shifts a 15 bit register each cycle and compares it with a fixed value per
	* rate. It always takes the same way through its values, so counting the steps down
	* does the same. When they are done, the envelope counter is incremented (attack) or
	* decremented (decay/release) and the rate counter is reset.
	*
	* see [kevtris.org](http://blog.kevtris.org/?p=13)
	*/
	static constexpr unsigned	ratePeriods[ 16 ] =
	{
		8, 31, 62, 94, 148, 219, 266, 312,
		391, 976, 1953, 3125, 3906, 11719, 19531, 31250
	};

private:
	sidinline void set_exponential_counter () noexcept;

	sidinline void state_change () noexcept;

	sidinline void clockPending () noexcept;

	void setRate ( uint8_t value ) noexcept;

	[[ nodiscard ]] sidinline bool canRest () const noexcept;

	/**
	* Has to come before anything changes the state
	*/
	void wakeUp () noexcept;

	/**
	* Clock a single cycle, not while resting
	*/
	sidinline void clock () noexcept;

public:
	/**
	* Clock at least one cycle and as many more as the output stays the same.
	*
	* @param cycles the most to clock
	* @return the cycles clocked
	*/
	[[ nodiscard ]] sidinline unsigned clockSteady ( unsigned cycles ) noexcept;

	/**
	* Nothing changes until the next register write
	*/
	[[ nodiscard ]] bool isResting () const noexcept	{	return resting;	}

	/**
	* How many cycles the output stays the same for sure
	*/
	[[ nodiscard ]] sidinline unsigned steadyCycles () const noexcept
	{
		if ( resting )
			return ~0u;

		if ( pending )
			return 0;

		// The lower the envelope, the more rounds of the rate counter it takes for a step
		if (	exponential_counter + 1 < exponential_counter_period && counter_enabled
			&& ( state == State::RELEASE || ( state == State::DECAY_SUSTAIN && envelope_counter != sustain ) ) )
			return stepsLeft + 1 + ( exponential_counter_period - exponential_counter - 1 ) * ( period + 1 );

		return stepsLeft;
	}

	/**
	* Clock that many of them, or less
	*/
	sidinline void skipSteady ( const unsigned cycles ) noexcept
	{
		env3 = envelope_counter;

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

			exponential_counter += passed / ( period + 1 ) + ( inRound != 0 );
			stepsLeft = inRound ? period - inRound : 0;
			resetLfsr = pending = ! inRound;
		}
	}

	/**
	* Get the Envelope Generator digital output.
	*/
	[[ nodiscard ]] sidinline uint8_t output () const noexcept { return envelope_counter; }

	/**
	* SID reset.
	*/
	void reset ();

	/**
	* Write control register.
	*
	* @param control
	*            control register value
	*/
	void writeCONTROL_REG ( uint8_t control );

	/**
	* Write Attack/Decay register.
	*
	* @param attack_decay
	*            attack/decay value
	*/
	void writeATTACK_DECAY ( uint8_t attack_decay );

	/**
	* Write Sustain/Release register.
	*
	* @param sustain_release
	*            sustain/release value
	*/
	void writeSUSTAIN_RELEASE ( uint8_t sustain_release );

	/**
	* Return the envelope current value.
	*
	* @return envelope counter value
	*/
	sidinline uint8_t readENV () const { return env3; }
};
//-----------------------------------------------------------------------------

sidinline void EnvelopeGenerator::clock () noexcept
{
	env3 = envelope_counter;

	// Nothing but the rate counter runs in most cycles
	if ( pending ) [[ unlikely ]]
		clockPending ();

	// ADSR delay bug.
	// If the rate counter comparison value is set below the current value of the
	// rate counter, the counter will continue counting up until it wraps around
	// to zero at 2^15 = 0x8000, and then count rate_period - 1 before the
	// envelope can constly be stepped.
	// This has been verified by sampling ENV3.
	if ( stepsLeft ) [[ likely ]]
	{
		--stepsLeft;
	}
	else [[ unlikely ]]
	{
		resetLfsr = true;
		pending = true;
	}
}
//-----------------------------------------------------------------------------

sidinline unsigned EnvelopeGenerator::clockSteady ( const unsigned cycles ) noexcept
{
	if ( resting ) [[ likely ]]
	{
		env3 = envelope_counter;
		restingCycles += cycles;
		return cycles;
	}

	auto	done = 0u;

	do
	{
		if ( pending || ! stepsLeft ) [[ unlikely ]]
		{
			// The next cycle steps the envelope counter
			if ( envelope_pipeline == 1 && done )
				break;

			clock ();
			++done;
		}
		else
		{
			const auto	quiet = std::min ( cycles - done, stepsLeft );

			env3 = envelope_counter;
			stepsLeft -= quiet;
			done += quiet;
		}
	}
	while ( done < cycles );

	return done;
}
//-----------------------------------------------------------------------------

sidinline void EnvelopeGenerator::clockPending () noexcept
{
	if ( new_exponential_counter_period > 0 ) [[ unlikely ]]
	{
		exponential_counter_period = new_exponential_counter_period;
		new_exponential_counter_period = 0;
	}

	if ( state_pipeline ) [[ unlikely ]]
		state_change ();

	if ( envelope_pipeline != 0 && --envelope_pipeline == 0 ) [[ unlikely ]]
	{
		if ( counter_enabled ) [[ likely ]]
		{
			if ( state == State::ATTACK )
			{
				if ( ++envelope_counter == 0xff )
				{
					next_state = State::DECAY_SUSTAIN;
					state_pipeline = 3;
				}
			}
			else
			{
				if ( --envelope_counter == 0x00 )
					counter_enabled = false;
			}

			set_exponential_counter ();
		}
	}
	else if ( exponential_pipeline != 0 && --exponential_pipeline == 0 ) [[ unlikely ]]
	{
		exponential_counter = 0;

		if (	( state == State::DECAY_SUSTAIN && envelope_counter != sustain )
			||	state == State::RELEASE )
		{
			// The envelope counter can flip from 0x00 to 0xff by changing state to
			// attack, then to release. The envelope counter will then continue
			// counting down in the release state.
			// This has been verified by sampling ENV3.
			envelope_pipeline = 1;
		}
	}
	else if ( resetLfsr ) [[ unlikely ]]
	{
		stepsLeft = period;
		resetLfsr = false;

		if ( state == State::ATTACK )
		{
			// The first envelope step in the attack state also resets the exponential
			// counter. This has been verified by sampling ENV3.
			exponential_counter = 0; // NOTE this is actually delayed one cycle, not modeled

			// The envelope counter can flip from 0xff to 0x00 by changing state to
			// release, then to attack. The envelope counter is then frozen at
			// zero; to unlock this situation the state must be changed to release,
			// then to attack. This has been verified by sampling ENV3.
			envelope_pipeline = 2;
		}
		else
		{
			if ( counter_enabled && ( ++exponential_counter == exponential_counter_period ) )
				exponential_pipeline = exponential_counter_period != 1 ? 2 : 1;
		}
	}

	pending = new_exponential_counter_period || state_pipeline || envelope_pipeline || exponential_pipeline || resetLfsr;
	resting = canRest ();
}
//-----------------------------------------------------------------------------

/**
* At zero or at the sustain level only the rate counter and the exponential counter
* go on, in a loop that brings them back to where they are now
*/
sidinline bool EnvelopeGenerator::canRest () const noexcept
{
	if ( pending || state == State::ATTACK || stepsLeft > period )
		return false;

	return		! counter_enabled
			||	( state == State::DECAY_SUSTAIN && envelope_counter == sustain && exponential_counter < exponential_counter_period );
}
//-----------------------------------------------------------------------------

/**
* This is what happens on chip during state switching,
* based on die reverse engineering and transistor level
* emulation.
*
* Attack
*
*  0 - Gate on
*  1 - Counting direction changes
*      During this cycle the decay rate is "accidentally" activated
*  2 - Counter is being inverted
*      Now the attack rate is correctly activated
*      Counter is enabled
*  3 - Counter will be counting upward from now on
*
* Decay
*
*  0 - Counter == $ff
*  1 - Counting direction changes
*      The attack state is still active
*  2 - Counter is being inverted
*      During this cycle the decay state is activated
*  3 - Counter will be counting downward from now on
*
* Release
*
*  0 - Gate off
*  1 - During this cycle the release state is activated if coming from sustain/decay
* *2 - Counter is being inverted, the release state is activated
* *3 - Counter will be counting downward from now on
*
*  (* only if coming directly from Attack state)
*
* Freeze
*
*  0 - Counter == $00
*  1 - Nothing
*  2 - Counter is disabled
*/
sidinline void EnvelopeGenerator::state_change () noexcept
{
	state_pipeline--;

	switch ( next_state )
	{
		case State::ATTACK:
			if ( state_pipeline == 1 )
			{
				// The decay rate is "accidentally" enabled during first cycle of attack phase
				setRate ( decay );
			}
			else if ( state_pipeline == 0 )
			{
				state = State::ATTACK;
				// The attack rate is correctly enabled during second cycle of attack phase
				setRate ( attack );
				counter_enabled = true;
			}
			break;

		case State::DECAY_SUSTAIN:
			if ( state_pipeline == 0 )
			{
				state = State::DECAY_SUSTAIN;
				setRate ( decay );
			}
			break;

		case State::RELEASE:
			if (	( state == State::ATTACK		&&	state_pipeline == 0 )
				||	( state == State::DECAY_SUSTAIN	&&	state_pipeline == 1 ) )
			{
				state = State::RELEASE;
				setRate ( release );
			}
			break;
	}
}
//-----------------------------------------------------------------------------

sidinline void EnvelopeGenerator::set_exponential_counter () noexcept
{
	// Check for change of exponential counter period.
	//
	// For a detailed description see:
	// http://ploguechipsounds.blogspot.it/2010/03/sid-6581r3-adsr-tables-up-close.html
	switch ( envelope_counter )
	{
		case 0xff:
		case 0x00:
			new_exponential_counter_period = 1;
			break;

		case 0x5d:
			new_exponential_counter_period = 2;
			break;

		case 0x36:
			new_exponential_counter_period = 4;
			break;

		case 0x1a:
			new_exponential_counter_period = 8;
			break;

		case 0x0e:
			new_exponential_counter_period = 16;
			break;

		case 0x06:
			new_exponential_counter_period = 30;
			break;
	}
}
//-----------------------------------------------------------------------------

} // namespace reSIDfp
