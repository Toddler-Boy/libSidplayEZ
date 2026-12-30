#pragma once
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

#include <array>
#include <cstdint>
#include <memory>

#include "../config.h"
#include "FilterModelConfig.h"

namespace libUltraSID::sid
{

class FilterModelConfig6581 final : public FilterModelConfig
{
public:
	using CutoffDac = std::array<uint16_t, 1 << 11>;

	// W/L of the "snake", the resistor next to the VCR
	static constexpr auto	wlSnake = 1.0 / 115.0;

	FilterModelConfig6581 ();

	/**
	* Builds a new table for the VCRs. Fetch it again afterwards, and the current factors too
	*
	* @param saturation 1 = full EKV curve, 0 = its tangent at 0, that's a VCR without distortion
	*/
	void setTransistors ( bool hasOldCapacitors, double saturation );

	/**
	* Fetch the table again afterwards
	*
	* @param resonance 1 = like the measured chip, less = more damping for every value of the register, so also for the highest
	*/
	void setResonance ( double resonance ) noexcept;

	// 0 = the waveform DAC is centered, 1 = with the offset of a real chip. There's headroom up to about 9
	void setWaveDc ( double amount ) noexcept;

	// -1 to 1, how far the voices are off from their 5 V
	void setVoiceBias ( double bias ) noexcept;

	// The output voltages of the cutoff DAC. 0 = high frequencies, 1 = low ones
	[[ nodiscard ]] std::shared_ptr<const CutoffDac> getCutoffDac ( double curve ) const;

	// Gate voltage of the VCR, by the sum of the squared voltages at its input and from the cutoff DAC
	[[ nodiscard ]] const uint16_t* getVcr_nVg () const noexcept			{	return vcr_nVg;	}

	// Its current, by gate voltage - Vth - voltage at one of its ends
	[[ nodiscard ]] const uint16_t* getVcr_n_Ids_term () const noexcept		{	return vcr_n_Ids_term->data ();	}

	// The audio input when nothing is connected to it, the voices' bias doesn't reach it
	[[ nodiscard ]] int getIdleInput () const noexcept						{	return idleInput;	}

	[[ nodiscard ]] sidinline int getVoiceDc ( const unsigned envelope ) const noexcept	{	return voiceDc[ envelope ];	}

private:
	using VcrTable = std::array<uint16_t, 1 << 16>;

	const uint16_t*	vcr_nVg = nullptr;

	std::shared_ptr<const VcrTable>	vcr_n_Ids_term;

	double	vcrSaturation = 1.0;
	double	resonanceOffset = 0.0;
	double	waveDc = 0.0;
	double	voiceScale = 1.0;

	int		voiceDc[ 256 ];		// for each envelope value
	int		idleInput = 0;

	void updateVcrIds ();
	[[ nodiscard ]] std::shared_ptr<const VcrTable> buildVcrIds () const;

	void updateVoiceDc () noexcept;
};
//-----------------------------------------------------------------------------

}
