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

	// Where run () ends, 0 outside of it
	event_clock_t runEnd = 0;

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
	* May events that change nothing be left out? The start-up counts them, so not there.
	*/
	[[ nodiscard ]] sidinline bool canSkip () const noexcept { return runEnd != 0; }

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
	* Move on by as many rounds of a loop as fit in front of the next event.
	*
	* @param cycles the length of a round
	*/
	sidinline void skipRounds ( const unsigned int cycles ) noexcept
	{
		if ( ! canSkip () )
			return;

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
