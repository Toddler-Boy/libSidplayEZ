#include <algorithm>
#include <cmath>
#include <string_view>

#include "tune-resolver.h"

#include "../sidplayfp/SidTuneInfo.h"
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

bool TuneResolver::load ( const char* filename )
{
	info = {};

	if ( sharedConfig == nullptr )
		return false;

	tune.load ( filename );

	return finishLoad ();
}
//-----------------------------------------------------------------------------

bool TuneResolver::load ( SidTune::LoaderFunc loader, const char* filename )
{
	info = {};

	if ( sharedConfig == nullptr )
		return false;

	// Archive paths always use forward slashes
	tune.load ( loader, filename, true );

	return finishLoad ();
}
//-----------------------------------------------------------------------------

bool TuneResolver::finishLoad ()
{
	const auto	tuneInfo = tune.getInfo ();
	if ( ! tuneInfo )
		return false;

	// Only the PSID loader computes an MD5; .prg/.p00 return null
	const auto	md5 = tune.createMD5New ();
	info.md5 = md5 ? md5 : "";

	tuneOverride = sharedConfig->overrideSelector.getOverride ( tuneInfo->path (), tuneInfo->dataFileName () );

	info.title = stringutils::extendedASCIItoUTF8 ( tuneInfo->infoString ( 0 ) );
	info.author = stringutils::extendedASCIItoUTF8 ( tuneInfo->infoString ( 1 ) );
	info.released = stringutils::extendedASCIItoUTF8 ( tuneInfo->infoString ( 2 ) );

	info.filename = std::string ( tuneInfo->path () ) + std::string ( tuneInfo->dataFileName () );

	info.numSongs = tuneInfo->songs ();

	info.startSong = tuneOverride.startTune ? tuneOverride.startTune : tuneInfo->startSong ();

	info.playroutineID = sharedConfig->sidID.findPlayerRoutines ( tune.getSidData () );

	info.c64LoadAddress = tuneInfo->loadAddr ();
	info.c64InitAddress = tuneInfo->initAddr ();
	info.c64PlayAddress = tuneInfo->playAddr ();
	info.c64DataLength = tuneInfo->c64dataLen ();

	return tune.getStatus ();
}
//-----------------------------------------------------------------------------

// The first one is always there, the tune asks for the others with an address
static int countChips ( const SidTuneInfo& tuneInfo )
{
	auto	chips = 1;

	for ( auto i = 1; i < std::max ( 3, tuneInfo.sidChips () ); ++i )
		if ( tuneInfo.sidChipBase ( unsigned ( i ) ) )
			++chips;

	return chips;
}
//-----------------------------------------------------------------------------

bool TuneResolver::selectSong ( unsigned int songNo )
{
	if ( sharedConfig == nullptr )
		return false;

	if ( ! songNo && tuneOverride.startTune )
		songNo = tuneOverride.startTune;

	info.currentSong = tune.selectSong ( songNo );

	const auto	tuneInfo = tune.getInfo ();
	if ( ! tuneInfo )
		return false;

	// The overrides beat the header, the clock only where the header doesn't know
	SidConfig	config;
	applyTo ( config );

	info.model.clear ();
	for ( auto i = 0; i < countChips ( *tuneInfo ); ++i )
	{
		const auto	is8580 = config.forceSidModel ? config.defaultSidModel == SidConfig::sid_model_t::MOS8580
												  : tuneInfo->sidModel ( unsigned ( i ) ) == SidTuneInfo::model_t::SIDMODEL_8580;

		info.model.emplace_back ( is8580 ? "8580" : "6581" );
	}

	const auto	isNTSC = config.forceC64Model ? config.defaultC64Model == SidConfig::c64_model_t::NTSC
											  : tuneInfo->clockSpeed () == SidTuneInfo::clock_t::CLOCK_NTSC;

	info.clock = isNTSC ? "NTSC" : "PAL";

	resolveChipProfile ( *tuneInfo );

	// Dedicated sample players and one-off rips get their playback technique
	// from the digi CSVs; the mode implies the register the samples ride on
	{
		const auto	digi = sharedConfig->digiSelector.getDigi ( tuneInfo->path (), tuneInfo->dataFileName (), info.playroutineID );

		info.digiMode = digi.mode;
		info.digiPlayer = digi.digiPlayer;
		info.digiCovered = digi.covered;
		info.digiChip = digi.chip;
	}

	//
	// Get audio profile for specific 2SID and 3SID, and even some 1SID tunes. Most will be mixed to mono,
	// but we can provide a list where we want a full or narrowed stereo field and bass-adjustment
	//
	{
		const auto	audioProfile = sharedConfig->audioSelector.getProfile ( tuneInfo->path (), tuneInfo->dataFileName () ).value_or ( AudioProfileSelector::settings {} );

		info.stereoWidth = audioProfile.width;
		info.bassAdjust = float ( audioProfile.bass );
		info.usesFm = tuneInfo->usesOpl ();
		info.fmAdjust = float ( audioProfile.fm );
	}

	return true;
}
//-----------------------------------------------------------------------------

void TuneResolver::applyTo ( SidConfig& config ) const
{
	config.defaultC64Model = SidConfig::c64_model_t::PAL;
	config.forceC64Model = false;
	config.defaultSidModel = SidConfig::sid_model_t::MOS6581;
	config.forceSidModel = false;

	if ( const auto tuneInfo = tune.getInfo (); tuneInfo && tuneInfo->clockSpeed () == SidTuneInfo::clock_t::CLOCK_UNKNOWN && tuneOverride.clock )
	{
		config.defaultC64Model = tuneOverride.clock == 1 ? SidConfig::c64_model_t::PAL : SidConfig::c64_model_t::NTSC;
		config.forceC64Model = true;
	}

	if ( tuneOverride.chipModel )
	{
		config.defaultSidModel = tuneOverride.chipModel == 1 ? SidConfig::sid_model_t::MOS6581 : SidConfig::sid_model_t::MOS8580;
		config.forceSidModel = true;
	}
}
//-----------------------------------------------------------------------------

//
// Attempt to have better sounding SIDs by adjusting filter-range, digi-boost, and combined waveform strength
// per author with the assumption they worked with the same machine their entire career
//
void TuneResolver::resolveChipProfile ( const SidTuneInfo& tuneInfo )
{
	chipSettings = sharedConfig->chipSelector.getProfile ( tuneInfo.path (), tuneInfo.dataFileName (), info.currentSong );

	info.chipProfile = chipSettings.name;
	info.chipProfileIsApproved = chipSettings.isApproved;

	// Tunes from emulation based SID editors (Cheesecutter, GoatTracker, SidWizard etc.) want the emulation's own sound
	struct EmuEditor
	{
		std::string_view	id;
		std::string_view	name;
	};

	static constexpr EmuEditor	editorsUsingEmulation[] =
	{
		{ "CheeseCutter_",      "CheeseCutter"	},
		{ "GoatTracker_V",      "GoatTracker"	},
		{ "SidWizard_",         "SidWizard"		},
		{ "Hermit/SidWizard_V", "SidWizard"		},
		{ "SidFactory/",        "SidFactory"	},
		{ "SidFactory_II/",     "SidFactory II"	},
		{ "DefleMask_",         "DefleMask"		},
		{ "SIDbase",            "SIDbase"		},
	};

	if ( ! info.playroutineID.empty () )
	{
		for ( const auto& editor : editorsUsingEmulation )
		{
			if ( ! info.playroutineID[ 0 ].starts_with ( editor.id ) )
				continue;

			info.chipProfile = "emu-" + std::string ( editor.name );

			chipSettings = {};
			chipSettings.flt0Dac = 0.5;
			chipSettings.fltGain = 1.0;
		}
	}

	info.chipSettingsValues = describeAppliedSettings ( chipSettings );
}
//-----------------------------------------------------------------------------

}
//-----------------------------------------------------------------------------
