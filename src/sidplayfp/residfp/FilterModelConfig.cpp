/*
* This file is part of libsidplayfp, a SID player engine.
*
* Copyright 2011-2024 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2004,2010 Dag Lem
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

#include "FilterModelConfig.h"

#include <vector>
#include <algorithm>

namespace reSIDfp
{

FilterModelConfig::FilterModelConfig ( double vvr, double c, double vdd, double vth, double ucox, const Spline::Point* opamp_voltage, int opamp_size )
	: Vdd ( vdd )
	, Vth ( vth )
	, Vddt ( Vdd - Vth )
	, vmin ( opamp_voltage[ 0 ].x )
	, vmax ( std::max ( Vddt, opamp_voltage[ 0 ].y ) )
	, denorm ( vmax - vmin )
	, norm ( 1.0 / denorm )
	, N16 ( norm * ( ( 1 << 16 ) - 1 ) )
	, voice_voltage_range ( vvr )
{
	// Fixed pseudo-random dither set: identical on every run, platform and
	// C++ runtime (std::default_random_engine / uniform_real_distribution are
	// implementation-defined, so they are only stable per stdlib). Plain LCG,
	// same constants as mmu.cpp.
	{
		unsigned int	seed = 3686734;
		for ( auto& buf : rndBuffer )
		{
			seed = seed * 1664525 + 1013904223;
			buf = ( seed >> 8 ) * ( 1.0 / 16777216.0 );	// [0,1)
		}
	}

	setUCoxAndCap ( ucox, c );

	voiceInput.scale = float ( N16 * voice_voltage_range * ( 1 << VoiceInput::fractionBits ) );

	// opamp_rev and all lookup tables are built by derived-class constructors
	// after they have created and assigned a SharedFilterTables instance.
}
//-----------------------------------------------------------------------------

void FilterModelConfig::assignSharedTables ( std::shared_ptr<SharedFilterTables> tables ) noexcept
{
	m_tables = std::move ( tables );

	// Fill the embedded pointer arrays to redirect into the shared data block.
	// The arrays themselves live inside this object, so their addresses remain
	// stable regardless of when assignSharedTables() is called relative to
	// other construction steps — getMixer()/getSummer() are always safe.
	mixer[ 0 ] = m_tables->mixer0;
	mixer[ 1 ] = m_tables->mixer1;
	mixer[ 2 ] = m_tables->mixer2;
	mixer[ 3 ] = m_tables->mixer3;
	mixer[ 4 ] = m_tables->mixer4;
	mixer[ 5 ] = m_tables->mixer5;
	mixer[ 6 ] = m_tables->mixer6;
	mixer[ 7 ] = m_tables->mixer7;

	summer[ 0 ] = m_tables->summer2;
	summer[ 1 ] = m_tables->summer3;
	summer[ 2 ] = m_tables->summer4;
	summer[ 3 ] = m_tables->summer5;
	summer[ 4 ] = m_tables->summer6;
}
//-----------------------------------------------------------------------------

void FilterModelConfig::buildOpAmpRevTable ( const Spline::Point* opamp_voltage, int opamp_size ) noexcept
{
	// Convert op-amp voltage transfer to 16 bit values
	std::vector<Spline::Point> scaled_voltage ( opamp_size );

	for ( auto i = 0; i < opamp_size; i++ )
	{
		scaled_voltage[ i ].x = N16 * ( opamp_voltage[ i ].x - opamp_voltage[ i ].y ) / 2.0;
		// We add 32768 to get a positive number in the range [0-65535]
		scaled_voltage[ i ].x += double ( 1u << 15 );

		scaled_voltage[ i ].y = N16 * ( opamp_voltage[ i ].x - vmin );
	}

	// Create lookup table mapping capacitor voltage to op-amp input voltage:
	const Spline	s ( scaled_voltage );

	for ( auto x = 0; x < ( 1 << 16 ); x++ )
	{
		const auto	out = s.evaluate ( x );
		// When interpolating outside range the first elements may be negative
		const auto	tmp = out.x > 0.0 ? out.x : 0.0;
		assert ( tmp < 65535.5 );
		m_tables->opamp_rev[ x ] = uint16_t ( tmp + 0.5 );
	}
}
//-----------------------------------------------------------------------------

void FilterModelConfig::setUCoxAndCap ( double new_uCox, double new_C ) noexcept
{
	uCox = new_uCox;
	C = new_C;

	currFactorCoeff = denorm * ( uCox / 2.0 * 1.0e-6 / C );
}
//-----------------------------------------------------------------------------

void FilterModelConfig::buildSummerTable ( OpAmp& opampModel ) noexcept
{
	// The filter summer operates at n ~ 1, and has 5 fundamentally different
	// input configurations (2 - 6 input "resistors").
	//
	// Note that all "on" transistors are modeled as one. This is not
	// entirely accurate, since the input for each transistor is different,
	// and transistors are not linear components. However modeling all
	// transistors separately would be extremely costly.
	const auto	r_N16 = 1.0 / N16;
	auto	rndIdx = 0;		// local dither index (distinct start per builder - see header)

	for ( auto i = 0; i < 5; i++ )
	{
		const auto  idiv = 2 + i;        // 2 - 6 input "resistors"
		const auto  size = idiv << 16;
		const auto  n = double ( idiv );
		const auto	r_idiv = 1.0 / idiv;

		opampModel.reset ();

		for ( auto vi = 0; vi < size; vi++ )
		{
			const auto	vin = vmin + vi * r_N16 * r_idiv;	// vmin .. vmax
			summer[ i ][ vi ] = getNormalizedValue ( opampModel.solve ( n, vin ), rndIdx );
		}
	}
}
//-----------------------------------------------------------------------------

void FilterModelConfig::buildMixerTable ( OpAmp& opampModel, double nRatio ) noexcept
{
	// The audio mixer operates at n ~ 8/6, and has 8 fundamentally different
	// input configurations (0 - 7 input "resistors").
	//
	// All "on", transistors are modeled as one - see comments above for
	// the filter summer.
	const auto	r_N16 = 1.0 / N16;
	auto	rndIdx = 1024;	// local dither index (distinct start per builder - see header)

	for ( auto i = 0; i < 8; i++ )
	{
		const auto  idiv = std::max ( 1, i );
		const auto  size = std::max ( 1, i << 16 );
		const auto  n = i * nRatio;
		const auto	r_idiv = 1.0 / idiv;

		opampModel.reset ();

		for ( auto vi = 0; vi < size; vi++ )
		{
			const auto	vin = vmin + vi * r_N16 * r_idiv;	// vmin .. vmax
			mixer[ i ][ vi ] = getNormalizedValue ( opampModel.solve ( n, vin ), rndIdx );
		}
	}
}
//-----------------------------------------------------------------------------

void FilterModelConfig::buildVolumeTable ( OpAmp& opampModel, double nDivisor ) noexcept
{
	// 4 bit "resistor" ladders in the audio output gain necessitate 16 gain tables.
	// From die photographs of the volume "resistor" ladders it follows that
	// gain ~ vol/12 (assuming ideal op-amps and ideal "resistors").
	const auto	r_N16 = 1.0 / N16;
	auto	rndIdx = 2048;	// local dither index (distinct start per builder - see header)

	for ( auto n8 = 0; n8 < 16; n8++ )
	{
		const auto  size = 1 << 16;
		const auto  n = n8 / nDivisor;

		opampModel.reset ();

		for ( auto vi = 0; vi < size; vi++ )
		{
			const auto	vin = vmin + vi * r_N16; // vmin .. vmax
			m_tables->volume[ n8 ][ vi ] = getNormalizedValue ( opampModel.solve ( n, vin ), rndIdx );
		}
	}
}
//-----------------------------------------------------------------------------

void FilterModelConfig::buildResonanceTable ( OpAmp& opampModel, const double resonance_n[ 16 ], uint16_t* dst ) noexcept
{
	const auto	r_N16 = 1.0 / N16;
	auto	rndIdx = 3072;	// local dither index (distinct start per builder - see header)

	for ( auto n8 = 0; n8 < 16; n8++ )
	{
		const auto	size = 1 << 16;
		opampModel.reset ();

		for ( auto vi = 0; vi < size; vi++ )
		{
			const auto	vin = vmin + vi * r_N16;	// vmin .. vmax
			dst[ ( n8 << 16 ) + vi ] = getNormalizedValue ( opampModel.solve ( resonance_n[ n8 ], vin ), rndIdx );
		}
	}
}
//-----------------------------------------------------------------------------

} // namespace reSIDfp
