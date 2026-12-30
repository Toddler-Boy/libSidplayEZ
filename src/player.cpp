/*
* This file is part of libsidplayfp, a SID player engine.
*
* Copyright 2025-2025 Michael Hartmann
* Copyright 2011-2025 Leandro Nini <drfiemost@users.sourceforge.net>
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

#include <thread>

#include "player.h"

#include "sidplayfp/residfp/DigiMode.h"
#include "sidplayfp/SidTune.h"
#include "sidplayfp/SidTuneInfo.h"

#include "psiddrv.h"
#include "romCheck.h"
#include "sidemu.h"

namespace libsidplayfp
{

// What the PSID driver adds inside the measured IRQ beyond a plain jsr/rts: interrupt
// entry, register save, bank switch and the acknowledge after the play call
constexpr uint16_t	irqOverheadVic = 60;
constexpr uint16_t	irqOverheadCia = 65;
constexpr uint16_t	irqOverheadKernal = 11;	// the real KERNAL's BRK check at $ff48, absent from the built-in stub

Player::Player ()
{
	// Warm-up the tables
	{
		auto t6581 = std::thread ( [] { reSIDfp::FilterModelConfig6581 warmup; } );
		{ reSIDfp::FilterModelConfig8580 warmup; }
		t6581.join ();
	}

	// We need at least some minimal interrupt handling
	m_c64.getMemInterface ().setKernal ( nullptr );

	setConfig ( m_cfg );

	// Get component credits
	m_info.m_credits.push_back ( m_c64.cpuCredits () );
	m_info.m_credits.push_back ( m_c64.ciaCredits () );
	m_info.m_credits.push_back ( m_c64.vicCredits () );
}
//-----------------------------------------------------------------------------

Player::~Player ()
{
	sidDestroy ();
}
//-----------------------------------------------------------------------------

template<class T>
inline void checkRom ( const uint8_t* rom, std::string& desc )
{
	if ( rom )
	{
		T romCheck ( rom );
		desc.assign ( romCheck.info () );
	}
	else
		desc.clear ();
}
//-----------------------------------------------------------------------------

void Player::setKernal ( const uint8_t* rom )
{
	checkRom<kernalCheck> ( rom, m_info.m_kernalDesc );
	m_c64.getMemInterface ().setKernal ( rom );
	m_kernalRom = rom != nullptr;
}
//-----------------------------------------------------------------------------

void Player::setBasic ( const uint8_t* rom )
{
	checkRom<basicCheck> ( rom, m_info.m_basicDesc );
	m_c64.getMemInterface ().setBasic ( rom );
}
//-----------------------------------------------------------------------------

void Player::setChargen ( const uint8_t* rom )
{
	checkRom<chargenCheck> ( rom, m_info.m_chargenDesc );
	m_c64.getMemInterface ().setChargen ( rom );
}
//-----------------------------------------------------------------------------

bool Player::initialise ()
{
	m_c64.reset ();

	const auto	tuneInfo = m_tune->getInfo ();

	if ( const auto size = uint32_t ( tuneInfo->loadAddr () ) + tuneInfo->c64dataLen () - 1; size > 0xffff )
	{
		m_errorString = "SIDPLAYER ERROR: File is larger than C64 memory (64k)";
		return false;
	}

	// Counts events and not cycles, some tunes only play right with exactly this start
	auto warmup = [ this ] ( const unsigned int events )
	{
		// Few enough for the sample buffers
		constexpr auto	blockCycles = 20'000u;

		m_c64.setEventCount ( events );

		for ( auto isRunning = true; isRunning; )
		{
			isRunning = m_c64.runCounted ( blockCycles );

			// The SIDs catch up by themselves when something is written, and are much faster in one go
			if ( m_soundExpander || ! isRunning )
				m_mixer.clockChips ();

			m_mixer.resetBufs ();
		}
	};

	constexpr auto	powerOnDelay = 5002u;
	constexpr auto	powerOnEvents = powerOnDelay * 100;

	warmup ( powerOnEvents );

	auto	driver = psiddrv ( m_tune->getInfo () );

	// Its members stay indeterminate on failure, so install () must not run
	if ( ! driver.drvReloc () )
	{
		m_errorString = driver.errorString ();
		return false;
	}

	m_info.m_driverAddr = driver.driverAddr ();
	m_info.m_driverLength = driver.driverLength ();
	m_info.m_powerOnDelay = powerOnDelay;

	auto&	mem = m_c64.getMemInterface ();
	driver.install ( mem, videoSwitch );

	m_irqOverhead = 0;
	if ( tuneInfo->compatibility () < SidTuneInfo::COMPATIBILITY_R64 && tuneInfo->playAddr () != 0 )
	{
		m_irqOverhead = tuneInfo->songSpeed () == SidTuneInfo::SPEED_CIA_1A ? irqOverheadCia : irqOverheadVic;
		if ( m_kernalRom )
			m_irqOverhead += irqOverheadKernal;
	}

	if ( ! m_tune->placeSidTuneInC64mem ( mem ) )
	{
		m_errorString = "SIDPLAYER ERROR: Could not place the tune in C64 memory";
		return false;
	}

	m_c64.resetCpu ();

	// Run for some cycles until the initialization routine is done
	if ( const auto	handshakeAddr = driver.getHandshakeAddr (); mem.readMemByte ( handshakeAddr ) == 0 )
	{
		// Wait for the handshake to be acknowledged. A jammed CPU never sets it,
		// and the budget (~10 emulated seconds, far beyond any real init routine)
		// bounds an init that loops forever without jamming
		auto	initBudget = 10'000;
		while ( mem.readMemByte ( handshakeAddr ) == 0 && ! m_c64.isJammed () )
		{
			if ( --initBudget < 0 )
			{
				m_errorString = "SIDPLAYER ERROR: The tune's init routine never returned";
				return false;
			}

			warmup ( 100'000 );
		}

		// Let the INIT routine's own volume-register pokes settle before capture. These
		// writes happen here, BEFORE the start-up declick is armed (below), so the declick
		// can't settle them, their ring must decay naturally through the ~1.6 Hz DC-blocker,
		// which needs a few hundred ms. Too short a wait leaves soft micro-pops at capture
		// start; this settle budget is the knob for that.
		warmup ( powerOnEvents );

		// Get current filter status

		// Set the handshake to continue
		mem.writeMemByte ( handshakeAddr, 2 );
	}

	// Open the start-up declick window so the external filter absorbs the volume/filter
	// register steps a tune makes at the beginning (init leaves volume 0, first play sets
	// 15, some toggle it repeatedly) instead of ringing them into pops. Armed for every
	// tune, handshake or not: the declick settles the whole start-up burst but releases the
	// instant a write stream proves itself a sustained digi, so even non-returning
	// (digi/BASIC) tunes, whose $d418 writes are the actual audio, are safe to arm.
	for ( auto& s : m_sidEmu )
		if ( s )
			s->armStartupDeclick ();

	m_startTime = m_c64.getTimeMs ();

	return true;
}
//-----------------------------------------------------------------------------

bool Player::loadTune ( SidTune* tune )
{
	if ( m_tune = tune; tune )
	{
		// Must re-configure on fly!
		if ( ! setConfig ( m_cfg, true ) )
		{
			// Failed configuration with new tune, reject it
			m_tune = nullptr;
			return false;
		}
	}

	return true;
}
//-----------------------------------------------------------------------------

uint32_t Player::play ( std::span<float> bufferL, std::span<float> bufferR, std::span<const std::span<int8_t>> digiBuffers )
{
	// Make sure we can actually play
	assert ( m_tune && "No tune loaded" );
	assert ( ! bufferL.empty () && "You need to provide at least one buffer to render into" );
	assert ( m_mixer.getSid ( 0 ) && "No SID chip is configured" );

	if ( ! m_tune || bufferL.empty () || ! m_mixer.getSid ( 0 ) )
		return 0;

	// Start the player loop
	m_mixer.begin ( bufferL, bufferR, digiBuffers );

	constexpr auto	CYCLES = 3'000u;

	// Clock chips and mix into output buffer
	while ( m_mixer.notFinished () && ! m_c64.isJammed () )
	{
		if ( m_mixer.needsMoreSamples () )
			m_c64.run ( CYCLES );

		m_mixer.clockChips ();
		m_mixer.doMix ();
	}

	return m_mixer.samplesGenerated ();
}
//-----------------------------------------------------------------------------

bool Player::setConfig ( const SidConfig& cfg, bool force )
{
	// Check if configuration have been changed or forced
	if ( ! force && ! m_cfg.compare ( cfg ) )
		return true;

	// Check for base sampling frequency
	// The FM chip can't be resampled to more than its own rate
	if ( cfg.frequency < 11'025 || cfg.frequency > 48'000 )
	{
		m_errorString = "SIDPLAYER ERROR: Unsupported sampling frequency.";
		return false;
	}

	// Only do these if we have a loaded tune
	if ( m_tune )
	{
		const auto	tuneInfo = m_tune->getInfo ();

		sidRelease ();

		std::vector<uint16_t>	addresses = { 0xD400 };	// First SID chip is always at $D400

		auto addSid = [ &addresses, tuneInfo ] ( const auto sidIndex, uint16_t fallbackAddr )
		{
			if ( auto newSidAddress = tuneInfo->sidChipBase ( sidIndex ) )
			{
				addresses.push_back ( newSidAddress );
				return;
			}

			if ( fallbackAddr )
				addresses.push_back ( fallbackAddr );
		};

		addSid ( 1, cfg.secondSidAddress );
		addSid ( 2, cfg.thirdSidAddress );

		// Past the third there is no config address to fall back on
		for ( auto i = 3; i < tuneInfo->sidChips (); ++i )
			addSid ( i, 0 );

		// SID emulation setup (must be performed before the environment setup call)
		sidCreate ( cfg.defaultSidModel, cfg.forceSidModel, addresses, cfg.useFilter );

		// Only a tune that places its own chips overrides the mixer default
		if ( tuneInfo->hasSidChannels () )
		{
			std::vector<SidTuneInfo::channel_t>	channels;
			channels.reserve ( addresses.size () );

			for ( auto i = 0u; i < addresses.size (); ++i )
				channels.push_back ( tuneInfo->sidChannel ( i ) );

			m_mixer.setChannels ( std::move ( channels ) );
		}

		m_c64.setModel ( c64model ( cfg.defaultC64Model, cfg.forceC64Model ) );

		auto getCiaModel = [] ( SidConfig::cia_model_t model )
		{
			switch ( model )
			{
				default:
				case SidConfig::MOS6526:		return c64::OLD;
				case SidConfig::MOS8521:		return c64::NEW;
				case SidConfig::MOS6526W4485:	return c64::OLD_4485;
			}
		};
		m_c64.setCiaModel ( getCiaModel ( cfg.ciaModel ) );

		sidParams ( m_c64.getMainCpuSpeed (), cfg.frequency );

		// Configure, setup and install C64 environment/events
		if ( ! initialise () )
			return false;
	}

	m_mixer.setSamplerate ( cfg.frequency );

	// Update Configuration
	m_cfg = cfg;

	return true;
}
//-----------------------------------------------------------------------------

// Clock speed changes due to loading a new song
c64::model_t Player::c64model ( SidConfig::c64_model_t defaultModel, bool forced )
{
	const auto	tuneInfo = m_tune->getInfo ();

	auto	clockSpeed = tuneInfo->clockSpeed ();

	c64::model_t model;

	// Use preferred speed if forced or if song speed is unknown
	if ( forced || ( clockSpeed == SidTuneInfo::CLOCK_UNKNOWN ) || ( clockSpeed == SidTuneInfo::CLOCK_ANY ) )
	{
		switch ( defaultModel )
		{
			case SidConfig::PAL:
				clockSpeed = SidTuneInfo::CLOCK_PAL;
				model = c64::PAL_B;
				videoSwitch = 1;
				break;

			case SidConfig::DREAN:
				clockSpeed = SidTuneInfo::CLOCK_PAL;
				model = c64::PAL_N;
				videoSwitch = 1; // TODO verify
				break;

			case SidConfig::NTSC:
				clockSpeed = SidTuneInfo::CLOCK_NTSC;
				model = c64::NTSC_M;
				videoSwitch = 0;
				break;

			case SidConfig::OLD_NTSC:
				clockSpeed = SidTuneInfo::CLOCK_NTSC;
				model = c64::OLD_NTSC_M;
				videoSwitch = 0;
				break;

			case SidConfig::PAL_M:
				clockSpeed = SidTuneInfo::CLOCK_NTSC;
				model = c64::PAL_M;
				videoSwitch = 0; // TODO verify
				break;
		}
	}
	else
	{
		switch ( clockSpeed )
		{
			default:
			case SidTuneInfo::CLOCK_PAL:
				model = c64::PAL_B;
				videoSwitch = 1;
				break;

			case SidTuneInfo::CLOCK_NTSC:
				model = c64::NTSC_M;
				videoSwitch = 0;
				break;
		}
	}

	switch ( clockSpeed )
	{
		case SidTuneInfo::CLOCK_PAL:
			if ( tuneInfo->songSpeed () == SidTuneInfo::SPEED_CIA_1A )
				m_info.m_speedString = "CIA (PAL)";
			else if ( tuneInfo->clockSpeed () == SidTuneInfo::CLOCK_NTSC )
				m_info.m_speedString = "60 Hz VBI (PAL FIXED)";
			else
				m_info.m_speedString = "50 Hz VBI (PAL)";
			break;

		case SidTuneInfo::CLOCK_NTSC:
			if ( tuneInfo->songSpeed () == SidTuneInfo::SPEED_CIA_1A )
				m_info.m_speedString = "CIA (NTSC)";
			else if ( tuneInfo->clockSpeed () == SidTuneInfo::CLOCK_PAL )
				m_info.m_speedString = "50 Hz VBI (NTSC FIXED)";
			else
				m_info.m_speedString = "60 Hz VBI (NTSC)";
			break;

		default:
			break;
	}

	return model;
}
//-----------------------------------------------------------------------------

void Player::sidRelease ()
{
	m_c64.clearSids ();
	m_mixer.clearSids ();
}
//-----------------------------------------------------------------------------

void Player::sidDestroy ()
{
	for ( auto a : m_sidEmu )
		delete a;

	m_sidEmu.clear ();
	m_soundExpander.reset ();
}
//-----------------------------------------------------------------------------

void Player::sidCreate ( SidConfig::sid_model_t defaultModel, bool forced, const std::vector<uint16_t>& sidAddresses, const bool useFilter )
{
	const auto  tuneInfo = m_tune->getInfo ();

	auto getSidModel = [] ( const SidTuneInfo::model_t sidModel, const SidConfig::sid_model_t _defaultModel, const bool _forced )
	{
		// Use preferred SID model if forced or if song SID model is unknown
		if ( _forced || sidModel == SidTuneInfo::SIDMODEL_UNKNOWN || sidModel == SidTuneInfo::SIDMODEL_ANY )
			return _defaultModel;

		return sidModel == SidTuneInfo::SIDMODEL_6581 ? SidConfig::MOS6581 : SidConfig::MOS8580;
	};

	sidDestroy ();

	m_sidEmu.reserve ( sidAddresses.size () );

	for ( auto i = 0; auto extraAddr : sidAddresses )
	{
		defaultModel = getSidModel ( tuneInfo->sidModel ( i ), defaultModel, forced );

		sidemu*	s;

		if ( defaultModel == SidConfig::MOS8580 )
			if ( useFilter )
				s = new libsidplayfp::sidemuSpec<reSIDfp::Filter8580<true>> ( m_c64.getEventScheduler () );
			else
				s = new libsidplayfp::sidemuSpec<reSIDfp::Filter8580<false>> ( m_c64.getEventScheduler () );
		else
			if ( useFilter )
				s = new libsidplayfp::sidemuSpec<reSIDfp::Filter6581<true>> ( m_c64.getEventScheduler () );
			else
				s = new libsidplayfp::sidemuSpec<reSIDfp::Filter6581<false>> ( m_c64.getEventScheduler () );

		m_sidEmu.push_back ( s );

		if ( i++ == 0 )
		{
			m_c64.setBaseSid ( s );
		}
		else
		{
			[[ maybe_unused ]] const auto extraSuccess = m_c64.addExtraSid ( s, extraAddr );
			assert ( extraSuccess == true );
		}

		m_mixer.addSid ( s );
	}

	if ( tuneInfo->usesOpl () )
	{
		m_soundExpander = std::make_unique<SoundExpander> ( m_c64.getEventScheduler (), m_c64.getOpenBus () );

		m_c64.setSoundExpander ( m_soundExpander.get () );
		m_mixer.setSoundExpander ( m_soundExpander.get () );
	}
}
//-----------------------------------------------------------------------------

void Player::sidParams ( double cpuFreq, int frequency )
{
	for ( auto i = 0; i < m_mixer.getNumChips (); i++ )
		if ( auto s = m_mixer.getSid ( i ) )
			s->sampling ( float ( cpuFreq ), frequency );

	// Rounded like the SIDs' clock, so both resample in lockstep
	if ( m_soundExpander )
		m_soundExpander->setSampling ( float ( cpuFreq ), frequency );
}
//-----------------------------------------------------------------------------

void Player::set6581CombinedWaveforms ( reSIDfp::CombinedWaveforms cws, const float threshold )
{
	for ( auto i = 0; i < m_mixer.getNumChips (); i++ )
		if ( auto s = m_mixer.getSid ( i ) )
			s->voice6581CombinedWaveforms ( cws, threshold );
}
//-----------------------------------------------------------------------------

void Player::set8580CombinedWaveforms ( reSIDfp::CombinedWaveforms cws, const float threshold )
{
	for ( auto i = 0; i < m_mixer.getNumChips (); i++ )
		if ( auto s = m_mixer.getSid ( i ) )
			s->voice8580CombinedWaveforms ( cws, threshold );
}
//-----------------------------------------------------------------------------

void Player::setDigiCapture ( const reSIDfp::DigiMode mode )
{
	for ( auto i = 0; i < m_mixer.getNumChips (); i++ )
		if ( auto s = m_mixer.getSid ( i ) )
			s->setDigiCapture ( mode );

	m_mixer.setFmDigi ( mode == reSIDfp::DigiMode::fm );
}
//-----------------------------------------------------------------------------

void Player::setDigiScan ( const reSIDfp::DigiMode mode )
{
	for ( auto i = 0; i < m_mixer.getNumChips (); i++ )
		if ( auto s = m_mixer.getSid ( i ) )
			s->setDigiScan ( mode );

	m_mixer.setFmDigi ( mode == reSIDfp::DigiMode::fm );
}
//-----------------------------------------------------------------------------

void Player::setDigiSmoothing ( const bool enable )
{
	for ( auto i = 0; i < m_mixer.getNumChips (); i++ )
		if ( auto s = m_mixer.getSid ( i ) )
			s->digiSmoothing ( enable );
}
//-----------------------------------------------------------------------------

void Player::set6581FilterCurve ( const double value )
{
	for ( auto i = 0; i < m_mixer.getNumChips (); i++ )
		if ( auto s = m_mixer.getSid ( i ) )
			s->filter6581Curve ( value );
}
//-----------------------------------------------------------------------------

void Player::set6581Filter_uCoxAndCap ( const double uCox, const bool oldCap )
{
	for ( auto i = 0; i < m_mixer.getNumChips (); i++ )
		if ( auto s = m_mixer.getSid ( i ) )
			s->filter6581_uCoxAndCap ( uCox, oldCap );
}
//-----------------------------------------------------------------------------

void Player::set6581FilterGain ( const double value )
{
	for ( auto i = 0; i < m_mixer.getNumChips (); i++ )
		if ( auto s = m_mixer.getSid ( i ) )
			s->filter6581Gain ( value );
}
//-----------------------------------------------------------------------------

void Player::set6581FilterSaturation ( const double value )
{
	for ( auto i = 0; i < m_mixer.getNumChips (); i++ )
		if ( auto s = m_mixer.getSid ( i ) )
			s->filter6581Saturation ( value );
}
//-----------------------------------------------------------------------------

void Player::set6581FilterResonance ( const double value )
{
	for ( auto i = 0; i < m_mixer.getNumChips (); i++ )
		if ( auto s = m_mixer.getSid ( i ) )
			s->filter6581Resonance ( value );
}
//-----------------------------------------------------------------------------

void Player::setDacLeakage ( const double value )
{
	for ( auto i = 0; i < m_mixer.getNumChips (); i++ )
		if ( auto s = m_mixer.getSid ( i ) )
			s->setDacLeakage ( value );
}
//-----------------------------------------------------------------------------

void Player::setExternalFilterResistance ( const double ohms )
{
	for ( auto i = 0; i < m_mixer.getNumChips (); i++ )
		if ( auto s = m_mixer.getSid ( i ) )
			s->externalFilterResistance ( ohms );
}
//-----------------------------------------------------------------------------

void Player::set6581VoiceDCDrift ( const double value )
{
	for ( auto i = 0; i < m_mixer.getNumChips (); i++ )
		if ( auto s = m_mixer.getSid ( i ) )
			s->voice6581DCDrift ( value );
}
//-----------------------------------------------------------------------------

void Player::set6581WaveDCOffset ( const double value )
{
	for ( auto i = 0; i < m_mixer.getNumChips (); i++ )
		if ( auto s = m_mixer.getSid ( i ) )
			s->voice6581WaveDCOffset ( value );
}
//-----------------------------------------------------------------------------

void Player::set6581VoiceDCBias ( const double value )
{
	for ( auto i = 0; i < m_mixer.getNumChips (); i++ )
		if ( auto s = m_mixer.getSid ( i ) )
			s->voice6581DCBias ( value );
}
//-----------------------------------------------------------------------------

void Player::set6581ExtInDC ( const double value )
{
	for ( auto i = 0; i < m_mixer.getNumChips (); i++ )
		if ( auto s = m_mixer.getSid ( i ) )
			s->filter6581ExtInDC ( value );
}
//-----------------------------------------------------------------------------

void Player::set6581SawPulseUltra ( const bool enable )
{
	for ( auto i = 0; i < m_mixer.getNumChips (); i++ )
		if ( auto s = m_mixer.getSid ( i ) )
			s->voiceSawPulseUltra ( enable );
}
//-----------------------------------------------------------------------------

void Player::set6581LeakageRate ( const double value )
{
	for ( auto i = 0; i < m_mixer.getNumChips (); i++ )
		if ( auto s = m_mixer.getSid ( i ) )
			s->voice6581LeakageRate ( value );
}
//-----------------------------------------------------------------------------

FmVoices Player::getFmVoices () const noexcept
{
	return m_soundExpander ? m_soundExpander->getVoices () : FmVoices {};
}
//-----------------------------------------------------------------------------

bool Player::getDigiWriteRates ( int sidNum, reSIDfp::DigiCapture::WriteRates& rates )
{
	if ( auto s = m_mixer.getSid ( sidNum ) )
	{
		rates = s->getDigiWriteRates ();
		return true;
	}

	return false;
}
//-----------------------------------------------------------------------------

bool Player::getSidStatus ( int sidNum, uint8_t regs[ 32 ] )
{
	if ( auto s = m_mixer.getSid ( sidNum ) )
	{
		s->getStatus ( regs );

		// Write envelope-levels into unused SID registers
		regs[ 0x1d ] = uint8_t ( s->getInternalEnvValue ( 0 ) * 255.0f );
		regs[ 0x1e ] = uint8_t ( s->getInternalEnvValue ( 1 ) * 255.0f );
		regs[ 0x1f ] = uint8_t ( s->getInternalEnvValue ( 2 ) * 255.0f );

		return true;
	}

	return false;
}
//-----------------------------------------------------------------------------

}
