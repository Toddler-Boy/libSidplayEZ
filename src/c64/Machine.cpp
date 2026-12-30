/*
* This file is part of libUltra64, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2022 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2000-2001 Simon White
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

#include "Machine.h"

#include <cassert>

#include "../fm/SoundExpander.h"
#include "../sid/Chip.h"

namespace libUltra64::c64
{

struct ModelData
{
	double				colorBurst;		// Hz, the crystal runs at four times that
	double				divider;		// from the crystal to the system clock
	double				powerLine;		// Hz
	VideoChip::Model	videoModel;
};

// In the order of Machine::Model
static constexpr ModelData	models[] =
{
	{	4'433'618.75,	18.0,	50.0,	VideoChip::Model::mos6569		},	// 283.75 * 15625 Hz + 25 Hz
	{	3'579'545.455,	14.0,	60.0,	VideoChip::Model::mos6567R8	},	// 315 / 88 MHz
	{	3'579'545.455,	14.0,	60.0,	VideoChip::Model::mos6567R56A	},
	{	3'582'056.25,	14.0,	50.0,	VideoChip::Model::mos6572		},
	{	3'575'611.49,	14.0,	50.0,	VideoChip::Model::mos6573		},
};
//-----------------------------------------------------------------------------

Machine::Machine () noexcept
	: cia1 ( *this, eventScheduler, true )
	, cia2 ( *this, eventScheduler, false )
	, mmu ( eventScheduler, ioArea )
	, openBus ( mmu )
	, cpu ( eventScheduler, mmu )
{
	setModel ( Model::palB );
	connectBanks ();
}
//-----------------------------------------------------------------------------

void Machine::setModel ( const Model model ) noexcept
{
	const auto&	data = models[ size_t ( model ) ];

	clockFrequency = data.colorBurst * 4.0 / data.divider;
	videoModel = data.videoModel;

	if ( videoChip )
		videoChip->setModel ( videoModel );

	const auto	powerLineCycles = unsigned ( clockFrequency / data.powerLine );
	cia1.setPowerLineCycles ( powerLineCycles );
	cia2.setPowerLineCycles ( powerLineCycles );
}
//-----------------------------------------------------------------------------

void Machine::setCiaModel ( const CiaModel model ) noexcept
{
	cia1.setModel ( model );
	cia2.setModel ( model );
}
//-----------------------------------------------------------------------------

void Machine::setTodPowerOnSeed ( const uint32_t seed ) noexcept
{
	cia1.setTodPowerOnSeed ( seed );
	cia2.setTodPowerOnSeed ( seed * 2654435761u );
}
//-----------------------------------------------------------------------------

void Machine::connectBanks () noexcept
{
	auto connect = [ this ] ( const int firstPage, const int lastPage, Bank& bank )
	{
		for ( auto page = firstPage; page <= lastPage; ++page )
			ioArea.setBank ( page, &bank );
	};

	connect ( 0x0, 0x3, videoChip ? static_cast<Bank&> ( *videoChip ) : openBus );
	connect ( 0x4, 0x7, openBus );	// the SIDs
	connect ( 0x8, 0xB, colorRam );
	connect ( 0xC, 0xC, cia1 );
	connect ( 0xD, 0xD, cia2 );
	connect ( 0xE, 0xF, openBus );
}
//-----------------------------------------------------------------------------

void Machine::setVideoChip ( VideoChip& chip ) noexcept
{
	videoChip = &chip;
	videoChip->setModel ( videoModel );

	for ( auto page = 0x0; page <= 0x3; ++page )
		ioArea.setBank ( page, videoChip );
}
//-----------------------------------------------------------------------------

void Machine::addSid ( sid::Chip& chip, const uint16_t address )
{
	sids.push_back ( &chip );

	if ( sids.size () == 1 )
	{
		for ( auto page = 0x4; page <= 0x7; ++page )
			ioArea.setBank ( page, &chip );

		return;
	}

	assert ( ( address >= 0xD400 && address < 0xD800 ) || ( address >= 0xDE00 && address < 0xE000 ) );

	const auto	page = address >> 8 & 0xF;
	auto&		sidPage = sidPages[ size_t ( page ) ];

	if ( ! sidPage )
	{
		sidPage = std::make_unique<SidPage> ( ioArea.getBank ( page ) );
		ioArea.setBank ( page, sidPage.get () );
	}

	sidPage->setSid ( address, &chip );
}
//-----------------------------------------------------------------------------

void Machine::setSoundExpander ( fm::SoundExpander& expander ) noexcept
{
	soundExpander = &expander;
	ioArea.setBank ( 0xF, &expander );
}
//-----------------------------------------------------------------------------

void Machine::removeSoundChips () noexcept
{
	connectBanks ();

	sids.clear ();
	sidPages = {};
	soundExpander = nullptr;
}
//-----------------------------------------------------------------------------

void Machine::reset () noexcept
{
	eventScheduler.reset ();

	cia1.reset ();
	cia2.reset ();
	videoChip->reset ();
	colorRam.reset ();
	mmu.reset ();

	for ( const auto sid : sids )
		sid->reset ();

	if ( soundExpander )
		soundExpander->reset ();

	numIrqs = 0;
	isBusAvailable = true;

	lastIrqCycles = 0;
	irqStart = 0;
}
//-----------------------------------------------------------------------------

void Machine::setKey ( const Key key, const bool isPressed ) noexcept
{
	controls.setKey ( key, isPressed );
	cia1.controlsChanged ();
}
//-----------------------------------------------------------------------------

void Machine::setJoystick ( const int port, const uint8_t pressed ) noexcept
{
	controls.setJoystick ( port, pressed );
	cia1.controlsChanged ();
}
//-----------------------------------------------------------------------------

void Machine::setIrq ( const bool state ) noexcept
{
	if ( state )
	{
		if ( numIrqs++ == 0 )
		{
			cpu.triggerIrq ();
			irqStart = eventScheduler.getTime ( EVENT_CLOCK_PHI2 );
		}
	}
	else if ( --numIrqs == 0 )
	{
		lastIrqCycles = uint16_t ( eventScheduler.getTime ( EVENT_CLOCK_PHI2 ) - irqStart );
		cpu.clearIrq ();
	}
}
//-----------------------------------------------------------------------------

void Machine::setBusAvailable ( const bool state ) noexcept
{
	if ( state == isBusAvailable )
		return;

	isBusAvailable = state;
	cpu.setRdy ( state );
}
//-----------------------------------------------------------------------------

void Machine::setLightpen ( const bool isHigh ) noexcept
{
	if ( isHigh )
		videoChip->clearLightpen ();
	else
		videoChip->triggerLightpen ();
}
//-----------------------------------------------------------------------------

}
