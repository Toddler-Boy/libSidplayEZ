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
	: mmu ( eventScheduler, ioArea )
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

	if ( serialDevice )
		serialDevice->setClockFrequency ( clockFrequency );

	if ( tapeDevice )
		tapeDevice->setClockFrequency ( clockFrequency );
}
//-----------------------------------------------------------------------------

void Machine::setCiaModel ( const CiaModel model ) noexcept
{
	ciaModel = model;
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

	connectExpansionPort ();
}
//-----------------------------------------------------------------------------

void Machine::connectExpansionPort () noexcept
{
	expansionPage.expansion = ramExpansion;
	expansionPage.cartridge = cartridge;
	expansionPage.openBus = &openBus;

	for ( const auto page : { 0xE, 0xF } )
		ioArea.setBank ( page, ramExpansion ? static_cast<Bank*> ( &expansionPage ) : cartridge ? static_cast<Bank*> ( cartridge ) : &openBus );
}
//-----------------------------------------------------------------------------

void Machine::ExpansionPage::poke ( const uint16_t address, const uint8_t value ) noexcept
{
	expansion->poke ( address, value );

	if ( cartridge )
		cartridge->poke ( address, value );
}
//-----------------------------------------------------------------------------

uint8_t Machine::ExpansionPage::peek ( const uint16_t address ) noexcept
{
	if ( expansion->answers ( address, cartridge != nullptr ) )
		return expansion->peek ( address );

	return cartridge ? cartridge->peek ( address ) : openBus->peek ( address );
}
//-----------------------------------------------------------------------------

void Machine::setVideoChip ( VideoChip& chip ) noexcept
{
	videoChip = &chip;
	mmu.setVideoChip ( chip );
	colorRam.setVideoChip ( chip );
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

void Machine::setCartridge ( Cartridge* const newCartridge ) noexcept
{
	cartridge = newCartridge;
	mmu.setCartridge ( cartridge );

	connectExpansionPort ();
}
//-----------------------------------------------------------------------------

void Machine::setRamExpansion ( RamExpansion* const expansion ) noexcept
{
	ramExpansion = expansion;

	mmu.setTrigger ( Mmu::Trigger::off );
	mmu.setRamExpansion ( ramExpansion );
	connectExpansionPort ();
}
//-----------------------------------------------------------------------------

void Machine::setSerialDevice ( SerialDevice* const device ) noexcept
{
	serialDevice = device;

	if ( serialDevice )
		serialDevice->setClockFrequency ( clockFrequency );
}
//-----------------------------------------------------------------------------

void Machine::setTapeDevice ( TapeDevice* const device ) noexcept
{
	tapeDevice = device;
	mmu.setTapeDevice ( device );

	if ( tapeDevice )
		tapeDevice->setClockFrequency ( clockFrequency );
}
//-----------------------------------------------------------------------------

bool Machine::pulseTape () noexcept
{
	const auto	isSeen = ! cia1.isFlagSet ();

	cia1.setFlag ();

	return isSeen;
}
//-----------------------------------------------------------------------------

void Machine::writeSerialPort ( const uint8_t pins ) noexcept
{
	if ( ! serialDevice )
		return;

	// The device sees it in the next cycle
	const auto	time = eventScheduler.getTime ( EVENT_CLOCK_PHI2 ) + 1;

	serialDevice->setLines ( time, { .attention = ( pins & 0x08 ) == 0, .clock = ( pins & 0x10 ) == 0, .data = ( pins & 0x20 ) == 0 } );
}
//-----------------------------------------------------------------------------

uint8_t Machine::readSerialPort ( const uint8_t pins ) noexcept
{
	if ( ! serialDevice )
		return pins;

	const auto	lines = serialDevice->getLines ( eventScheduler.getTime ( EVENT_CLOCK_PHI2 ) );

	return uint8_t ( pins & ~( ( lines.clock ? 0 : 0x40 ) | ( lines.data ? 0 : 0x80 ) ) );
}
//-----------------------------------------------------------------------------

void Machine::reset () noexcept
{
	if ( tapeDevice )
		tapeDevice->reset ();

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

	if ( cartridge )
		cartridge->reset ();

	if ( ramExpansion )
		ramExpansion->reset ();

	// The CIA's port pulls all lines down until the Kernal has set it up
	if ( serialDevice )
	{
		serialDevice->reset ();
		writeSerialPort ( 0xFF );
	}

	numIrqs = 0;
	isBusAvailable = true;
	isDmaActive = false;
	busTakenCycle = 0;
	isBusLate = false;

	lastIrqCycles = 0;
	irqStart = 0;

	fastCycles = 0;
	fastStart = 0;
}
//-----------------------------------------------------------------------------

void Machine::run ( const unsigned cycles ) noexcept
{
	eventScheduler.run ( cycles );
	videoChip->catchUp ();

	if ( serialDevice )
		serialDevice->runUntil ( eventScheduler.getTime ( EVENT_CLOCK_PHI1 ) );
}
//-----------------------------------------------------------------------------

Cia::Connection::Ports Machine::ControlsConnection::readPorts ( const Ports outputs ) noexcept
{
	if ( ! machine.controls.areUsed () )
		return outputs;

	const auto	ports = machine.controls.apply ( { outputs.a, outputs.b } );

	return { ports.a, ports.b };
}
//-----------------------------------------------------------------------------

// It only gets through to port B with a pressed key
void Machine::ControlsConnection::writePortA ( const Ports outputs, bool ) noexcept
{
	if ( machine.controls.areUsed () )
		updateLightpen ( outputs );
}
//-----------------------------------------------------------------------------

// The light pen is connected to the fire button of joystick 1
void Machine::ControlsConnection::updateLightpen ( const Ports outputs ) noexcept
{
	machine.setLightpen ( ( readPorts ( outputs ).b & 0x10 ) != 0 );
}
//-----------------------------------------------------------------------------

// The two lines for the video chip's memory are inverted
void Machine::SystemConnection::writePortA ( const Ports outputs, const bool isByDirection ) noexcept
{
	machine.setVideoBank ( uint16_t ( ( ~outputs.a & 3 ) << 14 ), isByDirection );
	machine.writeSerialPort ( outputs.a );
}
//-----------------------------------------------------------------------------

void Machine::SystemConnection::setIrq ( const bool isActive ) noexcept
{
	if ( isActive )
		machine.triggerNmi ();
}
//-----------------------------------------------------------------------------

void Machine::setKey ( const Key key, const bool isPressed ) noexcept
{
	controls.setKey ( key, isPressed );
	controlsConnection.updateLightpen ( cia1.getOutputs () );
}
//-----------------------------------------------------------------------------

void Machine::setJoystick ( const int port, const uint8_t pressed ) noexcept
{
	controls.setJoystick ( port, pressed );
	controlsConnection.updateLightpen ( cia1.getOutputs () );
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

void Machine::setBusAvailable ( const bool state, const bool isLate ) noexcept
{
	if ( state == isBusAvailable )
		return;

	isBusAvailable = state;
	isBusLate = isLate;

	if ( ! isBusAvailable )
		busTakenCycle = eventScheduler.getTime ( EVENT_CLOCK_PHI2 );

	// The CPU only notices if nobody else has stopped it
	if ( ! isDmaActive )
		cpu.setRdy ( state );
}
//-----------------------------------------------------------------------------

void Machine::setDma ( const bool isActive ) noexcept
{
	isDmaActive = isActive;

	if ( isBusAvailable )
		cpu.setRdy ( ! isDmaActive );

	cpu.setDma ( isDmaActive );
}
//-----------------------------------------------------------------------------

void Machine::setFastCpu ( const bool isFast, const unsigned cyclesSinceRefresh, const unsigned cyclesPerLine ) noexcept
{
	fastCycles = getFastCycles ();
	fastStart = eventScheduler.getTime ( EVENT_CLOCK_PHI1 );

	cpu.setFast ( isFast, cyclesSinceRefresh, cyclesPerLine );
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
