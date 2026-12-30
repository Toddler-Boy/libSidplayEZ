#pragma once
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

#include <cstdint>

#include "../../EventCallback.h"
#include "../../EventScheduler.h"
#include "CiaModel.h"

namespace libUltraSID::c64
{

class Cia;

// Based on Denise
class SerialPort final : private Event
{
public:
	SerialPort ( EventScheduler& scheduler, Cia& parent ) noexcept;

	void setModel ( const CiaModel model ) noexcept	{	is4485 = model == CiaModel::mos6526W4485;	}
	void reset () noexcept;

	void startSdr () noexcept;
	void switchDirection ( bool isInput ) noexcept;

	// With every underflow of timer A
	void handle () noexcept;

private:
	EventScheduler&	eventScheduler;
	Cia&			parent;
	bool			is4485 = false;

	EventCallback<SerialPort>	flipCntEvent;
	EventCallback<SerialPort>	flipFakeEvent;
	EventCallback<SerialPort>	startSdrEvent;

	event_clock_t	lastSync;

	int		count;			// edges of CNT until the byte is out, two per bit
	uint8_t	cnt;
	uint8_t	cntHistory;		// one bit per cycle
	bool	isLoaded;
	bool	isPending;
	bool	isForcedToFinish;

	void event () noexcept override;

	void flipCnt () noexcept;
	void flipFake () noexcept	{}
	void loadSdr () noexcept;

	void syncCntHistory () noexcept;
};
//-----------------------------------------------------------------------------

}
