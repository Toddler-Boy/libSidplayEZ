#include "player.h"

#include "../sidplayfp/residfp/DigiMode.h"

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

	const auto	isLoaded = resolver.load ( filename );
	stiEZ = resolver.getInfo ();

	return isLoaded;
}
//-----------------------------------------------------------------------------

bool Player::loadSidFile ( SidTune::LoaderFunc loader, const char* filename )
{
	readyToPlay = false;

	const auto	isLoaded = resolver.load ( loader, filename );
	stiEZ = resolver.getInfo ();

	return isLoaded;
}
//-----------------------------------------------------------------------------

bool Player::setTuneNumber ( const unsigned int songNo, const bool useFilter )
{
	readyToPlay = false;

	const auto	isResolved = resolver.selectSong ( songNo );
	stiEZ = resolver.getInfo ();

	if ( ! isResolved )
		return false;

	// Or a different configuration would start the previous tune once more
	engine.loadTune ( nullptr );

	// Apply config
	resolver.applyTo ( config );
	config.useFilter = useFilter;
	if ( ! engine.setConfig ( config ) )
		return false;

	// Load the tune
	readyToPlay = engine.loadTune ( &resolver.getTune () );

	if ( ! readyToPlay )
		return false;

	stiEZ.speed = ( (const SidInfoImpl&)engine.getInfo () ).speedString ();

	applyChipSettings ( resolver.getChipSettings () );

	engine.setDigiCapture ( stiEZ.digiMode );
	engine.setFmLevel ( stiEZ.fmAdjust );

	return readyToPlay;
}
//-----------------------------------------------------------------------------

void Player::applyChipSettings ( const ChipProfileSelector::settings& settings )
{
	engine.set6581Filter_uCoxAndCap ( 20.0, settings.fltCapOld );
	engine.set6581FilterCurve ( settings.flt0Dac );
	engine.set6581FilterGain ( settings.fltGain );
	engine.set6581FilterSaturation ( settings.fltSaturation );
	engine.set6581FilterResonance ( settings.fltResonance );

	engine.set6581WaveDCOffset ( settings.waveDC );
	engine.set6581ExtInDC ( settings.extInDC );
	engine.set6581VoiceDCBias ( settings.voiceBias );

	engine.set6581LeakageRate ( settings.leakageRate );

	// Off: the envelope-dependent DC mostly adds gate clicks, and the
	// upstream measurements behind it are doubtful
	engine.set6581VoiceDCDrift ( 0.0 );

	engine.set6581CombinedWaveforms ( reSIDfp::CombinedWaveforms ( settings.cwsLevel ), 1.0f );
	engine.set6581SawPulseUltra ( settings.cwsSawPulseUltra );
}
//-----------------------------------------------------------------------------

}
//-----------------------------------------------------------------------------
