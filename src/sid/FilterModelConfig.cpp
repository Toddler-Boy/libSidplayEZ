/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2024 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2004, 2010 Dag Lem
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

#include <algorithm>
#include <thread>
#include <utility>

namespace libUltraSID::sid
{

FilterModelConfig::FilterModelConfig ( const double _voiceVoltageRange, const double _C, const double Vdd, const double _Vth, const double _uCox, const std::span<const Spline::Point> opAmpTransfer )
	: Vth ( _Vth )
	, Vddt ( Vdd - Vth )
	, uCox ( _uCox )
	, vmin ( opAmpTransfer.front ().x )
	, vmax ( std::max ( Vddt, opAmpTransfer.front ().y ) )
	, denorm ( vmax - vmin )
	, norm ( 1.0 / denorm )
	, N16 ( norm * ( ( 1 << 16 ) - 1 ) )
	, voiceVoltageRange ( _voiceVoltageRange )
{
	// From 0 to 1, and the same on every computer. The random numbers of the standard library aren't
	auto	seed = 3686734u;

	for ( auto& value : dither )
	{
		seed = seed * 1664525 + 1013904223;
		value = ( seed >> 8 ) * ( 1.0 / 16777216.0 );
	}

	setCapacitance ( _C );

	voiceInput.scale = float ( N16 * voiceVoltageRange * ( 1 << VoiceInput::fractionBits ) );
}
//-----------------------------------------------------------------------------

void FilterModelConfig::setCapacitance ( const double newC ) noexcept
{
	C = newC;
	currFactorCoeff = denorm * ( uCox / 2.0 * 1.0e-6 / C );
}
//-----------------------------------------------------------------------------

void FilterModelConfig::setSharedTables ( std::shared_ptr<SharedFilterTables> newTables ) noexcept
{
	tables = std::move ( newTables );

	mixer[ 0 ] = tables->mixer0;
	mixer[ 1 ] = tables->mixer1;
	mixer[ 2 ] = tables->mixer2;
	mixer[ 3 ] = tables->mixer3;
	mixer[ 4 ] = tables->mixer4;
	mixer[ 5 ] = tables->mixer5;
	mixer[ 6 ] = tables->mixer6;
	mixer[ 7 ] = tables->mixer7;

	summer[ 0 ] = tables->summer2;
	summer[ 1 ] = tables->summer3;
	summer[ 2 ] = tables->summer4;
	summer[ 3 ] = tables->summer5;
	summer[ 4 ] = tables->summer6;
}
//-----------------------------------------------------------------------------

void FilterModelConfig::buildSharedTables ( const std::span<const Spline::Point> opAmpTransfer, const double mixerRatio, const double volumeDivisor, const std::span<const double, 16> resonanceRatios )
{
	buildOpAmpRevTable ( opAmpTransfer );

	// An op-amp keeps its last solution, so every thread needs its own
	auto start = [ this, opAmpTransfer ] ( const auto build )
	{
		return std::thread ( [ this, opAmpTransfer, build ]
		{
			OpAmp	opAmp ( opAmpTransfer, Vddt, vmin, vmax );
			build ( opAmp );
		} );
	};

	std::thread	threads[] =
	{
		start ( [ this ] ( OpAmp& opAmp )					{	buildSummerTable ( opAmp );					} ),
		start ( [ this, mixerRatio ] ( OpAmp& opAmp )		{	buildMixerTable ( opAmp, mixerRatio );		} ),
		start ( [ this, volumeDivisor ] ( OpAmp& opAmp )	{	buildVolumeTable ( opAmp, volumeDivisor );	} ),
		start ( [ this, resonanceRatios ] ( OpAmp& opAmp )	{	buildResonanceTable ( opAmp, resonanceRatios, tables->resonance[ 0 ] );	} ),
	};

	for ( auto& thread : threads )
		thread.join ();
}
//-----------------------------------------------------------------------------

void FilterModelConfig::buildOpAmpRevTable ( const std::span<const Spline::Point> opAmpTransfer ) noexcept
{
	std::vector<Spline::Point>	points;

	// The capacitor's voltage can be negative, so 0 is in the middle of the table
	for ( const auto& [ vi, vo ] : opAmpTransfer )
		points.push_back ( { N16 * ( vi - vo ) / 2.0 + double ( 1 << 15 ), N16 * ( vi - vmin ) } );

	const Spline	curve ( points );

	for ( auto i = 0; i < ( 1 << 16 ); ++i )
	{
		// Below the first point it can get negative
		const auto	vx = std::max ( curve.evaluate ( i ).value, 0.0 );

		assert ( vx < 65535.5 );
		tables->opAmpRev[ i ] = uint16_t ( vx + 0.5 );
	}
}
//-----------------------------------------------------------------------------

/**
* The summer works at n ~ 1 and has 2 to 6 input "resistors". Those that are on count as one, which isn't quite
* right: each has another input, and transistors aren't linear. But to model every one of them would cost far too much
*/
void FilterModelConfig::buildSummerTable ( OpAmp& opAmp ) noexcept
{
	const auto	r_N16 = 1.0 / N16;
	auto		ditherIndex = 0;

	for ( auto i = 0; i < 5; ++i )
	{
		const auto	numInputs = 2 + i;
		const auto	size = numInputs << 16;
		const auto	n = double ( numInputs );
		const auto	r_numInputs = 1.0 / numInputs;

		opAmp.reset ();

		for ( auto vi = 0; vi < size; ++vi )
			summer[ i ][ vi ] = getNormalizedValue ( opAmp.solve ( n, vmin + vi * r_N16 * r_numInputs ), ditherIndex );
	}
}
//-----------------------------------------------------------------------------

// The mixer has 0 to 7 inputs, those that are on count as one here too
void FilterModelConfig::buildMixerTable ( OpAmp& opAmp, const double ratio ) noexcept
{
	const auto	r_N16 = 1.0 / N16;
	auto		ditherIndex = 1024;

	for ( auto i = 0; i < 8; ++i )
	{
		const auto	size = std::max ( 1, i << 16 );
		const auto	n = i * ratio;
		const auto	r_numInputs = 1.0 / std::max ( 1, i );

		opAmp.reset ();

		for ( auto vi = 0; vi < size; ++vi )
			mixer[ i ][ vi ] = getNormalizedValue ( opAmp.solve ( n, vmin + vi * r_N16 * r_numInputs ), ditherIndex );
	}
}
//-----------------------------------------------------------------------------

// The volume is a ladder of 4 "resistors". With ideal ones and ideal op-amps, the gain would be volume / divisor
void FilterModelConfig::buildVolumeTable ( OpAmp& opAmp, const double divisor ) noexcept
{
	const auto	r_N16 = 1.0 / N16;
	auto		ditherIndex = 2048;

	for ( auto i = 0; i < 16; ++i )
	{
		const auto	n = i / divisor;

		opAmp.reset ();

		for ( auto vi = 0; vi < ( 1 << 16 ); ++vi )
			tables->volume[ i ][ vi ] = getNormalizedValue ( opAmp.solve ( n, vmin + vi * r_N16 ), ditherIndex );
	}
}
//-----------------------------------------------------------------------------

void FilterModelConfig::buildResonanceTable ( OpAmp& opAmp, const std::span<const double, 16> ratios, uint16_t* const table ) const noexcept
{
	const auto	r_N16 = 1.0 / N16;
	auto		ditherIndex = 3072;

	for ( auto i = 0; i < 16; ++i )
	{
		opAmp.reset ();

		for ( auto vi = 0; vi < ( 1 << 16 ); ++vi )
			table[ ( i << 16 ) + vi ] = getNormalizedValue ( opAmp.solve ( ratios[ size_t ( i ) ], vmin + vi * r_N16 ), ditherIndex );
	}
}
//-----------------------------------------------------------------------------

}
