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

#include "FilterModelConfig6581.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <mutex>
#include <utility>
#include <vector>

#include "Dac.h"
#include "OpAmp.h"
#include "TableCache.h"

namespace libUltraSID::sid
{

// The C64's power supplies are slightly out of spec
static constexpr auto	voltageSkew6581 = 1.015;

/**
* Measured on CAP1B/CAP1A of a chip marked MOS 6581R4AR 0687 14. The output voltages of all measured chips,
* and with that the input voltages, are between 0.81 and 10.31 V
*/
static constexpr Spline::Point	opAmpTransfer6581[] =
{
	{  0.81, 10.31 },	// about where the range starts
	{  2.40, 10.31 },
	{  2.60, 10.30 },
	{  2.70, 10.29 },
	{  2.80, 10.26 },
	{  2.90, 10.17 },
	{  3.00, 10.04 },
	{  3.10,  9.83 },
	{  3.20,  9.58 },
	{  3.30,  9.32 },
	{  3.50,  8.69 },
	{  3.70,  8.00 },
	{  4.00,  6.89 },
	{  4.40,  5.21 },
	{  4.54,  4.54 },	// working point (vi = vo)
	{  4.60,  4.19 },
	{  4.80,  3.00 },
	{  4.90,  2.30 },	// change of curvature
	{  4.95,  2.03 },
	{  5.00,  1.88 },
	{  5.05,  1.77 },
	{  5.10,  1.69 },
	{  5.20,  1.58 },
	{  5.40,  1.44 },
	{  5.60,  1.33 },
	{  5.80,  1.26 },
	{  6.00,  1.21 },
	{  6.40,  1.12 },
	{  7.00,  1.02 },
	{  7.50,  0.97 },
	{  8.50,  0.89 },
	{ 10.00,  0.81 },
	{ 10.31,  0.81 },	// about where it ends
};
//-----------------------------------------------------------------------------

struct SharedFilterTables6581 final : public SharedFilterTables
{
	uint16_t	vcr_nVg[ 1 << 16 ];
};
//-----------------------------------------------------------------------------

// The offset gets added to the feedback, which is about 1/Q
[[ nodiscard ]] static std::array<double, 16> getResonanceRatios6581 ( const double offset ) noexcept
{
	std::array<double, 16>	ratios;

	for ( auto i = 0; i < 16; ++i )
		ratios[ size_t ( i ) ] = ( ~i & 0xF ) / 8.0 + offset;

	return ratios;
}
//-----------------------------------------------------------------------------

FilterModelConfig6581::FilterModelConfig6581 ()
	: FilterModelConfig (
		1.5,						// voltage range of a voice, should be about 3.571 V in theory
		470e-12,					// capacitors
		12.0 * voltageSkew6581,		// Vdd
		1.31,						// Vth
		20e-6,						// uCox
		opAmpTransfer6581
	)
{
	updateVoiceDc ();

	// The first one builds the tables for all of them, the others wait until they're done
	static std::shared_ptr<SharedFilterTables6581>	sharedTables;
	static std::once_flag							isBuilt;

	std::call_once ( isBuilt, [ this ]
	{
		sharedTables = std::make_shared<SharedFilterTables6581> ();

		setSharedTables ( sharedTables );
		buildSharedTables ( opAmpTransfer6581, 8.0 / 6.0, 12.0, getResonanceRatios6581 ( 0.0 ) );

		const auto	nVddt = N16 * ( Vddt - vmin );

		for ( auto i = 0u; i < ( 1 << 16 ); ++i )
		{
			// The index is a sum of squares, >> 16 to make it fit
			const auto	nVg = nVddt - std::sqrt ( double ( i << 16 ) );

			assert ( nVg > -0.5 && nVg < 65535.5 );
			sharedTables->vcr_nVg[ i ] = uint16_t ( nVg + 0.5 );
		}
	} );

	setSharedTables ( sharedTables );
	vcr_nVg = sharedTables->vcr_nVg;

	updateVcrIds ();
}
//-----------------------------------------------------------------------------

void FilterModelConfig6581::setTransistors ( const bool hasOldCapacitors, const double saturation )
{
	vcrSaturation = saturation;

	setCapacitance ( hasOldCapacitors ? 2200e-12 : 470e-12 );
	updateVcrIds ();
}
//-----------------------------------------------------------------------------

void FilterModelConfig6581::updateVcrIds ()
{
	static TableCache<std::pair<double, double>, VcrTable>	cache;

	vcr_n_Ids_term = cache.get ( { C, vcrSaturation }, [ this ] { return buildVcrIds (); } );
}
//-----------------------------------------------------------------------------

/**
* One term of the EKV model, the same for both ends of the VCR (see Integrator6581.h):
*
*     Ids = Is * (if - ir)
*     Is = (2 * u*Cox * Ut^2)/k * W/L
*     if = ln^2(1 + e^((k*(Vg - Vt) - Vs)/(2*Ut)))
*     ir = ln^2(1 + e^((k*(Vg - Vt) - Vd)/(2*Ut)))
*/
std::shared_ptr<const FilterModelConfig6581::VcrTable> FilterModelConfig6581::buildVcrIds () const
{
	auto	result = std::make_shared<VcrTable> ();
	auto&	table = *result;

	constexpr auto	wlVcr = 9.0 / 1.0;

	// Moderate inversion characteristic current, without u*Cox
	const auto	Is = ( 2.0 * Ut * Ut ) * wlVcr;

	// Normalized current factor, 1 cycle at 1 MHz
	const auto	N15 = norm * ( ( 1 << 15 ) - 1 );
	const auto	n_Is = N15 * 1.0e-6 / C * Is;
	const auto	scale = n_Is * uCox;

	// Table index -> x. With a k other than 1, Vg would have to be scaled as well
	const auto	r_N16_2Ut = 1.0 / ( N16 * 2.0 * Ut );

	// Mixes the EKV curve and its tangent at x = 0, ln(2)^2 + ln(2)*x. Quiet signals stay the same with it,
	// only the harmonics of loud ones change
	const auto	saturation = std::clamp ( vcrSaturation, 0.0, 1.0 );
	const auto	linearity = 1.0 - saturation;
	const auto	ln2 = std::log ( 2.0 );

	for ( auto i = 0; i < ( 1 << 16 ); ++i )
	{
		const auto	kVgt_Vx = i - ( 1 << 15 );
		const auto	x = kVgt_Vx * r_N16_2Ut;
		const auto	logTerm = std::log1p ( std::exp ( x ) );
		const auto	ekv = logTerm * logTerm;
		const auto	tangent = std::max ( 0.0, ln2 * ln2 + ln2 * x );

		// Scaled by m*2^15
		table[ size_t ( i ) ] = uint16_t ( scale * ( saturation * ekv + linearity * tangent ) );
	}

	// The tangent grows with x and the curve with x^2, so loud signals would get a lower cutoff. That's why
	// the mix is scaled to rise as much as the curve from x = -10 to 10, about 0.5 V around the working point.
	// It's only exact for signals that loud. The factor is 1 to 1.4 down to a saturation of 0.7, and more below
	if ( saturation < 1.0 )
	{
		constexpr auto	range = 10.0;

		const auto	high = std::min ( int ( ( 1 << 15 ) + range / r_N16_2Ut ), ( 1 << 16 ) - 1 );
		const auto	low = std::max ( int ( ( 1 << 15 ) - range / r_N16_2Ut ), 0 );

		auto ekvAt = [ & ] ( const int i )
		{
			const auto	x = ( i - ( 1 << 15 ) ) * r_N16_2Ut;
			const auto	logTerm = std::log1p ( std::exp ( x ) );

			return scale * logTerm * logTerm;
		};

		const auto	ekvRise = ekvAt ( high ) - ekvAt ( low );
		const auto	mixRise = double ( table[ size_t ( high ) ] ) - double ( table[ size_t ( low ) ] );

		if ( mixRise > 0.0 )
		{
			const auto	factor = ekvRise / mixRise;

			for ( auto& value : table )
				value = uint16_t ( std::min ( double ( value ) * factor, 65535.0 ) );
		}
	}

	return result;
}
//-----------------------------------------------------------------------------

void FilterModelConfig6581::setResonance ( const double resonance ) noexcept
{
	constexpr auto	inaudible = 1e-6;

	const auto	offset = std::max ( 0.0, 1.0 - resonance );

	if ( std::fabs ( offset - resonanceOffset ) < inaudible )
		return;

	resonanceOffset = offset;

	if ( offset < inaudible )
	{
		privateResonance.reset ();
		return;
	}

	// Few chips have their own, but then all of their tunes need it
	static TableCache<double, std::vector<uint16_t>, 2>	cache;

	privateResonance = cache.get ( offset, [ this, offset ]
	{
		OpAmp	opAmp ( opAmpTransfer6581, Vddt, vmin, vmax );
		auto	table = std::make_shared<std::vector<uint16_t>> ( 16 << 16 );

		buildResonanceTable ( opAmp, getResonanceRatios6581 ( offset ), table->data () );

		return table;
	} );
}
//-----------------------------------------------------------------------------

void FilterModelConfig6581::setWaveDc ( const double amount ) noexcept
{
	waveDc = amount;
	updateVoiceDc ();
}
//-----------------------------------------------------------------------------

void FilterModelConfig6581::setVoiceBias ( const double bias ) noexcept
{
	// A digi is as loud as the mixer's DC is away from the zero point of the volume's op-amp,
	// so 10 % more or less already make about 5 dB
	voiceScale = 1.0 + 0.1 * std::clamp ( bias, -1.0, 1.0 );
	updateVoiceDc ();
}
//-----------------------------------------------------------------------------

// The DC of a voice goes from about 5.0 to 5.214 V with its envelope
void FilterModelConfig6581::updateVoiceDc () noexcept
{
	Dac	envelopeDac ( 8 );
	envelopeDac.build ( true );

	Dac	oscillatorDac ( 12 );
	oscillatorDac.build ( true );

	// The center of a real chip's waveform DAC is at 0x380, the voices have it at 0x7FF. As the envelope
	// scales the waveform, it scales the difference too
	const auto	waveOffset = waveDc * ( oscillatorDac.getOutput ( 0x7FF, true ) - oscillatorDac.getOutput ( 0x380, true ) ) * voiceVoltageRange;

	constexpr auto	workingPoint = 5.0 * voltageSkew6581;

	idleInput = int ( N16 * ( workingPoint + waveOffset * envelopeDac.getOutput ( 0 ) - vmin ) );

	for ( auto i = 0u; i < 256; ++i )
	{
		const auto	dc = workingPoint * voiceScale + waveOffset * envelopeDac.getOutput ( i );

		voiceDc[ i ] = int ( N16 * ( dc - vmin ) );
		voiceInput.offsets[ i ] = getVoiceOffset ( dc );
	}
}
//-----------------------------------------------------------------------------

std::shared_ptr<const FilterModelConfig6581::CutoffDac> FilterModelConfig6581::getCutoffDac ( const double curve ) const
{
	static TableCache<double, CutoffDac>	cache;

	return cache.get ( curve, [ this, curve ]
	{
		// The DAC's lowest voltage with a curve of 0, and its range
		constexpr auto	dacZero = 6.65;
		constexpr auto	dacScale = 2.63;

		Dac	dac ( 11 );
		dac.build ( true );

		auto	table = std::make_shared<CutoffDac> ();
		auto	ditherIndex = 512;

		for ( auto i = 0u; i < table->size (); ++i )
			( *table )[ i ] = getNormalizedValue ( dacZero + curve + dac.getOutput ( i ) * dacScale, ditherIndex );

		return table;
	} );
}
//-----------------------------------------------------------------------------

}
