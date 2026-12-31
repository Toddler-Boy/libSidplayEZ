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

#include "Player.h"

#include <cassert>
#include <thread>

#include "../sid/FilterModelConfig6581.h"
#include "../sid/FilterModelConfig8580.h"
#include "driver/PsidDriver.h"

namespace libUltra64::player
{

Player::Player ()
	: vic ( machine, machine.getScheduler () )
{
	machine.setVideoChip ( vic );

	// Builds the tables that all chips share, if there aren't any yet
	const auto	other = std::jthread ( [] { [[ maybe_unused ]] const sid::FilterModelConfig6581	config; } );

	[[ maybe_unused ]] const sid::FilterModelConfig8580	config;
}
//-----------------------------------------------------------------------------

void Player::setRoms ( const void* const kernal, const void* const basic, const void* const characters )
{
	auto&	memory = machine.getMemory ();

	memory.setKernal ( static_cast<const uint8_t*> ( kernal ) );
	memory.setBasic ( static_cast<const uint8_t*> ( basic ) );
	memory.setCharacters ( static_cast<const uint8_t*> ( characters ) );

	hasKernal = kernal != nullptr;
}
//-----------------------------------------------------------------------------

tune::Error Player::load ( const std::string& filename )
{
	ready = false;

	return resolver.load ( filename );
}
//-----------------------------------------------------------------------------

tune::Error Player::load ( const std::string& filename, std::vector<uint8_t> file )
{
	ready = false;

	return resolver.load ( filename, std::move ( file ) );
}
//-----------------------------------------------------------------------------

tune::Error Player::selectSong ( const unsigned song, const bool hasFilter )
{
	ready = false;

	if ( ! resolver.selectSong ( song ) )
		return "There's no tune";

	const auto&	info = resolver.getInfo ();

	machine.setModel ( info.isNtsc ? c64::Machine::Model::ntscM : c64::Machine::Model::palB );
	createChips ( hasFilter );
	setChipSettings ( resolver.getChipSettings () );

	if ( const auto error = start () )
		return error;

	setDigiMode ( info.digiMode );
	mixer.setFmLevel ( info.fmAdjust );

	ready = true;
	return nullptr;
}
//-----------------------------------------------------------------------------

void Player::createChips ( const bool hasFilter )
{
	const auto&	info = resolver.getInfo ();
	const auto	clockFrequency = double ( float ( machine.getClockFrequency () ) );

	machine.removeSoundChips ();
	mixer.removeChips ();
	mixer.setChannels ( info.channels );

	chips.clear ();
	soundExpander.reset ();

	for ( auto i = size_t ( 0 ); i < info.models.size (); ++i )
	{
		const auto&	chip = chips.emplace_back ( sid::Chip::create ( info.models[ i ], hasFilter, machine.getScheduler () ) );

		chip->setRates ( clockFrequency, sampleRate );
		machine.addSid ( *chip, info.addresses[ i ] );
		mixer.addSid ( *chip );
	}

	if ( info.usesFm )
	{
		soundExpander = std::make_unique<fm::SoundExpander> ( machine.getScheduler (), machine.getOpenBus () );

		soundExpander->setRates ( clockFrequency, sampleRate );
		machine.setSoundExpander ( *soundExpander );
		mixer.setSoundExpander ( *soundExpander );
	}
}
//-----------------------------------------------------------------------------

// By events and not by cycles, some tunes only play right with exactly this start
void Player::runEvents ( const unsigned count )
{
	// Few enough for the sample buffers
	constexpr auto	blockCycles = 20'000u;

	auto&	scheduler = machine.getScheduler ();
	scheduler.setEventCount ( count );

	for ( auto isRunning = true; isRunning; )
	{
		isRunning = scheduler.runCounted ( blockCycles );

		// The SIDs catch up by themselves when something is written, and are much faster in one go
		if ( soundExpander || ! isRunning )
			mixer.clockChips ();

		mixer.discardSamples ();
	}
}
//-----------------------------------------------------------------------------

tune::Error Player::start ()
{
	constexpr auto	settleEvents = 500'200u;

	const auto&	info = resolver.getInfo ();
	auto&		memory = machine.getMemory ();

	if ( info.loadAddress + info.dataLength > 0x10000 )
		return "The tune doesn't fit into the C64's memory";

	machine.reset ();
	runEvents ( settleEvents );

	auto	driver = driver::PsidDriver ( info );
	if ( ! driver.relocate () )
		return "There's no free memory left for the driver";

	driver.install ( memory, ! info.isNtsc );
	resolver.getTune ().copyTo ( memory );

	// What the driver adds to an IRQ: its entry, the registers, the banks and the acknowledge. The real
	// Kernal has a check for BRK that our stub doesn't
	irqOverhead = 0;
	if ( info.environment < tune::Environment::rsid && info.playAddress != 0 )
		irqOverhead = uint16_t ( ( info.isTimerDriven ? 65 : 60 ) + ( hasKernal ? 11 : 0 ) );

	machine.resetCpu ();

	// The Kernal would do that, but the driver starts without it
	memory.cpuWrite ( 0, 0x2F );
	memory.cpuWrite ( 1, 0x37 );

	// Until the init routine is done
	if ( const auto handshake = driver.getHandshakeAddress (); memory.readRam ( handshake ) == 0 )
	{
		constexpr auto	eventsPerCheck = 100'000u;
		constexpr auto	maxChecks = 10'000;		// far more than any real one needs

		for ( auto checks = 0; memory.readRam ( handshake ) == 0 && ! machine.isJammed (); ++checks )
		{
			if ( checks == maxChecks )
				return "The tune's init routine never comes back";

			runEvents ( eventsPerCheck );
		}

		// Its writes to the volume have to ring out, for the high-pass behind the chip that takes a while
		runEvents ( settleEvents );

		// Now the driver can start to play
		memory.writeRam ( handshake, 2 );
	}

	for ( const auto& chip : chips )
		chip->startDeclick ();

	startTime = machine.getTimeMs ();

	return nullptr;
}
//-----------------------------------------------------------------------------

uint32_t Player::render ( const std::span<float> left, const std::span<float> right, const std::span<const std::span<int8_t>> digis )
{
	assert ( ready && ! left.empty () );

	if ( ! ready || left.empty () )
		return 0;

	constexpr auto	blockCycles = 3'000u;

	mixer.begin ( left, right, digis );

	while ( ! mixer.isFinished () && ! machine.isJammed () )
	{
		if ( mixer.needsMoreSamples () )
			machine.run ( blockCycles );

		mixer.clockChips ();
		mixer.mix ();
	}

	return mixer.getNumSamples ();
}
//-----------------------------------------------------------------------------

Player::Registers Player::getRegisters ( const int chipNo ) const noexcept
{
	constexpr auto	firstEnvelope = size_t ( 0x1D );

	const auto&	chip = *chips[ size_t ( chipNo ) ];

	Registers	registers;
	std::ranges::copy ( chip.getRegisters (), registers.begin () );

	for ( auto voice = 0; voice < 3; ++voice )
		registers[ firstEnvelope + size_t ( voice ) ] = uint8_t ( chip.getEnvelope ( voice ) * 255.0f );

	return registers;
}
//-----------------------------------------------------------------------------

fm::Voices Player::getFmVoices () const noexcept
{
	return soundExpander ? soundExpander->getVoices () : fm::Voices {};
}
//-----------------------------------------------------------------------------

uint16_t Player::getIrqCycles () const noexcept
{
	return uint16_t ( std::max ( machine.getLastIrqCycles () - irqOverhead, 0 ) );
}
//-----------------------------------------------------------------------------

void Player::setChipSettings ( const sid::Settings& settings )
{
	for ( const auto& chip : chips )
		chip->setSettings ( settings );
}
//-----------------------------------------------------------------------------

void Player::setDacLeakage ( const double amount )
{
	for ( const auto& chip : chips )
		chip->setDacLeakage ( amount );
}
//-----------------------------------------------------------------------------

void Player::setDigiMode ( const sid::DigiMode mode ) noexcept
{
	for ( const auto& chip : chips )
		chip->getDigi ().setMode ( mode );

	mixer.setFmDigi ( mode == sid::DigiMode::fm );
}
//-----------------------------------------------------------------------------

void Player::setDigiScanMode ( const sid::DigiMode mode ) noexcept
{
	for ( const auto& chip : chips )
		chip->getDigi ().setScanMode ( mode );

	mixer.setFmDigi ( mode == sid::DigiMode::fm );
}
//-----------------------------------------------------------------------------

void Player::setDigiSmoothing ( const bool isOn ) noexcept
{
	for ( const auto& chip : chips )
		chip->getDigi ().setSmoothing ( isOn );
}
//-----------------------------------------------------------------------------

}
