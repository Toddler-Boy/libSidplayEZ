/*
* This file is part of libsidplayfp, a SID player engine.
*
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
#include <cmath>
#include <thread>
#include <tuple>

#include "Integrator6581.h"
#include "OpAmp.h"
#include "TableCache.h"

namespace reSIDfp
{

constexpr auto	DAC_BITS = 11u;
constexpr auto	OPAMP_SIZE_6581 = 33u;

/**
* This is the SID 6581 op-amp voltage transfer function, measured on
* CAP1B/CAP1A on a chip marked MOS 6581R4AR 0687 14.
* All measured chips have op-amps with output voltages (and thus input
* voltages) within the range of 0.81V - 10.31V.
*/
constexpr Spline::Point opamp_voltage_6581[ OPAMP_SIZE_6581 ] =
{
	{  0.81, 10.31 },  // Approximate start of actual range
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
	{  4.54,  4.54 },  // Working point (vi = vo)
	{  4.60,  4.19 },
	{  4.80,  3.00 },
	{  4.90,  2.30 },  // Change of curvature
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
	{ 10.31,  0.81 },  // Approximate end of actual range
};

// Static shared-table cache: one set of tables for all 6581 instances with
// default configuration.  s_tablesOnce guarantees thread-safe single build.
std::shared_ptr<SharedFilterTables6581>	FilterModelConfig6581::s_sharedTables;
std::once_flag							FilterModelConfig6581::s_tablesOnce;

//-----------------------------------------------------------------------------

void FilterModelConfig6581::setFilter_uCoxAndCap ( double newUCox, bool oldCap ) noexcept
{
	newUCox = std::clamp ( newUCox, 1.0, 40.0 );

	const auto	cap = oldCap ? 2200.0 : 470.0;

	setUCoxAndCap ( newUCox * 1e-6, cap * 1e-12 );

	clFilterVcrIds ();
}
//-----------------------------------------------------------------------------

void FilterModelConfig6581::setVoiceDCDrift ( double drift ) noexcept
{
	voiceDCDrift = drift;
	updateVoiceDC ();
}
//-----------------------------------------------------------------------------

void FilterModelConfig6581::setWaveDCOffset ( double adjustment ) noexcept
{
	waveDCOffset = adjustment;
	updateVoiceDC ();
}
//-----------------------------------------------------------------------------

void FilterModelConfig6581::setVoiceDCBias ( double bias ) noexcept
{
	// The usable spread is narrow - a 10% operating-point shift is already
	// ~5 dB of digi level - so the exposed -1 .. 1 maps to a 0.9 .. 1.1 scale
	voiceDCBias = 1.0 + 0.1 * std::max ( -1.0, std::min ( 1.0, bias ) );
	updateVoiceDC ();
}
//-----------------------------------------------------------------------------

void FilterModelConfig6581::updateVoiceDC () noexcept
{
	/**
	* On 6581 the DC offset varies between ~5.0V and ~5.214V depending on
	* the envelope value.
	*/
	Dac	envDac ( 8 );
	envDac.kinkedDac ( true );

	// The oscDAC table stays centered at 0x7ff; the real chip's 0x380 center is
	// equivalent to adding delta * envelope here, since voice output is
	// wavDAC[wav] * envDAC[env]. Folding it into this LUT keeps normalizedVoiceDC
	// and the filter-input leak compensation in sync for free
	Dac	oscDac ( 12 );
	oscDac.kinkedDac ( true );

	const auto	waveDC = waveDCOffset * ( oscDac.getOutput ( 0x7ff, true ) - oscDac.getOutput ( 0x380, true ) ) * voice_voltage_range;

	for ( auto i = 0; i < 256; ++i )
	{
		voiceDC[ i ] = 5.0 * VOLTAGE_SKEW * voiceDCBias + ( voiceDCDrift * 0.2143 + waveDC ) * envDac.getOutput ( i );
		normalizedVoiceDC[ i ] = int ( N16 * ( voiceDC[ i ] - vmin ) );
		voiceInput.offsets[ i ] = getVoiceOffset ( voiceDC[ i ] );
	}
}
//-----------------------------------------------------------------------------

FilterModelConfig6581::FilterModelConfig6581 ()
	: FilterModelConfig (
		1.5,					// voice voltage range FIXME should theoretically be ~3,571V
		470e-12,				// capacitor value
		12.0 * VOLTAGE_SKEW,	// Vdd
		1.31,					// Vth
		20e-6,					// uCox
		opamp_voltage_6581,
		OPAMP_SIZE_6581
	)
	, WL_vcr ( 9.0 / 1.0 )
	, WL_snake ( 1.0 / 115.0 )
	, dac_zero ( 6.65 )
	, dac_scale ( 2.63 )
	, dac ( DAC_BITS )
{
	dac.kinkedDac ( true );

	updateVoiceDC ();

	// Build shared tables exactly once across all instances.
	// The call_once lambda runs in whichever thread constructs the first instance;
	// all other threads block until construction is complete, then reuse the result.
	std::call_once ( s_tablesOnce, [this]
	{
		auto newTbls = std::make_shared<SharedFilterTables6581> ();

		// Wire this instance to newTbls so that the build helpers can write
		// through the mixer/summer pointer arrays in the base class.
		assignSharedTables ( newTbls );
		m_tables6581 = newTbls.get ();
		vcr_nVg_ptr  = newTbls->vcr_nVg;

		buildOpAmpRevTable ( opamp_voltage_6581, OPAMP_SIZE_6581 );

		// Create lookup tables for gains / summers
		auto clBuildSummerTable = [ this ]
		{
			OpAmp   opampModel ( std::vector<Spline::Point> ( std::begin ( opamp_voltage_6581 ), std::end ( opamp_voltage_6581 ) ), Vddt, vmin, vmax );
			buildSummerTable ( opampModel );
		};
		auto clBuildMixerTable = [ this ]
		{
			OpAmp   opampModel ( std::vector<Spline::Point> ( std::begin ( opamp_voltage_6581 ), std::end ( opamp_voltage_6581 ) ), Vddt, vmin, vmax );
			buildMixerTable ( opampModel, 8.0 / 6.0 );
		};
		auto clBuildVolumeTable = [ this ]
		{
			OpAmp   opampModel ( std::vector<Spline::Point> ( std::begin ( opamp_voltage_6581 ), std::end ( opamp_voltage_6581 ) ), Vddt, vmin, vmax );
			buildVolumeTable ( opampModel, 12.0 );
		};
		auto clBuildResonanceTable = [ this ]
		{
			OpAmp   opampModel ( std::vector<Spline::Point> ( std::begin ( opamp_voltage_6581 ), std::end ( opamp_voltage_6581 ) ), Vddt, vmin, vmax );

			// build temp n table
			double	resonance_n[ 16 ];
			for ( auto n8 = 0; n8 < 16; n8++ )
				resonance_n[ n8 ] = ( ~n8 & 0xF ) / 8.0;

			buildResonanceTable ( opampModel, resonance_n, &m_tables->resonance[ 0 ][ 0 ] );
		};
		auto clFilterVcrVg = [ this ]
		{
			const auto  nVddt = N16 * ( Vddt - vmin );

			for ( auto i = 0u; i < ( 1 << 16 ); i++ )
			{
				// The table index is right-shifted 16 times in order to fit in
				// 16 bits; the argument to sqrt is thus multiplied by (1 << 16).
				const auto  tmp = nVddt - std::sqrt ( double ( i << 16 ) );
				assert ( tmp > -0.5 && tmp < 65535.5 );
				m_tables6581->vcr_nVg[ i ] = uint16_t ( tmp + 0.5 );
			}
		};

		auto	thdSummer = std::thread ( clBuildSummerTable );
		auto	thdMixer = std::thread ( clBuildMixerTable );
		auto	thdVolume = std::thread ( clBuildVolumeTable );
		auto	thdResonance = std::thread ( clBuildResonanceTable );
		auto	thdFilterVcrVg = std::thread ( clFilterVcrVg );

		thdSummer.join ();
		thdMixer.join ();
		thdVolume.join ();
		thdResonance.join ();
		thdFilterVcrVg.join ();

		// Publish to the static cache so subsequent instances can reuse.
		s_sharedTables = std::move ( newTbls );
	} );

	// If this instance was not the builder (call_once ran in another thread),
	// wire up the pointers to the already-built shared tables.
	if ( ! m_tables )
	{
		assignSharedTables ( s_sharedTables );
		m_tables6581 = static_cast<SharedFilterTables6581*> ( m_tables.get () );
		vcr_nVg_ptr  = m_tables6581->vcr_nVg;
	}

	clFilterVcrIds ();
}
//-----------------------------------------------------------------------------

void FilterModelConfig6581::clFilterVcrIds ()
{
	static TableCache<std::tuple<double, double, double>, VcrTable>	cache;

	vcr_n_Ids_term = cache.get ( { uCox, C, vcrSaturation }, [ this ] { return buildVcrIds (); } );
}
//-----------------------------------------------------------------------------

std::shared_ptr<const FilterModelConfig6581::VcrTable> FilterModelConfig6581::buildVcrIds () const
{
	auto	result = std::make_shared<VcrTable> ();
	auto&	table = *result;

	//  EKV model:
	//
	//  Ids = Is * (if - ir)
	//  Is = (2 * u*Cox * Ut^2)/k * W/L
	//  if = ln^2(1 + e^((k*(Vg - Vt) - Vs)/(2*Ut))
	//  ir = ln^2(1 + e^((k*(Vg - Vt) - Vd)/(2*Ut))

	// moderate inversion characteristic current
	const auto  Is = ( 2.0 * Ut * Ut ) * WL_vcr;

	// Normalized current factor for 1 cycle at 1MHz
	const auto  N15 = norm * ( ( 1 << 15 ) - 1 );
	const auto  n_Is = N15 * 1.0e-6 / C * Is;

	// kVgt_Vx = k*(Vg - Vt) - Vx
	// I.e. if k != 1.0, Vg must be scaled accordingly
	const auto	r_N16_2Ut = 1.0 / ( N16 * 2.0 * Ut );

	// Blend between the full EKV curve and its tangent at x=0.
	// f_lin(x) = log(2)² + log(2)·x  (clamped to 0)
	// Both curves share the same slope at x = 0, but diverge at large
	// signal swings. A large-signal correction below compensates for
	// the resulting cutoff shift.
	// Only large-signal harmonic content changes.
	const auto	sat = std::clamp ( vcrSaturation, 0.0, 1.0 );
	const auto	lin = 1.0 - sat;
	const auto	log2 = std::log ( 2.0 );
	const auto	scale = n_Is * uCox;

	for ( auto i = 0; i < ( 1 << 16 ); i++ )
	{
		const auto	kVgt_Vx = i - ( 1 << 15 );
		const auto	x = kVgt_Vx * r_N16_2Ut;
		const auto	log_term = std::log1p ( std::exp ( x ) );
		const auto	f_ekv = log_term * log_term;
		const auto	f_lin = std::max ( 0.0, log2 * log2 + log2 * x );

		// Scaled by m*2^15
		table[ size_t ( i ) ] = uint16_t ( scale * ( sat * f_ekv + lin * f_lin ) );
	}

	// --- Large-signal transconductance correction ---
	//
	// The linear blend component grows as log(2)·x while the EKV grows as x²,
	// so the blended table has lower large-signal transconductance than the pure
	// EKV table. This shifts the perceived cutoff frequency downward.
	//
	// Fix: compute the chord slope of the blended table over a representative
	// signal range and scale all entries so it matches the EKV chord slope.
	// This makes the filter's effective transconductance (and thus its perceived
	// cutoff) match the EKV reference at that amplitude.
	//
	// Reference amplitude: x = ±10 in EKV normalised units, which corresponds
	// to roughly 0.5 V signal at the operating point. The correction is exact at
	// this amplitude and approximate elsewhere. For sat ∈ [0.7, 1.0] the factor
	// is ≈ 1.0–1.4×; at lower saturation values it grows larger because the
	// linear approximation diverges substantially from the EKV at large swings.
	if ( sat < 1.0 )
	{
		const auto	x_ref = 10.0;
		const int	i_hi  = std::min ( int ( ( 1 << 15 ) + x_ref / r_N16_2Ut ), ( 1 << 16 ) - 1 );
		const int	i_lo  = std::max ( int ( ( 1 << 15 ) - x_ref / r_N16_2Ut ), 0 );

		auto ekvAt = [ & ] ( int i ) -> double
		{
			const auto	x  = ( i - ( 1 << 15 ) ) * r_N16_2Ut;
			const auto	lt = std::log1p ( std::exp ( x ) );
			return scale * lt * lt;
		};

		const auto	chord_ekv     = ekvAt ( i_hi ) - ekvAt ( i_lo );
		const auto	chord_blended = double ( table[ size_t ( i_hi ) ] ) - double ( table[ size_t ( i_lo ) ] );

		if ( chord_blended > 0.0 )
		{
			const auto	k = chord_ekv / chord_blended;
			for ( auto i = 0; i < ( 1 << 16 ); i++ )
				table[ size_t ( i ) ] = uint16_t ( std::min ( double ( table[ size_t ( i ) ] ) * k, 65535.0 ) );
		}
	}

	return result;
}
//-----------------------------------------------------------------------------

void FilterModelConfig6581::setVcrSaturation ( double saturation ) noexcept
{
	vcrSaturation = saturation;
	clFilterVcrIds ();
}
//-----------------------------------------------------------------------------

void FilterModelConfig6581::setResonance ( double resonance ) noexcept
{
	// Internally an offset added to the feedback coefficient, 0 = stock table
	const auto	offset = std::max ( 0.0, 1.0 - resonance );

	// A tiny delta is inaudible, so treat near-equal offsets as unchanged and keep
	// the table this instance already has
	if ( std::fabs ( offset - bandpassWidthOffset ) < 1e-6 )
		return;

	bandpassWidthOffset = offset;

	// The shared table is built at the default offset, so that case needs no copy
	if ( offset < 1e-6 )
	{
		privateResonance.reset ();
		return;
	}

	// Few chips have their own, but then all of their tunes need it
	static TableCache<double, std::vector<uint16_t>, 2>	cache;

	privateResonance = cache.get ( offset, [ this, offset ]
	{
		// Build the resonance table with a constant floor added to the feedback
		// coefficient (≈ 1/Q). More feedback means more damping, a wider band with
		// lower resonance. This also widens the maximum-resonance register
		// (whose feedback is 0), modelling weak chips whose resonance never
		// narrowed much.
		OpAmp	opampModel ( std::vector<Spline::Point> ( std::begin ( opamp_voltage_6581 ), std::end ( opamp_voltage_6581 ) ), Vddt, vmin, vmax );

		double	resonance_n[ 16 ];
		for ( auto n8 = 0; n8 < 16; n8++ )
			resonance_n[ n8 ] = ( ~n8 & 0xF ) / 8.0 + offset;

		auto	table = std::make_shared<std::vector<uint16_t>> ( resonanceTableSize );
		buildResonanceTable ( opampModel, resonance_n, table->data () );

		return table;
	} );
}
//-----------------------------------------------------------------------------

uint16_t* FilterModelConfig6581::getDAC ( double adjustment ) const noexcept
{
	const auto  _dac_zero = getDacZero ( adjustment );

	auto    f0_dac = new uint16_t[ 1 << DAC_BITS ];

	auto	rndIdx = 512;	// local dither index (distinct start per builder - see getNormalizedValue)
	for ( auto i = 0u; i < ( 1 << DAC_BITS ); i++ )
		f0_dac[ i ] = getNormalizedValue ( _dac_zero + dac.getOutput ( i ) * dac_scale, rndIdx );

	return f0_dac;
}
//-----------------------------------------------------------------------------

} // namespace reSIDfp
