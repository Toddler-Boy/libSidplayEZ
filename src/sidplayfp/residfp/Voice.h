#pragma once
/*
* This file is part of libsidplayfp, a SID player engine.
*
* Copyright 2011-2024 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2004 Dag Lem <resid@nimrod.no>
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

#include "WaveformGenerator.h"
#include "EnvelopeGenerator.h"

namespace reSIDfp
{

/**
* Representation of SID voice block.
*/
template < bool is6581 >
class Voice final
{
public:
	using Oscillator = WaveformGenerator<is6581>;

	Oscillator					waveformGenerator;
	EnvelopeGenerator			envelopeGenerator;

private:
	/// The DAC LUT for analog waveform output
	float*	wavDAC; //-V730_NOINIT this is initialized in the SID constructor

	/// The DAC LUT for analog envelope output
	float*	envDAC; //-V730_NOINIT this is initialized in the SID constructor

	float	envLevel = 0.0f;

public:
	/**
	* Clock several cycles and add up the amplitude modulated waveform output of each.
	*
	* The waveform DAC generates a voltage between
	* 3.43-7 V for the 6581 and 4.5-5 V for the 8580
	* corresponding to oscillator state 0 .. 4095.
	*
	* The envelope DAC generates a voltage between
	* 3.43-7 V for the 6581 and 4.51-4.99 V for the 8580
	* corresponding to envelope state 0 .. 255.
	*
	* The DAC tables hold normalized voltages: the waveform contribution is
	* offset-centered around zero, the envelope scales it by 0..1, so the
	* result spans roughly -0.5 .. 0.5
	*
	* @param cycles how many, up to 8
	* @param ring the oscillator that ring modulates this voice, as it was before these cycles
	* @param sum gets the voice's analog output added
	*/
	sidinline void clock ( const unsigned cycles, Oscillator::Phase ring, float& sum ) noexcept
	{
		for ( auto left = cycles; left; )
		{
			// DAC imperfections are emulated by using the digital output
			// as an index into a DAC lookup table.
			const auto	steady = envelopeGenerator.clockSteady ( left );
			const auto	env = envLevel = envDAC[ envelopeGenerator.output () ];

			const auto	dac = wavDAC;
			auto		level = 0.0f;

			waveformGenerator.clock ( steady, ring, env != 0.0f, [ & ] ( const unsigned int wav, const unsigned count ) sidinline_lambda
			{
				level += dac[ wav ] * float ( count );
			} );

			sum += level * env;

			ring.clock ( steady );
			left -= steady;
		}
	}

	/**
	* Set the analog DAC emulation for waveform generator.
	* Must be called before any operation.
	*
	* @param dac
	*/
	void setWavDAC ( float* dac ) noexcept { wavDAC = dac; }

	/**
	* Set the analog DAC emulation for envelope.
	* Must be called before any operation.
	*
	* @param dac
	*/
	void setEnvDAC ( float* dac ) noexcept { envDAC = dac; }

	/**
	* Write control register.
	*
	* @param control Control register value.
	*/
	void writeCONTROL_REG ( uint8_t control ) noexcept
	{
		waveformGenerator.writeCONTROL_REG ( control );
		envelopeGenerator.writeCONTROL_REG ( control );
	}

	/**
	* SID reset.
	*/
	void reset () noexcept
	{
		waveformGenerator.reset ();
		envelopeGenerator.reset ();
	}

	float getEnvLevel () const noexcept { return envLevel; }
};

} // namespace reSIDfp
