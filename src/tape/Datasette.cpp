/*
* This file is part of libUltra64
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

#include "Datasette.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>
#include <utility>

#include "../c64/Machine.h"

namespace libUltra64::tape
{

// Cycles until the motor has its speed, or stands still
constexpr auto	motorDelay = 32'000u;

// So many pulses in a row have to be the same until it's sure if somebody looks at them
constexpr auto	watchedAfter = 20;

//-----------------------------------------------------------------------------

Datasette::Datasette ( c64::Machine& _machine ) noexcept
	: machine ( _machine )
	, eventScheduler ( _machine.getScheduler () )
	, pulseEvent ( *this, &Datasette::onPulse )
	, motorEvent ( *this, &Datasette::onMotor )
{
}
//-----------------------------------------------------------------------------

std::unique_ptr<Tape> Datasette::changeTape ( std::unique_ptr<Tape> newTape ) noexcept
{
	press ( Button::stop );

	auto	oldTape = std::exchange ( tape, std::move ( newTape ) );
	tapeSeconds = tape ? tape->getSeconds () : 0.0;
	moveTo ( 0 );

	return oldTape;
}
//-----------------------------------------------------------------------------

void Datasette::press ( const Button newButton ) noexcept
{
	if ( newButton == button || ( newButton == Button::record && ( ! tape || tape->isWriteProtected ) ) )
		return;

	stop ();
	button = newButton;
	start ();
}
//-----------------------------------------------------------------------------

void Datasette::moveTo ( const size_t pulse ) noexcept
{
	stop ();

	nextPulse = 0;
	passed = 0;
	positionInSeconds = 0.0;

	if ( tape )
	{
		const auto&	pulses = tape->getPulses ();

		nextPulse = std::min ( pulse, pulses.size () );
		positionInSeconds = std::accumulate ( pulses.begin (), pulses.begin () + std::ptrdiff_t ( nextPulse ), 0.0 ) / tape->getClockFrequency ();
	}

	start ();
}
//-----------------------------------------------------------------------------

void Datasette::moveToNextPart ()
{
	if ( ! tape )
		return;

	const auto	parts = tape->findParts ();

	if ( const auto next = std::ranges::upper_bound ( parts, nextPulse, {}, &Tape::Part::pulse ); next != parts.end () )
		moveTo ( next->pulse );
}
//-----------------------------------------------------------------------------

double Datasette::getPosition () const noexcept
{
	// The pulse that's passing by, or a recording that isn't on the tape yet
	const auto	sinceThen = passed + ( isRunning () ? getTime () - segmentStart : 0 );

	return positionInSeconds + double ( sinceThen ) / clockFrequency;
}
//-----------------------------------------------------------------------------

/**
* It counts the turns of the reel, and that gets thicker
*/
double Datasette::getCounter ( const double position ) noexcept
{
	constexpr auto	tapeThickness = 1.27e-5;	// all in meters
	constexpr auto	reelRadius = 1.07e-2;
	constexpr auto	tapeSpeed = 4.76e-2;		// per second
	constexpr auto	turnsPerCount = 0.525;

	constexpr auto	emptyReel = reelRadius / tapeThickness;

	return std::fmod ( turnsPerCount * ( std::sqrt ( tapeSpeed * position / tapeThickness / std::numbers::pi + emptyReel * emptyReel ) - emptyReel ), 1'000.0 );
}
//-----------------------------------------------------------------------------

void Datasette::setClockFrequency ( const double newClockFrequency ) noexcept
{
	clockFrequency = newClockFrequency;
}
//-----------------------------------------------------------------------------

double Datasette::getSpeed () const noexcept
{
	constexpr auto	sameClock = 0.001;

	const auto	speed = clockFrequency / tape->getClockFrequency ();

	return std::abs ( speed - 1.0 ) < sameClock ? 1.0 : speed;
}
//-----------------------------------------------------------------------------

event_clock_t Datasette::getLength ( const size_t pulse ) const noexcept
{
	return std::max ( event_clock_t ( tape->getPulses ()[ pulse ] * getSpeed () + 0.5 ), event_clock_t ( 1 ) );
}
//-----------------------------------------------------------------------------

// The buttons and the tape stay as they are
void Datasette::reset () noexcept
{
	stop ();
	eventScheduler.cancel ( motorEvent );

	isMotorWanted = false;
	isMotorOn = false;
	isWatched = false;
	numAlike = 0;
}
//-----------------------------------------------------------------------------

void Datasette::setMotor ( const bool isOn ) noexcept
{
	if ( isOn == isMotorWanted )
		return;

	isMotorWanted = isOn;
	eventScheduler.cancel ( motorEvent );

	if ( isMotorWanted != isMotorOn )
		eventScheduler.schedule ( motorEvent, motorDelay, EVENT_CLOCK_PHI1 );
}
//-----------------------------------------------------------------------------

void Datasette::onMotor () noexcept
{
	stop ();
	isMotorOn = isMotorWanted;
	start ();
}
//-----------------------------------------------------------------------------

void Datasette::start () noexcept
{
	if ( ! isRunning () )
		return;

	segmentStart = getTime ();

	if ( button == Button::play )
	{
		schedulePulse ();
		return;
	}

	lastEdge = segmentStart - passed;
	recorded.clear ();
}
//-----------------------------------------------------------------------------

void Datasette::stop () noexcept
{
	if ( ! isRunning () )
		return;

	if ( button == Button::record )
	{
		keepRecording ();
		return;
	}

	eventScheduler.cancel ( pulseEvent );
	passed += getTime () - segmentStart;
}
//-----------------------------------------------------------------------------

void Datasette::schedulePulse () noexcept
{
	if ( nextPulse >= tape->getPulses ().size () )
	{
		button = Button::stop;
		return;
	}

	eventScheduler.schedule ( pulseEvent, unsigned ( std::max ( getLength ( nextPulse ) - passed, event_clock_t ( 1 ) ) ), EVENT_CLOCK_PHI1 );
}
//-----------------------------------------------------------------------------

void Datasette::onPulse () noexcept
{
	const auto	isSeen = machine.pulseTape ();

	numAlike = isSeen == wasWatched ? numAlike + 1 : 1;
	wasWatched = isSeen;

	if ( numAlike >= watchedAfter )
		isWatched = isSeen;

	positionInSeconds += tape->getPulses ()[ nextPulse ] / tape->getClockFrequency ();
	++nextPulse;

	passed = 0;
	segmentStart = getTime ();
	schedulePulse ();
}
//-----------------------------------------------------------------------------

void Datasette::setWriteLine ( const bool isHigh ) noexcept
{
	if ( isHigh == isWriteLineHigh )
		return;

	isWriteLineHigh = isHigh;

	// The recorder turns it over, on the tape that's a falling edge
	if ( ! isHigh || ! isRunning () || button != Button::record )
		return;

	const auto	now = getTime ();

	recorded.push_back ( uint32_t ( double ( now - lastEdge ) / getSpeed () + 0.5 ) );
	lastEdge = now;
}
//-----------------------------------------------------------------------------

// Puts it over what was at the same place before, then the head is behind it
void Datasette::keepRecording () noexcept
{
	if ( ! isRunning () || button != Button::record )
		return;

	const auto	now = getTime ();
	const auto	speed = getSpeed ();
	const auto&	pulses = tape->getPulses ();
	const auto	first = nextPulse;

	// The old pulse the head has stopped in
	auto	last = first;
	auto	rest = now - segmentStart + passed;

	for ( ; last < pulses.size () && rest >= getLength ( last ); ++last )
		rest -= getLength ( last );

	for ( const auto pulse : recorded )
		positionInSeconds += pulse / tape->getClockFrequency ();

	nextPulse = first + recorded.size ();
	passed = 0;

	if ( last < pulses.size () )
	{
		passed = now - lastEdge;
		recorded.push_back ( uint32_t ( double ( passed + getLength ( last ) - rest ) / speed + 0.5 ) );
	}

	tape->replacePulses ( first, last - first + 1, recorded );
	tapeSeconds = tape->getSeconds ();
	recorded.clear ();
}
//-----------------------------------------------------------------------------

}
