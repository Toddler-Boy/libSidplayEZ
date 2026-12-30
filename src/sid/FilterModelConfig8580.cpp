/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2024 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2010 Dag Lem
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

#include "FilterModelConfig8580.h"

#include <algorithm>
#include <bit>
#include <memory>
#include <mutex>

namespace libUltraSID::sid
{

// Measured on CAP1B/CAP1A of a chip marked CSG 8580R5 1690 25
static constexpr Spline::Point	opAmpTransfer8580[] =
{
	{  1.30,  8.91 },	// about where the range starts
	{  4.76,  8.91 },
	{  4.77,  8.90 },
	{  4.78,  8.88 },
	{  4.785, 8.86 },
	{  4.79,  8.80 },
	{  4.795, 8.60 },
	{  4.80,  8.25 },
	{  4.805, 7.50 },
	{  4.81,  6.10 },
	{  4.815, 4.05 },	// change of curvature
	{  4.82,  2.27 },
	{  4.825, 1.65 },
	{  4.83,  1.55 },
	{  4.84,  1.47 },
	{  4.85,  1.43 },
	{  4.87,  1.37 },
	{  4.90,  1.34 },
	{  5.00,  1.30 },
	{  5.10,  1.30 },
	{  8.91,  1.30 },	// about where it ends
};
//-----------------------------------------------------------------------------

// Feedback / input, Filter8580.h explains these "resistors"
static constexpr double	resonanceRatios8580[ 16 ] =
{
		1.4 / 1.0,								//      Rf/Ri   1.4
	( ( 1.4 * 15.3 ) / ( 1.4 + 15.3 ) ) / 1.0,	// (Rf|R1)/Ri   1.28263
	( ( 1.4 * 7.3 ) / ( 1.4 + 7.3 ) ) / 1.0,	// (Rf|R2)/Ri   1.17471
	( ( 1.4 * 4.7 ) / ( 1.4 + 4.7 ) ) / 1.0,	// (Rf|R3)/Ri   1.07869
		1.4 / 1.4,								//      Rf/R4   1
	( ( 1.4 * 15.3 ) / ( 1.4 + 15.3 ) ) / 1.4,	// (Rf|R1)/R4   0.916168
	( ( 1.4 * 7.3 ) / ( 1.4 + 7.3 ) ) / 1.4,	// (Rf|R2)/R4   0.83908
	( ( 1.4 * 4.7 ) / ( 1.4 + 4.7 ) ) / 1.4,	// (Rf|R3)/R4   0.770492
		1.4 / 2.0,								//      Rf/R8   0.7
	( ( 1.4 * 15.3 ) / ( 1.4 + 15.3 ) ) / 2.0,	// (Rf|R1)/R8   0.641317
	( ( 1.4 * 7.3 ) / ( 1.4 + 7.3 ) ) / 2.0,	// (Rf|R2)/R8   0.587356
	( ( 1.4 * 4.7 ) / ( 1.4 + 4.7 ) ) / 2.0,	// (Rf|R3)/R8   0.539344
		1.4 / 2.8,								//      Rf/RC   0.5
	( ( 1.4 * 15.3 ) / ( 1.4 + 15.3 ) ) / 2.8,	// (Rf|R1)/RC   0.458084
	( ( 1.4 * 7.3 ) / ( 1.4 + 7.3 ) ) / 2.8,	// (Rf|R2)/RC   0.41954
	( ( 1.4 * 4.7 ) / ( 1.4 + 4.7 ) ) / 2.8,	// (Rf|R3)/RC   0.385246
};
//-----------------------------------------------------------------------------

FilterModelConfig8580::FilterModelConfig8580 ()
	: FilterModelConfig (
		0.24,					// voltage range of a voice, should be about 0.474 V in theory
		22e-9,					// capacitors
		9.0 * voltageSkew,		// Vdd
		0.80,					// Vth
		100e-6,					// uCox
		opAmpTransfer8580
	)
{
	std::ranges::fill ( voiceInput.offsets, getVoiceOffset ( Vref ) );

	const auto	voiceDc = int ( N16 * ( Vref - vmin ) );

	for ( auto i = 0u; i < 16; ++i )
		filterInputDc[ i ] = std::popcount ( i ) * voiceDc;

	// The first one builds the tables for all of them, the others wait until they're done
	static std::shared_ptr<SharedFilterTables>	sharedTables;
	static std::once_flag						isBuilt;

	std::call_once ( isBuilt, [ this ]
	{
		sharedTables = std::make_shared<SharedFilterTables> ();

		setSharedTables ( sharedTables );
		buildSharedTables ( opAmpTransfer8580, 8.0 / 5.0, 16.0, resonanceRatios8580 );
	} );

	setSharedTables ( sharedTables );
}
//-----------------------------------------------------------------------------

}
