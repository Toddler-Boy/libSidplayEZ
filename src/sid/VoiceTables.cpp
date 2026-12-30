/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2023 Leandro Nini <drfiemost@users.sourceforge.net>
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

#include "VoiceTables.h"

#include <cmath>
#include <tuple>

#include "Dac.h"
#include "TableCache.h"
#include "WaveformCalculator.h"

namespace libUltraSID::sid
{

static std::shared_ptr<const VoiceTables> buildVoiceTables ( const bool is6581, const CombinedWaveforms strength, const double dacLeakage )
{
	auto	result = std::make_shared<VoiceTables> ();
	auto&	[ oscDac, envDac, waveLevels, lowLevels, pulldown ] = *result;

	const auto	leakage = ( is6581 ? Dac::leakage6581 : Dac::leakage8580 ) * dacLeakage;

	{
		Dac	dac ( 8, leakage );
		dac.build ( is6581 );

		for ( auto i = 0u; i < envDac.size (); ++i )
			envDac[ i ] = float ( dac.getOutput ( i ) ) / VoiceTables::levelOne;
	}

	{
		Dac	dac ( 12, leakage );
		dac.build ( is6581 );

		const auto	offset = dac.getOutput ( 0x7FF, is6581 );

		for ( auto i = 0u; i < oscDac.size (); ++i )
			oscDac[ i ] = int ( std::round ( ( dac.getOutput ( i ) - offset ) * VoiceTables::levelOne ) );
	}

	pulldown = WaveformCalculator::getPulldownTable ( is6581, strength );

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

std::shared_ptr<const VoiceTables> VoiceTables::get ( const bool is6581, const CombinedWaveforms strength, const double dacLeakage )
{
	static TableCache<std::tuple<bool, CombinedWaveforms, double>, VoiceTables>	cache;

	return cache.get ( { is6581, strength, dacLeakage }, [ & ] { return buildVoiceTables ( is6581, strength, dacLeakage ); } );
}
//-----------------------------------------------------------------------------

}
