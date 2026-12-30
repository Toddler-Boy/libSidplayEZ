/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2020 Leandro Nini <drfiemost@users.sourceforge.net>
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

#include "EnvelopeGenerator.h"

namespace libUltraSID::sid
{

void EnvelopeGenerator::wakeUp () noexcept
{
	if ( ! resting )
		return;

	// The loop takes the rate counter's cycles, times the exponential counter's as long as that one runs
	const auto	loop = ( period + 1 ) * ( isCounterEnabled ? exponentialCounterPeriod : 1 );
	const auto	left = unsigned ( restingCycles % loop );

	resting = false;
	restingCycles = 0;

	// The output doesn't change, so one call takes them all
	if ( left )
		(void)clockSteady ( left );

	resting = false;
}
//-----------------------------------------------------------------------------

/**
* The rate counter keeps its place, only the value it has to reach moves. If it's past that already,
* it has to go through all its values first. That's the ADSR delay bug, verified by sampling ENV3
*/
void EnvelopeGenerator::setRate ( const uint8_t value ) noexcept
{
	const auto	done = lfsrLength + period - stepsLeft;

	period = ratePeriods[ value ];
	stepsLeft = ( 2 * lfsrLength + period - done ) % lfsrLength;
}
//-----------------------------------------------------------------------------

// Everything but the envelope counter, a reset doesn't touch that one
void EnvelopeGenerator::reset () noexcept
{
	wakeUp ();

	envelopePipeline = 0;
	exponentialPipeline = 0;
	statePipeline = 0;

	attack = 0;
	decay = 0;
	sustain = 0;
	release = 0;

	gate = false;

	resetLfsr = true;
	hasPending = true;

	exponentialCounter = 0;
	exponentialCounterPeriod = 1;
	newExponentialCounterPeriod = 0;

	state = State::release;
	isCounterEnabled = true;
	setRate ( release );
}
//-----------------------------------------------------------------------------

void EnvelopeGenerator::writeControl ( const uint8_t control ) noexcept
{
	const auto	newGate = ( control & 0x01 ) != 0;

	if ( newGate == gate )
		return;

	wakeUp ();

	gate = newGate;
	hasPending = true;

	// The rate counter is never reset, so it takes a while until the envelope counter starts to move
	if ( newGate )
	{
		nextState = State::attack;
		statePipeline = 2;

		if ( resetLfsr || ( exponentialPipeline == 2 ) )
			envelopePipeline = ( exponentialCounterPeriod == 1 ) || ( exponentialPipeline == 2 ) ? 2 : 4;
		else if ( exponentialPipeline == 1 )
			statePipeline = 3;
	}
	else
	{
		nextState = State::release;
		statePipeline = envelopePipeline > 0 ? 3 : 2;
	}
}
//-----------------------------------------------------------------------------

void EnvelopeGenerator::writeAttackDecay ( const uint8_t value ) noexcept
{
	wakeUp ();

	attack = value >> 4;
	decay = value & 0x0F;

	if ( state == State::attack )
		setRate ( attack );
	else if ( state == State::decaySustain )
		setRate ( decay );
}
//-----------------------------------------------------------------------------

void EnvelopeGenerator::writeSustainRelease ( const uint8_t value ) noexcept
{
	wakeUp ();

	// Both halves of the envelope counter are compared with the same 4 bits, verified by sampling ENV3.
	// See http://ploguechipsounds.blogspot.it/2010/11/new-research-on-sid-adsr.html
	sustain = ( value & 0xF0 ) | ( value >> 4 );
	release = value & 0x0F;

	if ( state == State::release )
		setRate ( release );
}
//-----------------------------------------------------------------------------

}
