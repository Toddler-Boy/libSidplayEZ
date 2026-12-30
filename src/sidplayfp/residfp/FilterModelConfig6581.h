#pragma once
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

#include <array>
#include <memory>
#include <mutex>

#include "FilterModelConfig.h"
#include "Dac.h"

namespace reSIDfp
{

/**
* Extends SharedFilterTables with the 6581-specific vcr_nVg table, which
* depends only on the fixed opamp curve and supply voltages.
*/
struct SharedFilterTables6581 : public SharedFilterTables
{
	uint16_t	vcr_nVg[ 1 << 16 ];
};


/**
* Calculate parameters for 6581 filter emulation.
*/
class FilterModelConfig6581 final : public FilterModelConfig
{
private:
	/**
	* Power bricks generate voltages slightly out of spec
	*/
	static constexpr auto	VOLTAGE_SKEW = 1.015;

	// Transistor parameters.
	//@{
	const double WL_vcr;        ///< W/L for VCR
	const double WL_snake;      ///< W/L for "snake"
	//@}

	// DAC parameters.
	//@{
	const double dac_zero;
	const double dac_scale;
	//@}

	// DAC lookup table
	Dac	dac;

	// ------------------------------------------------------------------
	// Shared static tables (built once, reused by all instances with the
	// same configuration).  Protected by s_tablesOnce.
	// ------------------------------------------------------------------
	static std::shared_ptr<SharedFilterTables6581>	s_sharedTables;
	static std::once_flag							s_tablesOnce;

	// Feedback offset this instance's resonance table reflects, so setResonance
	// can skip the rebuild when unchanged
	double											bandpassWidthOffset = 0.0;

	// Typed alias for the shared block (avoids repeated static_cast).
	SharedFilterTables6581*	m_tables6581 = nullptr;

	// Points into m_tables6581->vcr_nVg; set after assignSharedTables().
	const uint16_t*	vcr_nVg_ptr = nullptr;

	// ------------------------------------------------------------------
	// Per-instance tables (depend on tunable parameters).
	// ------------------------------------------------------------------

	// VCR drain-current term — rebuilt by setFilter_uCoxAndCap / setVcrSaturation.
	using VcrTable = std::array<uint16_t, 1 << 16>;
	std::shared_ptr<const VcrTable>	vcr_n_Ids_term;

	double	vcrSaturation = 1.0;	// 0.0 = linear VCR, 1.0 = full EKV nonlinearity

	void clFilterVcrIds ();
	[[ nodiscard ]] std::shared_ptr<const VcrTable> buildVcrIds () const;
	[[ nodiscard ]] sidinline double getDacZero ( double adjustment ) const noexcept {	return dac_zero + adjustment;	}

	// Voice DC offset LUT (depends on the drift and wave-offset parameters).
	double	voiceDC[ 256 ];
	int		normalizedVoiceDC[ 256 ];	// getNormalizedVoice(0.0f, env) for each envelope value

	// Drift is not a chip-profile field; the player applies it at every tune
	// load (0 for emu-editor routines)
	double	voiceDCDrift = 0.0;
	double	waveDCOffset = 0.0;
	double	voiceDCBias  = 1.0;

	void updateVoiceDC () noexcept;

public:
	FilterModelConfig6581 ();

	// Set support-hardware for the filter model.
	// This is used to adjust the model for different hardware revisions of the C64
	void setFilter_uCoxAndCap ( double newUCox, bool oldCap ) noexcept;

	/**
	* Set VCR saturation amount. Blends vcr_n_Ids_term between the full EKV
	* log²(1+eˣ) curve (1.0) and a linear approximation tangent at x=0 (0.0).
	* Rebuilds the table; not intended for per-sample use.
	*/
	void setVcrSaturation ( double saturation ) noexcept;

	/**
	* Set resonance strength: 1 = stock chip, lower adds a constant floor to
	* the resonance feedback coefficient (≈ 1/Q) across all registers,
	* weakening the peak and widening the band.
	* Any value but the default gives this instance a private 2 MiB table, so the
	* pointer from getResonance () changes and callers must re-fetch it.
	* Rebuilds the table; not intended for per-sample use.
	*/
	void setResonance ( double resonance ) noexcept;

	void setVoiceDCDrift ( double drift ) noexcept;

	/**
	* Set the 6581 waveform DAC DC offset: the real DAC centers at 0x380, not
	* mid-scale, so every playing voice adds envelope-scaled DC to the mix.
	* 0 = centered, 1 = real chip; unclamped, headroom ends ~9.
	* Rebuilds the voice DC LUT; not for per-sample use.
	*/
	void setWaveDCOffset ( double adjustment ) noexcept;

	/**
	* Set the voice DC bias, the per-chip spread of the ~5V operating point.
	* Digi amplitude follows the distance between mixer DC and the volume
	* op-amp's null, so this is the digi-loudness spread of real chips.
	* -1 .. 1 (clamped) maps to a 0.9 .. 1.1 scale of the operating point,
	* roughly -5 .. +5 dB of digi. Rebuilds the voice DC LUT; not per-sample.
	*/
	void setVoiceDCBias ( double bias ) noexcept;

	/**
	* Construct an 11 bit cutoff frequency DAC output voltage table.
	* Ownership is transferred to the requester which becomes responsible
	* of freeing the object when done.
	*
	* @param adjustment
	* @return the DAC table
	*/
	[[ nodiscard ]] uint16_t* getDAC ( double adjustment ) const noexcept;
	[[ nodiscard ]] double getWL_snake () const noexcept { return WL_snake; }

	[[ nodiscard ]] sidinline uint16_t getVcr_nVg ( const int i ) const noexcept {	return vcr_nVg_ptr[ i ]; }
	[[ nodiscard ]] sidinline unsigned int getVcr_n_Ids_term ( const int i ) const noexcept {	return ( *vcr_n_Ids_term )[ size_t ( i ) ]; }
	[[ nodiscard ]] sidinline const uint16_t* getVcr_nVgPtr () const noexcept { return vcr_nVg_ptr; }
	[[ nodiscard ]] sidinline const uint16_t* getVcr_n_Ids_termPtr () const noexcept { return vcr_n_Ids_term->data (); }

	[[ nodiscard ]] sidinline int getNormalizedVoiceDC ( unsigned int env ) const noexcept { return normalizedVoiceDC[ env ]; }

	[[ nodiscard ]] sidinline int getNormalizedVoice ( float value, unsigned int env ) const noexcept
	{
		const auto	tmp = N16 * ( ( value * voice_voltage_range + voiceDC[ env ] ) - vmin );

		assert ( tmp >= 0.0 && tmp < 65536.0 );
		return int ( tmp );
	}

	#if 0
		[[ nodiscard ]] sidinline double getUt () const { return Ut; }
		[[ nodiscard ]] sidinline double getN16 () const { return N16; }
	#endif
};

} // namespace reSIDfp
