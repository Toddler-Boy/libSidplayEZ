#pragma once
/*
* This file is part of libUltra64, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2015 Leandro Nini
* Copyright 2009 Antti Lankila
* Copyright 2001 Simon White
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

#include "config.h"
#include "Event.h"

namespace libUltra64
{

// Every cycle has two halves: the VIC and the CIAs work in the first one, the CPU in the second
enum event_phase_t : uint8_t
{
	EVENT_CLOCK_PHI1 = 0,
	EVENT_CLOCK_PHI2 = 1,
};
//-----------------------------------------------------------------------------

/**
* Runs all events when it's their time. They're in a linked list, which is fast because there are
* never more than a few.
*
* The clock counts half cycles. In the second half of a cycle, the first one means that of the next
* cycle: that's where such an event goes, and what getTime () returns
*/
class EventScheduler final
{
public:
	/**
	* @param cycles from now on, 0 = the next time this phase comes up
	*/
	sidinline void schedule ( Event& event, const unsigned int cycles, const event_phase_t phase ) noexcept
	{
		event.triggerTime = currentTime + ( ( currentTime & 1 ) ^ phase ) + ( cycles << 1 );
		schedule ( event );
	}

	// In the same phase as now
	sidinline void schedule ( Event& event, const unsigned int cycles ) noexcept
	{
		event.triggerTime = currentTime + ( cycles << 1 );
		schedule ( event );
	}

	// Does nothing if it isn't scheduled
	sidinline void cancel ( Event& event ) noexcept
	{
		auto	scan = &firstEvent;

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

	void reset () noexcept
	{
		firstEvent = nullptr;
		currentTime = 0;
		eventsLeft = 0;
	}

	// Moves on to the next event
	sidinline void clock () noexcept
	{
		auto&	event = *firstEvent;
		firstEvent = firstEvent->next;
		currentTime = event.triggerTime;
		event.event ();
	}

	sidinline void run ( const unsigned int cycles ) noexcept
	{
		runEnd = currentTime + 2 * event_clock_t ( cycles );

		while ( firstEvent->triggerTime < runEnd )
			clock ();

		currentTime = runEnd;
		runEnd = 0;
	}

	// Only in an event: the clock gets faster or slower, so run () has to end in front of another cycle
	void setRunEnd ( const event_clock_t cycle ) noexcept		{	runEnd = 2 * cycle;	}

	// From here on runCounted () runs that many events and no more
	void setEventCount ( const unsigned int events ) noexcept	{	eventsLeft = events;	}

	/**
	* Runs the events of about that many cycles, up to the last counted one. Events that are left out
	* count as well
	*
	* @return true if there are more to come
	*/
	[[ nodiscard ]] bool runCounted ( const unsigned int cycles ) noexcept
	{
		const auto	blockEnd = firstEvent->triggerTime + 2 * event_clock_t ( cycles );

		while ( eventsLeft && firstEvent->triggerTime < blockEnd )
		{
			const auto	start = firstEvent->triggerTime;

			// An event that goes on by itself would have run in each of these cycles
			--eventsLeft;
			runEnd = std::min ( blockEnd, start + 2 * event_clock_t ( eventsLeft ) + 1 );

			clock ();

			eventsLeft -= (unsigned int)( ( currentTime - start ) >> 1 );
		}

		runEnd = 0;
		return eventsLeft != 0;
	}

	// May the events of that many cycles be left out? Not if the last counted one could be among them
	[[ nodiscard ]] sidinline bool canSkip ( const unsigned int cycles ) const noexcept
	{
		constexpr auto	maxEventsPerCycle = 8u;

		return ! eventsLeft || eventsLeft > maxEventsPerCycle * cycles;
	}

	[[ nodiscard ]] sidinline bool isCounting () const noexcept				{	return eventsLeft != 0;	}
	sidinline void countSkipped ( const unsigned int events ) noexcept		{	eventsLeft -= events;	}

	/**
	* Moves on by a cycle, for an event that would only run again then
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

	// How many times would nextCycle () work?
	[[ nodiscard ]] sidinline int freeCycles () const noexcept		{	return int ( ( std::min ( runEnd, firstEvent->triggerTime ) - currentTime - 1 ) >> 1 );	}

	// No more than freeCycles ()
	sidinline void skipCycles ( const int cycles ) noexcept			{	currentTime += 2 * event_clock_t ( cycles );	}

	// Moves on by as many rounds of a loop as fit in front of the next event, a round takes that many cycles
	sidinline void skipRounds ( const unsigned int cycles ) noexcept
	{
		const auto	round = 2 * event_clock_t ( cycles );
		const auto	limit = std::min ( runEnd, firstEvent->triggerTime );

		currentTime += ( limit - currentTime - 1 ) / round * round;
	}

	//
	// For a CPU that works in both halves of a cycle. The first half has an even number
	//
	[[ nodiscard ]] sidinline event_clock_t getHalfCycle () const noexcept		{	return currentTime;	}

	// Something else happens then, or run () ends
	[[ nodiscard ]] sidinline event_clock_t getNextHalfCycle () const noexcept	{	return std::min ( runEnd, firstEvent->triggerTime );	}

	// Stays in front of getNextHalfCycle ()
	sidinline void skipHalfCycles ( const unsigned int halfCycles ) noexcept	{	currentTime += halfCycles;	}

	// In front of all others with the same time
	void scheduleFirst ( Event& event, const unsigned int halfCycles ) noexcept
	{
		event.triggerTime = currentTime + halfCycles;

		auto	scan = &firstEvent;
		while ( *scan && ( *scan )->triggerTime < event.triggerTime )
			scan = &( ( *scan )->next );

		event.next = *scan;
		*scan = &event;
	}

	[[ nodiscard ]] sidinline bool isPending ( const Event& event ) const noexcept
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

	// In cycles
	[[ nodiscard ]] sidinline event_clock_t getTime ( const event_phase_t phase ) const noexcept	{	return ( currentTime + ( phase ^ 1 ) ) >> 1;	}

	[[ nodiscard ]] sidinline event_phase_t phase () const noexcept									{	return static_cast<event_phase_t> ( currentTime & 1 );	}

	// Half cycles until a scheduled event runs
	[[ nodiscard ]] sidinline event_clock_t remaining ( const Event& event ) const noexcept			{	return event.triggerTime - currentTime;	}

private:
	Event*	firstEvent = nullptr;

	event_clock_t	currentTime = 0;

	// How far an event may move the time on by itself, 0 outside of the run functions
	event_clock_t	runEnd = 0;

	// How many events runCounted () may still run, 0 outside of the start-up
	unsigned int	eventsLeft = 0;

	// Behind the ones with the same time, they run in the order they came in
	sidinline void schedule ( Event& event ) noexcept
	{
		auto	scan = &firstEvent;
		for ( ;; )
		{
			if ( *scan == nullptr || ( *scan )->triggerTime > event.triggerTime )
			{
				event.next = *scan;
				*scan = &event;
				break;
			}
			scan = &( ( *scan )->next );
		}
	}
};
//-----------------------------------------------------------------------------

}
