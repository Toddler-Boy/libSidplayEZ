#include <algorithm>
#include <cmath>
#include <string_view>

#include "player.h"

#include "../sidplayfp/SidTuneInfo.h"
#include "../sidplayfp/residfp/DigiMode.h"
#include "../stringutils.h"

//-----------------------------------------------------------------------------

// The audible fields in fixed order, hundredths composed as scaled integers,
// so the text never depends on locale or float formatting (consumers hash it).
// Fields at their default are omitted: a new field is invisible until a
// profile actually sets it, and an unprofiled tune serializes empty
static std::string describeAppliedSettings ( const libsidplayEZ::ChipProfileSelector::settings& s )
{
	const libsidplayEZ::ChipProfileSelector::settings	defaults;

	std::string	text;

	auto field = [ &text ] ( const char* name, const long value, const long defaultValue )
	{
		if ( value == defaultValue )
			return;

		if ( ! text.empty () )
			text += ' ';
		text += name + ( "=" + std::to_string ( value ) );
	};

	auto centi = [] ( const double v ) { return std::lround ( v * 100.0 ); };

	field ( "cap", s.fltCapOld, defaults.fltCapOld );
	field ( "dac", centi ( s.flt0Dac ), centi ( defaults.flt0Dac ) );
	field ( "gain", centi ( s.fltGain ), centi ( defaults.fltGain ) );
	field ( "sat", centi ( s.fltSaturation ), centi ( defaults.fltSaturation ) );
	field ( "res", centi ( s.fltResonance ), centi ( defaults.fltResonance ) );
	field ( "wavedc", centi ( s.waveDC ), centi ( defaults.waveDC ) );
	field ( "extdc", centi ( s.extInDC ), centi ( defaults.extInDC ) );
	field ( "bias", centi ( s.voiceBias ), centi ( defaults.voiceBias ) );
	field ( "leak", centi ( s.leakageRate ), centi ( defaults.leakageRate ) );
	field ( "cws", s.cwsLevel, defaults.cwsLevel );
	field ( "ultra", s.cwsSawPulseUltra, defaults.cwsSawPulseUltra );

	return text;
}
//-----------------------------------------------------------------------------

namespace libsidplayEZ
{

//-----------------------------------------------------------------------------

void Player::setRoms ( const void* kernal, const void* basic, const void* character )
{
	engine.setKernal ( (const uint8_t*)kernal );
	engine.setBasic ( (const uint8_t*)basic );
	engine.setChargen ( (const uint8_t*)character );
}
//-----------------------------------------------------------------------------

void Player::setSamplerate ( const int sampleRate )
{
	config.frequency = sampleRate;
}
//-----------------------------------------------------------------------------

bool Player::loadSidFile ( const char* filename )
{
	readyToPlay = false;
	stiEZ = {};

	if ( sharedConfig == nullptr )
		return false;

	tune.load ( filename );

	return finishLoad ();
}
//-----------------------------------------------------------------------------

bool Player::loadSidFile ( SidTune::LoaderFunc loader, const char* filename )
{
	readyToPlay = false;
	stiEZ = {};

	if ( sharedConfig == nullptr )
		return false;

	// Archive paths always use forward slashes
	tune.load ( loader, filename, true );

	return finishLoad ();
}
//-----------------------------------------------------------------------------

bool Player::finishLoad ()
{
	auto	info = tune.getInfo ();
	if ( ! info )
		return false;

	// Only the PSID loader computes an MD5; .prg/.p00 return null
	const auto	md5 = tune.createMD5New ();
	stiEZ.md5 = md5 ? md5 : "";

	tuneOverride = sharedConfig->overrideSelector.getOverride ( info->path (), info->dataFileName () );

	// Fill basic tune information (global for all songs)
	{
		stiEZ.title = stringutils::extendedASCIItoUTF8 ( info->infoString ( 0 ) );
		stiEZ.author = stringutils::extendedASCIItoUTF8 ( info->infoString ( 1 ) );
		stiEZ.released = stringutils::extendedASCIItoUTF8 ( info->infoString ( 2 ) );

		stiEZ.filename = std::string ( info->path () ) + std::string ( info->dataFileName () );

		stiEZ.numSongs = info->songs ();

		stiEZ.startSong = tuneOverride.startTune ? tuneOverride.startTune : info->startSong ();

		stiEZ.playroutineID = sharedConfig->sidID.findPlayerRoutines ( tune.getSidData () );

		stiEZ.c64LoadAddress = info->loadAddr ();
		stiEZ.c64InitAddress = info->initAddr ();
		stiEZ.c64PlayAddress = info->playAddr ();
		stiEZ.c64DataLength = info->c64dataLen ();
	}

	return tune.getStatus ();
}
//-----------------------------------------------------------------------------

bool libsidplayEZ::Player::setTuneNumber ( unsigned int songNo, const bool useFilter )
{
	readyToPlay = false;

	if ( sharedConfig == nullptr )
		return false;

	//
	// Apply overrides
	//

	// Start song
	if ( ! songNo && tuneOverride.startTune )
		songNo = tuneOverride.startTune;

	// Select song
	stiEZ.currentSong = tune.selectSong ( songNo );

	auto	info = tune.getInfo ();
	if ( ! info )
		return false;

	// Reset
	config.defaultC64Model = SidConfig::c64_model_t::PAL;
	config.forceC64Model = false;
	config.defaultSidModel = SidConfig::sid_model_t::MOS6581;
	config.forceSidModel = false;

	// Clock
	if ( info->clockSpeed () == SidTuneInfo::clock_t::CLOCK_UNKNOWN && tuneOverride.clock )
	{
		config.defaultC64Model = tuneOverride.clock == 1 ? SidConfig::c64_model_t::PAL : SidConfig::c64_model_t::NTSC;
		config.forceC64Model = true;
	}

	// SID
	if ( tuneOverride.chipModel )
	{
		config.defaultSidModel = tuneOverride.chipModel == 1 ? SidConfig::sid_model_t::MOS6581 : SidConfig::sid_model_t::MOS8580;
		config.forceSidModel = true;
	}

	// Apply config
	config.useFilter = useFilter;
	if ( ! engine.setConfig ( config ) )
		return false;

	// Load the tune
	readyToPlay = engine.loadTune ( &tune );

	if ( ! readyToPlay )
		return false;

	// Fill the info struct for this particular tune
	{
		// Model(s)
		stiEZ.model.clear ();

		for ( auto i = 0; i < engine.getNumChips (); ++i )
		{
			if ( config.forceSidModel )
				stiEZ.model.emplace_back ( config.defaultSidModel == SidConfig::sid_model_t::MOS8580 ? "8580" : "6581" );
			else
				stiEZ.model.emplace_back ( info->sidModel ( i ) == SidTuneInfo::model_t::SIDMODEL_8580 ? "8580" : "6581" );
		}

		// Clock
		if ( config.forceC64Model )
			stiEZ.clock = config.defaultC64Model == SidConfig::c64_model_t::NTSC ? "NTSC" : "PAL";
		else
			stiEZ.clock = info->clockSpeed () == SidTuneInfo::clock_t::CLOCK_NTSC ? "NTSC" : "PAL";

		// Speed
		const auto& engineInfo = (const SidInfoImpl&)engine.getInfo ();

		stiEZ.speed = engineInfo.speedString ();
	}

	//
	// Attempt to have better sounding SIDs by adjusting filter-range, digi-boost, and combined waveform strength
	// per author with the assumption they worked with the same machine their entire career
	//
	{
		const auto chipProfile = sharedConfig->chipSelector.getProfile ( info->path (), info->dataFileName (), stiEZ.currentSong );

		stiEZ.chipProfile = chipProfile.name;
		stiEZ.chipProfileIsApproved = chipProfile.isApproved;

		engine.set6581Filter_uCoxAndCap ( 20.0, chipProfile.fltCapOld );
		engine.set6581FilterCurve ( chipProfile.flt0Dac );
		engine.set6581FilterGain ( chipProfile.fltGain );
		engine.set6581FilterSaturation ( chipProfile.fltSaturation );
		engine.set6581FilterResonance ( chipProfile.fltResonance );

		engine.set6581WaveDCOffset ( chipProfile.waveDC );
		engine.set6581ExtInDC ( chipProfile.extInDC );
		engine.set6581VoiceDCBias ( chipProfile.voiceBias );

		engine.set6581LeakageRate ( chipProfile.leakageRate );

		// Off: the envelope-dependent DC mostly adds gate clicks, and the
		// upstream measurements behind it are doubtful
		engine.set6581VoiceDCDrift ( 0.0 );

		engine.set6581CombinedWaveforms ( reSIDfp::CombinedWaveforms ( chipProfile.cwsLevel ), 1.0f );
		engine.set6581SawPulseUltra ( chipProfile.cwsSawPulseUltra );

		stiEZ.chipSettingsValues = describeAppliedSettings ( chipProfile );
	}

	// Override chip-profile for Emulation based SID editors (Cheesecutter, GoatTracker, SidWizard etc.)
	{
		if ( ! stiEZ.playroutineID.empty () )
		{
			struct EmuEditors
			{
				std::string	id;
				std::string	name;
			};

			static const std::vector<EmuEditors> editorsUsingEmulation = {
				{ "CheeseCutter_",      "CheeseCutter"	},
				{ "GoatTracker_V",      "GoatTracker"	},
				{ "SidWizard_",         "SidWizard"		},
				{ "Hermit/SidWizard_V", "SidWizard"		},
				{ "SidFactory/",        "SidFactory"	},
				{ "SidFactory_II/",     "SidFactory II"	},
				{ "DefleMask_",         "DefleMask"		},
			};

			auto oldEmulation = [ this ] ( const EmuEditors& ed )
			{
				stiEZ.chipProfile = "emu-" + ed.name;

				engine.set6581Filter_uCoxAndCap ( 20.0, false );
				engine.set6581FilterCurve ( 0.5 );
				engine.set6581FilterGain ( 1.0 );
				engine.set6581FilterSaturation ( 1.0 );
				engine.set6581FilterResonance ( 1.0 );
				engine.set6581WaveDCOffset ( 0.5 );
				engine.set6581ExtInDC ( 1.0 );
				engine.set6581VoiceDCBias ( 0.0 );
				engine.set6581LeakageRate ( 1.0 );
				engine.set6581VoiceDCDrift ( 0.0 );

				engine.set6581CombinedWaveforms ( reSIDfp::CombinedWaveforms::AVERAGE, 1.0 );
				engine.set6581SawPulseUltra ( false );

				// Mirrors the fixed values above
				ChipProfileSelector::settings	neutral;
				neutral.flt0Dac = 0.5;
				neutral.fltGain = 1.0;
				stiEZ.chipSettingsValues = describeAppliedSettings ( neutral );
			};

			for ( const auto& id : editorsUsingEmulation )
				if ( stiEZ.playroutineID[ 0 ].starts_with ( id.id ) )
					oldEmulation ( id );
		}
	}

	// Dedicated sample players and one-off rips get their playback technique
	// from the digi CSVs; the mode implies the register the samples ride on
	{
		const auto	digi = sharedConfig->digiSelector.getDigi ( info->path (), info->dataFileName (), stiEZ.playroutineID );

		stiEZ.digiMode = digi.mode;
		stiEZ.digiPlayer = digi.digiPlayer;
		stiEZ.digiCovered = digi.covered;
		stiEZ.digiChip = digi.chip;

		engine.setDigiCapture ( stiEZ.digiMode );
	}

	//
	// Get audio profile for specific 2SID and 3SID, and even some 1SID tunes. Most will be mixed to mono,
	// but we can provide a list where we want a full or narrowed stereo field and bass-adjustment
	//
	{
		const auto audioProfile = sharedConfig->audioSelector.getProfile ( info->path (), info->dataFileName () );

		// The mixer follows the same flag when placing the chips
		stiEZ.wantsStereo = info->hasSidChannels ();

		if ( audioProfile )
		{
			stiEZ.stereoWidth = audioProfile->width;
			stiEZ.bassAdjust = float ( audioProfile->bass );
		}
		else if ( stiEZ.wantsStereo )
		{
			// A tune that places its chips gets the full authored field
			stiEZ.stereoWidth = 100;
		}
	}

	return readyToPlay;
}
//-----------------------------------------------------------------------------

}
//-----------------------------------------------------------------------------
