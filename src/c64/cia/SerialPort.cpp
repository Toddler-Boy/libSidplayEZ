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

#include "SerialPort.h"

#include "Cia.h"

namespace libUltraSID::c64
{

SerialPort::SerialPort ( EventScheduler& scheduler, Cia& _parent ) noexcept
	: eventScheduler ( scheduler )
	, parent ( _parent )
	, flipCntEvent ( *this, &SerialPort::flipCnt )
	, flipFakeEvent ( *this, &SerialPort::flipFake )
	, startSdrEvent ( *this, &SerialPort::loadSdr )
{
}
//-----------------------------------------------------------------------------

void SerialPort::reset () noexcept
{
	count = 0;
	cnt = 1;
	cntHistory = 0;
	isLoaded = false;
	isPending = false;
	isForcedToFinish = false;

	lastSync = eventScheduler.getTime ( EVENT_CLOCK_PHI1 );
}
//-----------------------------------------------------------------------------

void SerialPort::event () noexcept
{
	parent.serialPortDone ();
}
//-----------------------------------------------------------------------------

void SerialPort::syncCntHistory () noexcept
{
	const auto	now = eventScheduler.getTime ( EVENT_CLOCK_PHI1 );

	for ( ; lastSync < now; ++lastSync )
		cntHistory = uint8_t ( cntHistory << 1 | cnt );
}
//-----------------------------------------------------------------------------

void SerialPort::startSdr () noexcept
{
	eventScheduler.schedule ( startSdrEvent, 1 );
}
//-----------------------------------------------------------------------------

void SerialPort::loadSdr () noexcept
{
	if ( isLoaded )
		isPending = true;
	else
		isLoaded = true;
}
//-----------------------------------------------------------------------------

void SerialPort::switchDirection ( const bool isInput ) noexcept
{
	syncCntHistory ();

	if ( isInput )
	{
		const auto	highCycles = is4485 ? 0x7 : 0x6;

		isForcedToFinish = ( cntHistory & highCycles ) != highCycles || ( count != 2 && eventScheduler.remaining ( flipCntEvent ) == 1 );
	}
	else if ( isForcedToFinish )
	{
		eventScheduler.cancel ( *this );
		eventScheduler.schedule ( *this, 2 );
		isForcedToFinish = false;
	}

	cnt = 1;
	cntHistory |= 1;

	eventScheduler.cancel ( flipCntEvent );
	eventScheduler.cancel ( flipFakeEvent );

	count = 0;
	isLoaded = false;
	isPending = false;
}
//-----------------------------------------------------------------------------

void SerialPort::handle () noexcept
{
	if ( count == 0 && isLoaded )
		count = 16;

	if ( count == 0 )
		return;

	if ( eventScheduler.isPending ( flipFakeEvent ) || eventScheduler.isPending ( flipCntEvent ) )
	{
		eventScheduler.cancel ( flipFakeEvent );
		eventScheduler.schedule ( flipFakeEvent, 2 );
	}
	else
	{
		eventScheduler.schedule ( flipCntEvent, 2 );
	}
}
//-----------------------------------------------------------------------------

void SerialPort::flipCnt () noexcept
{
	if ( count == 0 )
		return;

	syncCntHistory ();

	cnt ^= 1;

	if ( --count == 1 )
	{
		eventScheduler.cancel ( *this );
		eventScheduler.schedule ( *this, 2 );

		isLoaded = isPending;
		isPending = false;
	}
}
//-----------------------------------------------------------------------------

}
