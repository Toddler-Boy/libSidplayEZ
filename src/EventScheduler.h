#pragma once
/*
 * This file is part of libsidplayfp, a SID player engine.
 *
 *  Copyright (C) 2011-2015 Leandro Nini
 *  Copyright (C) 2009 Antti S. Lankila
 *  Copyright (C) 2001 Simon White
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
 *  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 */

#include <algorithm>

#include "Event.h"

#include "EZ/config.h"

namespace libsidplayfp
{

/**
* C64 system runs actions at system clock high and low
* states. The PHI1 corresponds to the auxiliary chip activity
* and PHI2 to CPU activity. For any clock, PHI1s are before
* PHI2s.
*/
using event_phase_t = enum : uint8_t
{
	EVENT_CLOCK_PHI1 = 0,
	EVENT_CLOCK_PHI2 = 1
};


/**
* Fast EventScheduler, which maintains a linked list of Events.
* This scheduler takes negligible time even when it is used to
* schedule events for nearly every clock.
*
* Events occur on an internal clock which is 2x the visible clock.
* The visible clock is divided to two phases called phi1 and phi2.
*
* The phi1 clocks are used by VIC and CIA chips, phi2 clocks by CPU.
*
* Scheduling an event for a phi1 clock when system is in phi2 causes the
* event to be moved to the next phi1 cycle. Correspondingly, requesting
* a phi1 time when system is in phi2 returns the value of the next phi1.
*/
class EventScheduler final
{
private:
	// The first event of the chain.
	Event*	firstEvent = nullptr;

	// EventScheduler's current clock.
	event_clock_t currentTime = 0;

	// How far an event may move the time on by itself, 0 outside of the run functions
	event_clock_t runEnd = 0;

	// How many events runCounted () may still fire, 0 outside of the start-up
	unsigned int eventsLeft = 0;

	/**
	* Scan the event queue and schedule event for execution.
	*
	* @param event The event to add
	*/
	sidinline void schedule ( Event& event ) noexcept
	{
		// find the right spot where to tuck this new event
		Event** scan = &firstEvent;
		for ( ;;)
		{
			if ( ( *scan == nullptr ) || ( ( *scan )->triggerTime > event.triggerTime ) )
			{
				event.next = *scan;
				*scan = &event;
				break;
			}
			scan = &( ( *scan )->next );
		}
	}

public:
	/**
	* Add event to pending queue.
	*
	* At PHI2, specify cycles=0 and Phase=PHI1 to fire on the very next PHI1.
	*
	* @param event the event to add
	* @param cycles how many cycles from now to fire
	* @param phase the phase when to fire the event
	*/
	sidinline void schedule ( Event& event, unsigned int cycles, event_phase_t phase ) noexcept
	{
		// this strange formulation always selects the next available slot regardless of specified phase.
		event.triggerTime = currentTime + ( ( currentTime & 1 ) ^ phase ) + ( cycles << 1 );
		schedule ( event );
	}

	/**
	* Add event to pending queue in the same phase as current event.
	*
	* @param event the event to add
	* @param cycles how many cycles from now to fire
	*/
	sidinline void schedule ( Event& event, unsigned int cycles ) noexcept
	{
		event.triggerTime = currentTime + ( cycles << 1 );
		schedule ( event );
	}

	/**
	* Cancel event if pending.
	*
	* @param event the event to cancel
	*/
	sidinline void cancel ( Event& event ) noexcept
	{
		auto    scan = &firstEvent;

		while ( *scan )
		{
			if ( &event == *scan )
			{
				*scan = ( *scan )->next;
				break;
			}
			scan = &( ( *scan )->next );
		}
	}

	/**
	* Cancel all pending events and reset time.
	*/
	void reset () noexcept
	{
		firstEvent = nullptr;
		currentTime = 0;
		eventsLeft = 0;
	}

	/**
	* Fire next event, advance system time to that event.
	*/
	sidinline void clock () noexcept
	{
		auto&	event = *firstEvent;
		firstEvent = firstEvent->next;
		currentTime = event.triggerTime;
		event.event ();
	}

	/**
	* Fire the events of that many cycles.
	*/
	sidinline void run ( const unsigned int cycles ) noexcept
	{
		runEnd = currentTime + 2 * event_clock_t ( cycles );

		while ( firstEvent->triggerTime < runEnd )
			clock ();

		currentTime = runEnd;
		runEnd = 0;
	}

	/**
	* Start counting: runCounted () stops for good after that many events.
	*/
	void setEventCount ( const unsigned int events ) noexcept	{	eventsLeft = events;	}

	/**
	* Fire the events of about that many cycles, up to the last counted one. Events that are left
	* out count as well.
	*
	* @return true when there are more to come
	*/
	bool runCounted ( const unsigned int cycles ) noexcept
	{
		const auto	blockEnd = firstEvent->triggerTime + 2 * event_clock_t ( cycles );

		while ( eventsLeft && firstEvent->triggerTime < blockEnd )
		{
			const auto	start = firstEvent->triggerTime;

			// An event that goes on by itself would have fired in each of these cycles
			--eventsLeft;
			runEnd = std::min ( blockEnd, start + 2 * event_clock_t ( eventsLeft ) + 1 );

			clock ();

			eventsLeft -= (unsigned int)( ( currentTime - start ) >> 1 );
		}

		runEnd = 0;
		return eventsLeft != 0;
	}

	/**
	* May the events of that many cycles be left out? Not when the last counted one could be among them.
	*/
	[[ nodiscard ]] sidinline bool canSkip ( const unsigned int cycles ) const noexcept
	{
		constexpr auto	maxEventsPerCycle = 8u;

		return ! eventsLeft || eventsLeft > maxEventsPerCycle * cycles;
	}

	[[ nodiscard ]] sidinline bool isCounting () const noexcept	{	return eventsLeft != 0;	}

	/**
	* Account for events that were left out.
	*/
	sidinline void countSkipped ( const unsigned int events ) noexcept	{	eventsLeft -= events;	}

	/**
	* Move on by a cycle, for an event that would only fire again then.
	*
	* @return false if something else comes first, the event has to be scheduled then
	*/
	[[ nodiscard ]] sidinline bool nextCycle () noexcept
	{
		const auto	next = currentTime + 2;

		if ( next >= runEnd || next >= firstEvent->triggerTime )
			return false;

		currentTime = next;
		return true;
	}

	/**
	* How many times would nextCycle () work?
	*/
	[[ nodiscard ]] sidinline int freeCycles () const noexcept	{	return int ( ( std::min ( runEnd, firstEvent->triggerTime ) - currentTime - 1 ) >> 1 );	}

	/**
	* Move on by that many cycles or less
	*/
	sidinline void skipCycles ( const int cycles ) noexcept		{	currentTime += 2 * event_clock_t ( cycles );	}

	/**
	* Move on by as many rounds of a loop as fit in front of the next event.
	*
	* @param cycles the length of a round
	*/
	sidinline void skipRounds ( const unsigned int cycles ) noexcept
	{
		const auto	round = 2 * event_clock_t ( cycles );
		const auto	limit = std::min ( runEnd, firstEvent->triggerTime );

		currentTime += ( limit - currentTime - 1 ) / round * round;
	}

	/**
	* Check if an event is in the queue.
	*
	* @param event the event
	* @return true when pending
	*/
	[[ nodiscard ]] sidinline bool isPending ( Event& event ) const noexcept
	{
		auto	scan = firstEvent;
		while ( scan )
		{
			if ( &event == scan )
				return true;

			scan = scan->next;
		}

		return false;
	}

	/**
	* Get time with respect to a specific clock phase.
	*
	* @param phase the phase
	* @return the time according to specified phase.
	*/
	[[ nodiscard ]] sidinline event_clock_t getTime ( event_phase_t phase ) const noexcept {	return ( currentTime + ( phase ^ 1 ) ) >> 1;	}

	/**
	* Return current clock phase.
	*
	* @return The current phase
	*/
	[[ nodiscard ]] sidinline event_phase_t phase () const noexcept { return static_cast<event_phase_t>( currentTime & 1 ); }
	[[ nodiscard ]] sidinline event_clock_t remaining ( Event& event ) const noexcept { return event.triggerTime - currentTime; }
};
}
