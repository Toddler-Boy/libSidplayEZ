#include "VoiceTables.h"

#include <cmath>
#include <tuple>

#include "Dac.h"
#include "TableCache.h"
#include "WaveformCalculator.h"

namespace reSIDfp
{

static std::shared_ptr<const VoiceTables> buildVoiceTables ( const bool is6581, const int combinedWaveformStrength, const float threshold, const double dacLeakage )
{
	auto	result = std::make_shared<VoiceTables> ();
	auto&	[ oscDac, envDac, waveLevels, lowLevels, pulldown ] = *result;

	constexpr auto	MOSFET_LEAKAGE_6581 = 0.0075;
	constexpr auto	MOSFET_LEAKAGE_8580 = 0.0035;

	const auto	leakage = ( is6581 ? MOSFET_LEAKAGE_6581 : MOSFET_LEAKAGE_8580 ) * dacLeakage;

	{
		Dac	dac ( 8, leakage );
		dac.kinkedDac ( is6581 );

		for ( auto i = 0u; i < envDac.size (); ++i )
			envDac[ i ] = float ( dac.getOutput ( i ) ) / VoiceTables::levelOne;
	}

	{
		Dac	dac ( 12, leakage );
		dac.kinkedDac ( is6581 );

		const auto	offset = dac.getOutput ( 0x7ff, is6581 );

		for ( auto i = 0u; i < oscDac.size (); ++i )
			oscDac[ i ] = int ( std::round ( ( dac.getOutput ( i ) - offset ) * VoiceTables::levelOne ) );
	}

	pulldown = WaveformCalculator::getPulldownTable ( is6581, combinedWaveformStrength, threshold );

	const auto&	waves = WaveformCalculator::getWaveTable ();

	for ( auto waveform = 0u; waveform < waveLevels.size (); ++waveform )
	{
		const auto	wave = waves.data () + ( ( waveform & 3 ) << 12 );
		const auto	combined = WaveformCalculator::getPulldownIndex ( waveform );
		const auto	pulled = combined < 0 ? nullptr : pulldown->data () + ( combined << 12 );

		auto level = [ & ] ( const int output )	{	return oscDac[ size_t ( pulled ? pulled[ output ] : output ) ];	};

		for ( auto i = 0u; i < 4096; ++i )
			waveLevels[ waveform ][ i ] = level ( wave[ i ] );

		lowLevels[ waveform ] = level ( 0 );
	}

	return result;
}
//-----------------------------------------------------------------------------

std::shared_ptr<const VoiceTables> VoiceTables::get ( const bool is6581, const int combinedWaveformStrength, const float threshold, const double dacLeakage )
{
	static TableCache<std::tuple<bool, int, float, double>, VoiceTables>	cache;

	return cache.get ( { is6581, combinedWaveformStrength, threshold, dacLeakage }, [ & ] { return buildVoiceTables ( is6581, combinedWaveformStrength, threshold, dacLeakage ); } );
}
//-----------------------------------------------------------------------------

} // namespace reSIDfp
