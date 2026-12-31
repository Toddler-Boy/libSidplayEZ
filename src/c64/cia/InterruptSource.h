#pragma once
/*
* This file is part of libUltra64, based on libsidplayfp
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

#include <cstdint>

#include "../../EventCallback.h"
#include "../../EventScheduler.h"
#include "CiaModel.h"

namespace libUltra64::c64
{

class Cia;

// Based on Denise
class InterruptSource final
{
public:
	// The register's bits, one per source
	enum Source : uint8_t
	{
		none		= 0,
		underflowA	= 1 << 0,
		underflowB	= 1 << 1,
		alarm		= 1 << 2,
		serialPort	= 1 << 3,
		flag		= 1 << 4,	// the pin
		request		= 1 << 7,	// the interrupt itself, and set or clear for the mask
	};

	InterruptSource ( EventScheduler& scheduler, Cia& parent ) noexcept;

	void setModel ( const CiaModel model ) noexcept	{	is8521 = model == CiaModel::mos8521;	}

	void reset () noexcept;

	void trigger ( Source source ) noexcept;
	void setMask ( uint8_t value ) noexcept;

	[[ nodiscard ]] bool isSet ( const Source source ) const noexcept	{	return ( flags & source ) != 0;	}

	// Reading the register acknowledges the interrupts
	[[ nodiscard ]] uint8_t clear () noexcept;

private:
	EventScheduler&	eventScheduler;
	Cia&			parent;
	bool			is8521 = false;

	event_clock_t	lastClear = 0;
	event_clock_t	lastSet = 0;

	uint8_t	mask = 0;
	uint8_t	flags = 0;
	uint8_t	nextFlags = 0;	// after an acknowledge

	bool	isScheduled = false;
	bool	isAsserted = false;

	EventCallback<InterruptSource>	interruptEvent;
	EventCallback<InterruptSource>	updateFlagsEvent;
	EventCallback<InterruptSource>	setIrqEvent;
	EventCallback<InterruptSource>	clearIrqEvent;

	void interrupt () noexcept;
	void updateFlags () noexcept;
	void setIrq () noexcept;
	void clearIrq () noexcept;

	// Within the last cycle?
	[[ nodiscard ]] bool isJustCleared () const noexcept	{	return eventScheduler.getTime ( EVENT_CLOCK_PHI2 ) == lastClear + 1;	}
	[[ nodiscard ]] bool isJustSet () const noexcept		{	return eventScheduler.getTime ( EVENT_CLOCK_PHI2 ) == lastSet + 1;		}
};
//-----------------------------------------------------------------------------

}
