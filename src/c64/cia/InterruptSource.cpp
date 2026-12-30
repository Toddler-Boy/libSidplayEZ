/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2021 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2009-2014 VICE Project
* Copyright 2007-2010 Antti Lankila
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

#include "InterruptSource.h"

#include "Cia.h"

namespace libUltraSID::c64
{

InterruptSource::InterruptSource ( EventScheduler& scheduler, Cia& _parent ) noexcept
	: eventScheduler ( scheduler )
	, parent ( _parent )
	, interruptEvent ( *this, &InterruptSource::interrupt )
	, updateFlagsEvent ( *this, &InterruptSource::updateFlags )
	, setIrqEvent ( *this, &InterruptSource::setIrq )
	, clearIrqEvent ( *this, &InterruptSource::clearIrq )
{
}
//-----------------------------------------------------------------------------

void InterruptSource::reset () noexcept
{
	lastClear = 0;
	lastSet = 0;

	mask = 0;
	flags = 0;
	nextFlags = 0;

	eventScheduler.cancel ( updateFlagsEvent );
	eventScheduler.cancel ( setIrqEvent );
	eventScheduler.cancel ( clearIrqEvent );
	eventScheduler.cancel ( interruptEvent );

	isScheduled = false;
	isAsserted = false;
}
//-----------------------------------------------------------------------------

void InterruptSource::trigger ( const Source source ) noexcept
{
	flags |= source;
	nextFlags |= source;

	if ( ( source != none ? source : flags ) & mask )
	{
		if ( ! isScheduled )
		{
			eventScheduler.schedule ( interruptEvent, is8521 ? 0 : 1, EVENT_CLOCK_PHI1 );
			isScheduled = true;
		}
	}
	else if ( source == none && isScheduled && isJustSet () )
	{
		eventScheduler.cancel ( interruptEvent );
		isScheduled = false;
	}

	// While it gets acknowledged, timer B still makes an interrupt but its flag gets lost
	if ( ! is8521 && source == underflowB && isJustCleared () )
	{
		flags &= ~underflowB;
		nextFlags &= ~underflowB;
	}
}
//-----------------------------------------------------------------------------

void InterruptSource::setMask ( const uint8_t value ) noexcept
{
	if ( value & request )
		mask |= value & ~request;
	else
		mask &= ~value;

	if ( ! isJustCleared () )
		trigger ( none );

	lastSet = eventScheduler.getTime ( EVENT_CLOCK_PHI2 );
}
//-----------------------------------------------------------------------------

uint8_t InterruptSource::clear () noexcept
{
	lastClear = eventScheduler.getTime ( EVENT_CLOCK_PHI2 );

	eventScheduler.schedule ( clearIrqEvent, 0, EVENT_CLOCK_PHI1 );

	if ( ! eventScheduler.isPending ( updateFlagsEvent ) )
	{
		eventScheduler.schedule ( updateFlagsEvent, 1, EVENT_CLOCK_PHI1 );
		nextFlags = 0;
	}

	const auto	oldFlags = flags;

	if ( ! is8521 )
		flags &= request;

	return oldFlags;
}
//-----------------------------------------------------------------------------

void InterruptSource::interrupt () noexcept
{
	if ( ! ( flags & request ) )
	{
		flags |= request;

		if ( is8521 )
		{
			nextFlags |= request;

			if ( isJustCleared () )
				eventScheduler.schedule ( setIrqEvent, 1, EVENT_CLOCK_PHI1 );
		}

		setIrq ();
	}

	isScheduled = false;
}
//-----------------------------------------------------------------------------

void InterruptSource::updateFlags () noexcept
{
	flags = nextFlags;

	if ( isJustCleared () )
	{
		eventScheduler.schedule ( updateFlagsEvent, 1, EVENT_CLOCK_PHI1 );
		nextFlags = 0;
	}
}
//-----------------------------------------------------------------------------

void InterruptSource::setIrq () noexcept
{
	if ( isAsserted || isJustCleared () )
		return;

	parent.interrupt ( true );
	isAsserted = true;
}
//-----------------------------------------------------------------------------

void InterruptSource::clearIrq () noexcept
{
	if ( ! isAsserted )
		return;

	parent.interrupt ( false );
	isAsserted = false;
}
//-----------------------------------------------------------------------------

}
