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

#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "../config.h"
#include "OpAmp.h"
#include "Spline.h"

namespace libUltraSID::sid
{

// The lookup tables that are the same for all chips of a model, by normalized voltages
struct SharedFilterTables
{
	// By the number of inputs
	uint16_t	mixer0[ 1 ];
	uint16_t	mixer1[ 1 << 16 ];
	uint16_t	mixer2[ 2 << 16 ];
	uint16_t	mixer3[ 3 << 16 ];
	uint16_t	mixer4[ 4 << 16 ];
	uint16_t	mixer5[ 5 << 16 ];
	uint16_t	mixer6[ 6 << 16 ];
	uint16_t	mixer7[ 7 << 16 ];

	uint16_t	summer2[ 2 << 16 ];
	uint16_t	summer3[ 3 << 16 ];
	uint16_t	summer4[ 4 << 16 ];
	uint16_t	summer5[ 5 << 16 ];
	uint16_t	summer6[ 6 << 16 ];

	// By the register's value
	uint16_t	volume[ 16 ][ 1 << 16 ];
	uint16_t	resonance[ 16 ][ 1 << 16 ];

	uint16_t	opAmpRev[ 1 << 16 ];
};
//-----------------------------------------------------------------------------

/*
* The parameters of a model's transistors, and the filter's lookup tables made from them.
*
* The tables work with normalized voltages: 16 bits for the range of the op-amps, from vmin to vmax
*/
class FilterModelConfig
{
public:
	// Turns the analog output of a voice into the voltage the filter takes. The two parts are added as
	// integers: a float sum could be calculated together with the product, and end up different on other CPUs
	struct VoiceInput final
	{
		static constexpr auto	fractionBits = 8;

		float	scale = 0.0f;
		int		offsets[ 256 ] = {};	// for each envelope value

		[[ nodiscard ]] static sidinline int normalize ( const float value, const float scale, const int offset ) noexcept	{	return ( int ( value * scale ) + offset ) >> fractionBits;	}
	};

	FilterModelConfig ( const FilterModelConfig& ) = delete;
	FilterModelConfig& operator= ( const FilterModelConfig& ) = delete;

	[[ nodiscard ]] const VoiceInput& getVoiceInput () const noexcept		{	return voiceInput;	}

	// A table for each number of inputs. The mixer's start with none, the summer's with two
	[[ nodiscard ]] const uint16_t* const* getMixer () const noexcept		{	return mixer;		}
	[[ nodiscard ]] const uint16_t* const* getSummer () const noexcept		{	return summer;		}

	// 16 tables in a row, one for each value of the register
	[[ nodiscard ]] const uint16_t* getVolume () const noexcept				{	return tables->volume[ 0 ];	}
	[[ nodiscard ]] const uint16_t* getResonance () const noexcept			{	return privateResonance ? privateResonance->data () : tables->resonance[ 0 ];	}

	// From the voltage across an integrator's capacitor to the input voltage of its op-amp
	[[ nodiscard ]] const uint16_t* getOpAmpRev () const noexcept			{	return tables->opAmpRev;	}

	[[ nodiscard ]] double getVddt () const noexcept						{	return Vddt;	}
	[[ nodiscard ]] double getVth () const noexcept							{	return Vth;		}

	[[ nodiscard ]] uint16_t getNVmin () const noexcept
	{
		const auto	result = N16 * vmin;

		assert ( result >= 0.0 && result < 65536.0 );
		return uint16_t ( result );
	}

	[[ nodiscard ]] sidinline uint16_t getNormalizedValue ( const double value ) const noexcept
	{
		auto	ditherIndex = 4095;
		return getNormalizedValue ( value, ditherIndex );
	}

	// For a transistor with this W/L, 1 cycle at 1 MHz, scaled by 2^N
	template <int N>
	[[ nodiscard ]] sidinline uint16_t getNormalizedCurrentFactor ( const double wl ) const noexcept
	{
		const auto	result = ( 1 << N ) * currFactorCoeff * wl;

		assert ( result >= 0.0 && result < 65536.0 );
		return uint16_t ( result );
	}

protected:
	/**
	* @param C the filter's capacitors
	* @param opAmpTransfer the measured output voltages of an op-amp, from the lowest input voltage to the highest
	*/
	FilterModelConfig ( double voiceVoltageRange, double C, double Vdd, double Vth, double uCox, std::span<const Spline::Point> opAmpTransfer );
	~FilterModelConfig () = default;

	void setCapacitance ( double newC ) noexcept;

	void setSharedTables ( std::shared_ptr<SharedFilterTables> newTables ) noexcept;

	/**
	* Fills the shared tables, that takes a while
	*
	* @param mixerRatio, volumeDivisor, resonanceRatios the ratios of the "resistors" in the op-amps' circuits
	*/
	void buildSharedTables ( std::span<const Spline::Point> opAmpTransfer, double mixerRatio, double volumeDivisor, std::span<const double, 16> resonanceRatios );
	void buildResonanceTable ( OpAmp& opAmp, std::span<const double, 16> ratios, uint16_t* table ) const noexcept;

	// The dither index belongs to the caller. Tables get built on several threads, with a common index they'd
	// come out different every time. Each table starts at another one, so no two get the same dither
	[[ nodiscard ]] sidinline uint16_t getNormalizedValue ( const double value, int& ditherIndex ) const noexcept
	{
		const auto	result = N16 * ( value - vmin ) + dither[ ditherIndex++ & 4095 ];

		assert ( result >= 0.0 && result < 65536.0 );
		return uint16_t ( result );
	}

	[[ nodiscard ]] int getVoiceOffset ( const double dc ) const noexcept	{	return int ( std::lround ( N16 * ( dc - vmin ) * ( 1 << VoiceInput::fractionBits ) ) );	}

	// Thermal voltage kT/q at 27 degrees Celsius, about 26 mV
	static constexpr auto	boltzmannConstant = 1.380649e-23;
	static constexpr auto	electronCharge = 1.602176634e-19;
	static constexpr auto	Ut = ( boltzmannConstant * ( 27.0 + 273.15 ) ) / electronCharge;

	const double	Vth;		// threshold voltage
	const double	Vddt;		// supply voltage Vdd - Vth
	const double	uCox;		// transconductance coefficient u*Cox
	double			C = 0.0;

	// The range of the op-amps
	const double	vmin;
	const double	vmax;
	const double	denorm;
	const double	norm;
	const double	N16;

	const double	voiceVoltageRange;

	VoiceInput		voiceInput;

	// Used instead of the shared table, only by chips with another resonance than the default
	std::shared_ptr<const std::vector<uint16_t>>	privateResonance;

private:
	double			currFactorCoeff = 0.0;

	std::shared_ptr<SharedFilterTables>	tables;

	uint16_t*		mixer[ 8 ] = {};
	uint16_t*		summer[ 5 ] = {};

	double			dither[ 4096 ];

	void buildOpAmpRevTable ( std::span<const Spline::Point> opAmpTransfer ) noexcept;
	void buildSummerTable ( OpAmp& opAmp ) noexcept;
	void buildMixerTable ( OpAmp& opAmp, double ratio ) noexcept;
	void buildVolumeTable ( OpAmp& opAmp, double divisor ) noexcept;
};
//-----------------------------------------------------------------------------

}
