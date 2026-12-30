#pragma once
/*
* This file is part of libsidplayfp, a SID player engine.
*
* Copyright 2011-2023 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2004,2010 Dag Lem <resid@nimrod.no>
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

#include <algorithm>
#include <array>
#include <vector>

#include "VoiceTables.h"
#include "WaveformCalculator.h"

#include "../../EZ/config.h"

namespace reSIDfp
{

/*
* This is what happens when the lfsr is clocked:
*
* cycle 0: bit 19 of the accumulator goes from low to high, the noise register acts normally,
*          the output may pulldown a bit;
*
* cycle 1: first phase of the shift, the bits are interconnected and the output of each bit
*          is latched into the following. The output may overwrite the latched value.
*
* cycle 2: second phase of the shift, the latched value becomes active in the first
*          half of the clock and from the second half the register returns to normal operation.
*
* When the test or reset lines are active the first phase is executed at every cyle
* until the signal is released triggering the second phase.
*
*      |       |    bit n     |   bit n+1
*      | bit19 | latch output | latch output
* -----+-------+--------------+--------------
* phi1 |   0   |   A <-> A    |   B <-> B
* phi2 |   0   |   A <-> A    |   B <-> B
* -----+-------+--------------+--------------
* phi1 |   1   |   A <-> A    |   B <-> B      <- bit19 raises
* phi2 |   1   |   A <-> A    |   B <-> B
* -----+-------+--------------+--------------
* phi1 |   1   |   X     A  --|-> A     B      <- shift phase 1
* phi2 |   1   |   X     A  --|-> A     B
* -----+-------+--------------+--------------
* phi1 |   1   |   X --> X    |   A --> A      <- shift phase 2
* phi2 |   1   |   X <-> X    |   A <-> A
*
*
* Normal cycles
* -------------
* Normally, when noise is selected along with another waveform,
* c1 and c2 are closed and the output bits pull down the corresponding
* shift register bits.
*
*        noi_out_x             noi_out_x+1
*          ^                     ^
*          |                     |
*          +-------------+       +-------------+
*          |             |       |             |
*          +---o<|---+   |       +---o<|---+   |
*          |         |   |       |         |   |
*       c2 |      c1 |   |    c2 |      c1 |   |
*          |         |   |       |         |   |
*  >---/---+---|>o---+   +---/---+---|>o---+   +---/--->
*      LC                    LC                    LC
*
*
* Shift phase 1
* -------------
* During shift phase 1 c1 and c2 are open, the SR bits are floating
* and will be driven by the output of combined waveforms,
* or slowly turn high.
*
*        noi_out_x             noi_out_x+1
*          ^                     ^
*          |                     |
*          +-------------+       +-------------+
*          |             |       |             |
*          +---o<|---+   |       +---o<|---+   |
*          |         |   |       |         |   |
*       c2 /      c1 /   |    c2 /      c1 /   |
*          |         |   |       |         |   |
*  >-------+---|>o---+   +-------+---|>o---+   +------->
*      LC                    LC                    LC
*
*
* Shift phase 2 (phi1)
* --------------------
* During the first half cycle of shift phase 2 c1 is closed
* so the value from of noi_out_x-1 enters the bit.
*
*        noi_out_x             noi_out_x+1
*          ^                     ^
*          |                     |
*          +-------------+       +-------------+
*          |             |       |             |
*          +---o<|---+   |       +---o<|---+   |
*          |         |   |       |         |   |
*       c2 /      c1 |   |    c2 /      c1 |   |
*          |         |   |       |         |   |
*  >---/---+---|>o---+   +---/---+---|>o---+   +---/--->
*      LC                    LC                    LC
*
*
* Shift phase 2 (phi2)
* --------------------
* On the second half of shift phase 2 c2 closes and
* we're back to normal cycles.
*/

sidinline unsigned int get_noise_writeback ( unsigned int waveform_output ) noexcept
{
	return
		( ( waveform_output & ( 1u << 11 ) ) >> 9 ) |  // Bit 11 -> bit 20
		( ( waveform_output & ( 1u << 10 ) ) >> 6 ) |  // Bit 10 -> bit 18
		( ( waveform_output & ( 1u << 9 ) ) >> 1 ) |  // Bit  9 -> bit 14
		( ( waveform_output & ( 1u << 8 ) ) << 3 ) |  // Bit  8 -> bit 11
		( ( waveform_output & ( 1u << 7 ) ) << 6 ) |  // Bit  7 -> bit  9
		( ( waveform_output & ( 1u << 6 ) ) << 11 ) |  // Bit  6 -> bit  5
		( ( waveform_output & ( 1u << 5 ) ) << 15 ) |  // Bit  5 -> bit  2
		( ( waveform_output & ( 1u << 4 ) ) << 18 );   // Bit  4 -> bit  0
}

/**
* A 24 bit accumulator is the basis for waveform generation.
* FREQ is added to the lower 16 bits of the accumulator each cycle.
* The accumulator is set to zero when TEST is set, and starts counting
* when TEST is cleared.
*
* Waveforms are generated as follows:
*
* - No waveform:
* When no waveform is selected, the DAC input is floating.
*
*
* - Triangle:
* The upper 12 bits of the accumulator are used.
* The MSB is used to create the falling edge of the triangle by inverting
* the lower 11 bits. The MSB is thrown away and the lower 11 bits are
* left-shifted (half the resolution, full amplitude).
* Ring modulation substitutes the MSB with MSB EOR NOT sync_source MSB.
*
*
* - Sawtooth:
* The output is identical to the upper 12 bits of the accumulator.
*
*
* - Pulse:
* The upper 12 bits of the accumulator are used.
* These bits are compared to the pulse width register by a 12 bit digital
* comparator; output is either all one or all zero bits.
* The pulse setting is delayed one cycle after the compare.
* The test bit, when set to one, holds the pulse waveform output at 0xfff
* regardless of the pulse width setting.
*
*
* - Noise:
* The noise output is taken from intermediate bits of a 23-bit shift register
* which is clocked by bit 19 of the accumulator.
* The shift is delayed 2 cycles after bit 19 is set high.
*
* Operation: Calculate EOR result, shift register, set bit 0 = result.
*
*                    reset  +--------------------------------------------+
*                      |    |                                            |
*               test--OR-->EOR<--+                                       |
*                      |         |                                       |
*                      2 2 2 1 1 1 1 1 1 1 1 1 1                         |
*     Register bits:   2 1 0 9 8 7 6 5 4 3 2 1 0 9 8 7 6 5 4 3 2 1 0 <---+
*                          |   |       |     |   |       |     |   |
*     Waveform bits:       1   1       9     8   7       6     5   4
*                          1   0
*
* The low 4 waveform bits are zero (grounded).
*/

// Waveform generator templated for 6581 or 8580
template <bool is6581>
class WaveformGenerator final
{
private:
	const VoiceTables*	tables = nullptr;

	// What the current waveform needs of them
	const int16_t*	wave = nullptr;
	const int16_t*	pulldown = nullptr;
	const int*		waveLevels = nullptr;
	int				lowLevel = 0;

	// PWout = (PWn/40.95)%
	unsigned int pw = 0;

	unsigned int shift_register = 0;

	/// Shift register is latched when transitioning to shift phase 1.
	unsigned int shift_latch;

	/// Shifts the register still has to do. Only the noise needs it up to date, so it's never
	/// behind with that waveform or with the test bit
	unsigned int pendingShifts = 0;

	/// Emulation of pipeline causing bit 19 to clock the shift register.
	int shift_pipeline = 0;

	unsigned int ring_msb_mask = 0;
	unsigned int no_noise = 0;
	unsigned int noise_output = 0;
	unsigned int no_noise_or_noise_output = 0;
	unsigned int no_pulse = 0;
	unsigned int pulse_output = 0;

	/// The control register right-shifted 4 bits; used for output function table lookup.
	unsigned int waveform = 0;

	unsigned int waveform_output = 0;

	/// Current accumulator value.
	unsigned int accumulator = 0x555555;		// Accumulator's even bits are high on powerup
	bool sawPulseUltra = false;					// 6581 chips whose saw+pulse skips the top-bit pulldown
	bool msb_pulldown = false;					// Current waveform drives the accumulator top bit low

	// Fout = (Fn*Fclk/16777216)Hz
	unsigned int freq = 0;

	/// 8580 tri/saw pipeline
	unsigned int tri_saw_pipeline = 0x555;

	/// The OSC3 value
	unsigned int osc3 = 0;

	/// Remaining time to fully reset shift register.
	unsigned int shift_register_reset = 0;

	// The wave signal TTL when no waveform is selected.
	unsigned int floating_output_ttl = 0;

	/*
	* 6581 charge-leakage model (see the comment block in writeCONTROL_REG() for the full story).
	*
	* leakageRate is a speed multiplier applied to the four charge-leakage timings modeled in this
	* class: effective_time = reference_time / leakageRate. It only affects the 6581; the 8580 keeps
	* its own fixed constants. Recomputed into the plain-integer members below by setLeakageRate() so
	* the per-cycle hot paths never divide.
	*/
	double leakageRate = 1.0;

	// Reference leakage timings at leakageRate == 1.0 (R4-class / warm chip), in cycles.
	static constexpr double	LEAKAGE_TTL_6581     = 1000000.0;	// ~1s    hold before floating DAC output decays
	static constexpr double	LEAKAGE_RESET_6581   = 2150000.0;	// ~2.15s test-bit hold before shift register resets
	static constexpr double	LEAKAGE_FADE_6581    = 38000.0;		// re-arm interval between floating DAC decay steps
	static constexpr double	LEAKAGE_SR_FADE_6581 = 241000.0;	// re-arm interval between shift-register bit-fade steps
																//   (8580 314300 * R4/8580 SR ratio 2.15/2.8 ~= 0.77)

	// Effective (rate-scaled) leakage timings. 6581 only; recomputed by setLeakageRate().
	unsigned int leakage_ttl     = (unsigned int)LEAKAGE_TTL_6581;
	unsigned int leakage_reset   = (unsigned int)LEAKAGE_RESET_6581;
	unsigned int leakage_fade    = (unsigned int)LEAKAGE_FADE_6581;
	unsigned int leakage_sr_fade = (unsigned int)LEAKAGE_SR_FADE_6581;

	/// The control register bits. Gate is handled by EnvelopeGenerator.
	//@{
	bool test = false;
	bool sync = false;
	//@}

	/// Test bit is latched at phi2 for the noise XOR.
	bool test_or_reset;

	/// Tell whether the accumulator MSB was set high on this cycle.
	bool msb_rising = false;

	static constexpr unsigned int	shift_mask =
		~(
			( 1u << 2 ) |  // Bit 20
			( 1u << 4 ) |  // Bit 18
			( 1u << 8 ) |  // Bit 14
			( 1u << 11 ) |  // Bit 11
			( 1u << 13 ) |  // Bit  9
			( 1u << 17 ) |  // Bit  5
			( 1u << 20 ) |  // Bit  2
			( 1u << 22 )    // Bit  0
		);

	/*
	* Perform the actual shifting, moving the latched value into following bits.
	* The XORing for bit0 is done in this cycle using the test bit latched during
	* the previous phi2 cycle.
	*/
	sidinline void shift_phase2 ( const unsigned int waveform_old, const unsigned int waveform_new ) noexcept
	{
		auto do_writeback = [ = ] () -> bool
		{
			// no writeback without combined waveforms (fixes SID/noisewriteback/noise_writeback_test2-{old,new})
			if ( waveform_old <= 8 )
				return false;

			if ( waveform_new < 8 )
				return false;

			if ( ( waveform_new == 8 )
				 // breaks noise_writeback_check_F_to_8_old
				 // but fixes simple and scan
				 && ( waveform_old != 0xf ) )
			{
				// fixes
				// noise_writeback_check_9_to_8_old
				// noise_writeback_check_A_to_8_old
				// noise_writeback_check_B_to_8_old
				// noise_writeback_check_D_to_8_old
				// noise_writeback_check_E_to_8_old
				// noise_writeback_check_F_to_8_old
				// noise_writeback_check_9_to_8_new
				// noise_writeback_check_A_to_8_new
				// noise_writeback_check_D_to_8_new
				// noise_writeback_check_E_to_8_new
				// noise_writeback_test1-{old,new}
				return false;
			}

			// What's happening here?
			if constexpr ( is6581 )
			{
				if (	( ( ( waveform_old & 0x3 ) == 0x1 ) && ( ( waveform_new & 0x3 ) == 0x2 ) )
					 || ( ( ( waveform_old & 0x3 ) == 0x2 ) && ( ( waveform_new & 0x3 ) == 0x1 ) ) )
				{
					// fixes
					// noise_writeback_check_9_to_A_old
					// noise_writeback_check_9_to_E_old
					// noise_writeback_check_A_to_9_old
					// noise_writeback_check_A_to_D_old
					// noise_writeback_check_D_to_A_old
					// noise_writeback_check_E_to_9_old
					return false;
				}
			}

			if ( waveform_old == 0xc )
			{
				// fixes
				// noise_writeback_check_C_to_A_new
				return false;
			}

			if ( waveform_new == 0xc )
			{
				// fixes
				// noise_writeback_check_9_to_C_old
				// noise_writeback_check_A_to_C_old
				return false;
			}

			// ok do the writeback
			return true;
		};

		// if noise is combined with another waveform the output drives the SR bits
		if ( do_writeback () )
			shift_latch = ( shift_register & shift_mask ) | get_noise_writeback ( waveform_output );

		// bit0 = (bit22 | test | reset) ^ bit17 = 1 ^ bit17 = ~bit17
		const unsigned int bit22 = ( ( test_or_reset ? 1 : 0 ) | shift_latch ) << 22;
		const unsigned int bit0 = ( bit22 ^ ( shift_latch << 17 ) ) & ( 1 << 22 );

		shift_register = ( shift_latch >> 1 ) | bit0;
		set_noise_output ();
	}
	//-----------------------------------------------------------------------------

	sidinline void write_shift_register () noexcept
	{
		if ( waveform > 0x8 ) [[ unlikely ]]
		{
			#if 0
			// FIXME this breaks SID/wf12nsr/wf12nsr
			if ( waveform == 0xc )
				// fixes
				// noise_writeback_check_8_to_C_old
				// noise_writeback_check_9_to_C_old
				// noise_writeback_check_A_to_C_old
				// noise_writeback_check_C_to_C_old
				return;
			#endif

			// Write changes to the shift register output caused by combined waveforms
			// back into the shift register.
			if ( shift_pipeline != 1 && ! test ) [[ likely ]]
			{
				// the output pulls down the SR bits
				shift_register = shift_register & ( shift_mask | get_noise_writeback ( waveform_output ) );
				noise_output &= waveform_output;
			}
			else
			{
				// shift phase 1: the output drives the SR bits
				noise_output = waveform_output;
			}

			set_no_noise_or_noise_output ();
		}
	}

	sidinline void set_noise_output () noexcept
	{
		noise_output =
			( ( shift_register & ( 1u << 2 ) ) << 9 ) |  // Bit 20 -> bit 11
			( ( shift_register & ( 1u << 4 ) ) << 6 ) |  // Bit 18 -> bit 10
			( ( shift_register & ( 1u << 8 ) ) << 1 ) |  // Bit 14 -> bit  9
			( ( shift_register & ( 1u << 11 ) ) >> 3 ) |  // Bit 11 -> bit  8
			( ( shift_register & ( 1u << 13 ) ) >> 6 ) |  // Bit  9 -> bit  7
			( ( shift_register & ( 1u << 17 ) ) >> 11 ) |  // Bit  5 -> bit  6
			( ( shift_register & ( 1u << 20 ) ) >> 15 ) |  // Bit  2 -> bit  5
			( ( shift_register & ( 1u << 22 ) ) >> 18 );   // Bit  0 -> bit  4

		set_no_noise_or_noise_output ();
	}

	sidinline void set_no_noise_or_noise_output () noexcept
	{
		no_noise_or_noise_output = no_noise | noise_output;
	}

	// The pulse level is defined as (accumulator >> 12) >= pw ? 0xfff : 0x000
	[[ nodiscard ]] sidinline unsigned int pulseAt ( const unsigned int acc ) const noexcept	{	return -( ( acc >> 12 ) >= pw ) & 0xfff;	}

	// The noise is triggered every time accumulator bit 19 rises
	static constexpr auto	noisePeriod = 1u << 20;

	[[ nodiscard ]] sidinline bool isNoiseTriggered ( const unsigned cycles ) const noexcept
	{
		const auto	position = accumulator + noisePeriod / 2;

		return position / noisePeriod != ( position + freq * cycles ) / noisePeriod;
	}

	/**
	* Clock the noise for several cycles, few enough for it to happen once at most. Not for
	* the test bit, and not for noise that writes back into the register.
	*
	* @return for how many of the cycles the output from before still lasts
	*/
	sidinline unsigned clockShiftRegister ( const unsigned cycles ) noexcept
	{
		auto	shiftCycle = unsigned ( shift_pipeline );

		if ( ! shiftCycle ) [[ likely ]]
		{
			if ( ! isNoiseTriggered ( cycles ) ) [[ likely ]]
				return cycles;

			const auto	missing = noisePeriod - ( accumulator + noisePeriod / 2 ) % noisePeriod;
			shiftCycle = ( missing + freq - 1 ) / freq + 2;
		}

		const auto	cyclesLeft = int ( shiftCycle ) - int ( cycles );

		if ( cyclesLeft < 2 && shift_pipeline != 1 )
		{
			// Start shift phase 1
			test_or_reset = false;
			shift_latch = shift_register;	// catchUp () does it again if there's more to come
		}

		shift_pipeline = std::max ( cyclesLeft, 0 );
		if ( shift_pipeline )
			return cycles;

		if ( waveform < 8 )
			++pendingShifts;
		else
			shift_phase2 ( waveform, waveform );

		return shiftCycle - 1;
	}

	sidinline void shiftregBitfade () noexcept
	{
		shift_register |= shift_register >> 1;
		shift_register |= 0x400000;

		// Re-arm interval between shift-register bit-fade steps. Same physical charge-leakage effect
		// as the other three leakage timings; see setLeakageRate(). 6581: leakage_sr_fade is the
		// rate-scaled reference (~241000 at leakageRate 1.0, ~15000-class near rate 10).
		constexpr auto	SHIFT_REGISTER_FADE_8580R5 = 314300u;	// ~2.8s

		if ( shift_register != 0x7fffff )
			shift_register_reset = is6581 ? leakage_sr_fade : SHIFT_REGISTER_FADE_8580R5;
	}

	void selectTables () noexcept
	{
		const auto	pulldownIndex = WaveformCalculator::getPulldownIndex ( waveform );

		wave = WaveformCalculator::getWaveTable ().data () + ( ( waveform & 3 ) << 12 );
		pulldown = pulldownIndex < 0 ? nullptr : tables->pulldown->data () + ( pulldownIndex << 12 );
		waveLevels = tables->waveLevels[ waveform & 7 ].data ();
		lowLevel = tables->lowLevels[ waveform & 7 ];
	}

	void updateMsbPulldown () noexcept
	{
		msb_pulldown = ( waveform & 0x2 ) && ! ( sawPulseUltra && waveform == 0x6 );
	}

public:
	/**
	* The current waveform goes on with the new tables
	*/
	void setTables ( const VoiceTables& newTables ) noexcept
	{
		tables = &newTables;
		selectTables ();
	}

	void setSawPulseUltra ( bool enabled ) noexcept						{	sawPulseUltra = enabled;	updateMsbPulldown ();	}

	/**
	* Set the 6581 charge-leakage rate.
	*
	* Speed multiplier for the four charge-leakage timings modeled in this class (floating DAC hold
	* TTL, floating DAC fade re-arm, shift-register reset, and shift-register bit-fade re-arm).
	* Effective time = reference_time / rate.
	*   rate == 1.0  -> R4-class / warm chip (the default; leaks ~10x slower than the old R3 model)
	*   rate ~= 10.0 -> R3-class / warm chip (reproduces the old fixed 6581R3 behavior within tolerance)
	*   rate  < 1.0  -> colder chip (leaks even slower)
	* No-op for the 8580, which keeps its own fixed constants. Safe to change at runtime without reset.
	*/
	void setLeakageRate ( double rate ) noexcept
	{
		if constexpr ( is6581 )
		{
			// Clamp to a sane range.
			rate = std::clamp ( rate, 0.1, 20.0 );

			leakageRate = rate;

			// Recompute the effective timings once here so the per-cycle hot paths only ever
			// touch plain integer members (no division). Worst case (rate 0.1) is ~21.5M cycles,
			// which fits comfortably in an unsigned int.
			leakage_ttl     = (unsigned int)( LEAKAGE_TTL_6581     / rate );
			leakage_reset   = (unsigned int)( LEAKAGE_RESET_6581   / rate );
			leakage_fade    = (unsigned int)( LEAKAGE_FADE_6581    / rate );
			leakage_sr_fade = (unsigned int)( LEAKAGE_SR_FADE_6581 / rate );
		}
	}

	/**
	* SID clocking.
	*/
	sidinline void clock () noexcept
	{
		if ( test ) [[ unlikely ]]
		{
			if ( shift_register_reset && ( --shift_register_reset == 0 ) ) [[ unlikely ]]
			{
				shiftregBitfade ();
				shift_latch = shift_register;

				// New noise waveform output.
				set_noise_output ();
			}

			// Latch the test bit value for shift phase 2.
			test_or_reset = true;

			// The test bit sets pulse high.
			pulse_output = 0xfff;
		}
		else
		{
			// Calculate new accumulator value;
			const auto	accumulator_old = accumulator;
			accumulator = ( accumulator + freq ) & 0xffffff;

			// Check which bit have changed from low to high
			const auto	accumulator_bits_set = ~accumulator_old & accumulator;

			// Check whether the MSB is set high. This is used for synchronization.
			msb_rising = accumulator_bits_set & 0x800000;

			// Shift noise register once for each time accumulator bit 19 is set high.
			// The shift is delayed 2 cycles.
			if ( accumulator_bits_set & 0x080000 ) [[ unlikely ]]
			{
				// Pipeline: Detect rising bit, shift phase 1, shift phase 2.
				shift_pipeline = 2;
			}
			else if ( shift_pipeline != 0 )
			{
				switch ( --shift_pipeline )
				{
					case 0:
						shift_phase2 ( waveform, waveform );
						break;

					case 1:
						// Start shift phase 1
						test_or_reset = false;
						shift_latch = shift_register;
						break;
				}
			}
		}
	}

	/**
	* Synchronize oscillators.
	* This must be done after all the oscillators have been clock()'ed,
	* so that they are in the same state.
	*
	* @param syncDest The oscillator that will be synced
	* @param syncSource The sync source oscillator
	*/
	sidinline void synchronize ( WaveformGenerator& syncDest, WaveformGenerator& syncSource ) const noexcept
	{
		// A special case occurs when a sync source is synced itself on the same
		// cycle as when its MSB is set high. In this case the destination will
		// not be synced. This has been verified by sampling OSC3.
		if ( msb_rising && syncDest.sync && ! ( sync && syncSource.msb_rising ) ) [[ unlikely ]]
			syncDest.accumulator = 0;
	}

	/**
	* Write FREQ LO register.
	*
	* @param freq_lo low 8 bits of frequency
	*/
	void writeFREQ_LO ( uint8_t freq_lo ) noexcept { freq = ( freq & 0xff00 ) | ( freq_lo & 0xff ); }

	/**
	* Write FREQ HI register.
	*
	* @param freq_hi high 8 bits of frequency
	*/
	void writeFREQ_HI ( uint8_t freq_hi ) noexcept { freq = ( freq_hi << 8 & 0xff00 ) | ( freq & 0xff ); }

	/**
	* Write PW LO register.
	*
	* @param pw_lo low 8 bits of pulse width
	*/
	void writePW_LO ( uint8_t pw_lo ) noexcept { pw = ( pw & 0xf00 ) | ( pw_lo & 0x0ff ); }

	/**
	* Write PW HI register.
	*
	* @param pw_hi high 8 bits of pulse width
	*/
	void writePW_HI ( uint8_t pw_hi ) noexcept { pw = ( pw_hi << 8 & 0xf00 ) | ( pw & 0x0ff ); }

	/**
	* Write CONTROL REGISTER register.
	*
	* @param control control register value
	*/
	void writeCONTROL_REG ( uint8_t control ) noexcept
	{
		catchUp ();

		const auto	waveform_prev = waveform;
		const auto	test_prev = test;

		waveform = ( control >> 4 ) & 0x0f;
		test = ( control & 0x08 ) != 0;
		sync = ( control & 0x02 ) != 0;

		// Substitution of accumulator MSB when sawtooth = 0, ring_mod = 1.
		ring_msb_mask = ( ( ~control >> 5 ) & ( control >> 2 ) & 0x1 ) << 23;

		if ( waveform != waveform_prev ) [[ unlikely ]]
		{
			selectTables ();
			updateMsbPulldown ();

			// no_noise and no_pulse are used in set_waveform_output() as bitmasks to
			// only let the noise or pulse influence the output when the noise or pulse
			// waveforms are selected.
			no_noise = ( waveform & 0x8 ) != 0 ? 0x000 : 0xfff;
			set_no_noise_or_noise_output ();
			no_pulse = ( waveform & 0x4 ) != 0 ? 0x000 : 0xfff;

			/**
			* Number of cycles after which the waveform output fades to 0 when setting the waveform register to 0.
			*
			* This is one of four timings that all model the same physical effect: charge slowly leaking away
			* on the 6581. The other three are the shift-register reset time (test-bit handling further down in
			* this function), the floating-DAC fade re-arm interval (in output()), and the shift-register
			* bit-fade re-arm interval (in shiftregBitfade()). All four were originally hardcoded to values
			* measured on warm 6581R3 chips.
			*
			* As the existing maintainer note put it, these times "vary wildly with temperature and may differ
			* from chip to chip". 6581R4-class chips in particular leak roughly 10x slower than R3 (close to the
			* 8580 values). To capture that spread the four 6581 timings are now driven by a single runtime
			* multiplier (see setLeakageRate()) instead of fixed constants: the reference values are the slow
			* R4/warm-chip timings at leakageRate == 1.0 (the new default), while a higher rate (~10) reproduces
			* the old fast R3 behavior and a lower rate models an even colder/slower chip. The 8580 is unaffected
			* and keeps its own fixed constants.
			*
			* Values measured on warm chips (6581R3/R4 and 8580R5) checking OSC3.
			*
			* See [VICE Bug #290](http://sourceforge.net/p/vice-emu/bugs/290/)
			* and [VICE Bug #1128](http://sourceforge.net/p/vice-emu/bugs/1128/)
			*/
			constexpr auto	FLOATING_OUTPUT_TTL_8580R5 = 800000u;	// ~1s

			// Change to floating DAC input.
			// Reset fading time for floating DAC input.
			// 6581: leakage_ttl is the rate-scaled reference (~1s at leakageRate 1.0, ~95ms near rate 10).
			if ( waveform == 0 )
				floating_output_ttl = is6581 ? leakage_ttl : FLOATING_OUTPUT_TTL_8580R5;
		}

		if ( test != test_prev ) [[ unlikely ]]
		{
			if ( test ) [[ unlikely ]]
			{
				// Reset accumulator.
				accumulator = 0;

				// Flush shift pipeline.
				shift_pipeline = 0;

				// Latch the shift register value.
				shift_latch = shift_register;

				/**
				* Number of cycles after which the shift register is reset when the test bit is set.
				*
				* Same physical charge-leakage effect as the floating-DAC TTL above; see that comment and
				* setLeakageRate(). The 6581 reference (leakage_reset, ~2.15s at leakageRate 1.0) is the slow
				* R4-class value; ~10x rate reproduces the old ~210ms R3 timing.
				* Values measured on warm chips (6581R3/R4 and 8580R5) checking OSC3.
				*/
				constexpr auto	SHIFT_REGISTER_RESET_8580R5 = 986000u;	// ~2.8s

				// Set reset time for shift register.
				shift_register_reset = is6581 ? leakage_reset : SHIFT_REGISTER_RESET_8580R5;
			}
			else
			{
				// When the test bit is falling, the second phase of the shift is
				// completed by enabling SRAM write.
				shift_phase2 ( waveform_prev, waveform );
			}
		}
	}

	/**
	* SID reset.
	*/
	void reset () noexcept
	{
		// accumulator is not changed on reset
		freq = 0;
		pw = 0;

		msb_rising = false;
		msb_pulldown = false;

		waveform = 0;
		osc3 = 0;

		test = false;
		sync = false;

		wave = nullptr;
		pulldown = nullptr;

		ring_msb_mask = 0;
		no_noise = 0xfff;
		no_pulse = 0xfff;
		pulse_output = 0xfff;

		shift_register_reset = 0;
		shift_register = 0x7fffff;
		// when reset is released the shift register is clocked once
		// so the lower bit is zeroed out
		// bit0 = (bit22 | test) ^ bit17 = 1 ^ 1 = 0
		test_or_reset = true;
		shift_latch = shift_register;
		shift_phase2 ( 0, 0 );

		shift_pipeline = 0;
		pendingShifts = 0;

		waveform_output = 0;
		floating_output_ttl = 0;
	}

	/**
	* 12-bit waveform output.
	*
	* @param ringAccumulator accumulator of the oscillator ring-modulating the current one
	* @return the waveform generator digital output
	*/
	[[ nodiscard ]] sidinline unsigned int output ( const unsigned int ringAccumulator ) noexcept
	{
		// Set output value.
		if ( waveform ) [[ likely ]]
		{
			const auto	ix = ( accumulator ^ ( ~ringAccumulator & ring_msb_mask ) ) >> 12;

			// The bit masks no_pulse and no_noise are used to achieve branch-free
			// calculation of the output value.
			waveform_output = wave[ ix ] & ( no_pulse | pulse_output ) & no_noise_or_noise_output;
			if ( pulldown )
				waveform_output = pulldown[ waveform_output ];

			if constexpr ( is6581 )
			{
				osc3 = waveform_output;

				// In the 6581 the top bit of the accumulator may be driven low by combined waveforms
				// when the sawtooth is selected
				if ( msb_pulldown && ( ( waveform_output & 0x800 ) == 0 ) )
				{
					msb_rising = false;
					accumulator &= 0x7fffff;
				}
			}
			else
			{
				// Triangle/Sawtooth output is delayed half cycle on 8580
				// This will appear as a one cycle delay on OSC3 as it is latched in the first phase of the clock
				if ( waveform & 3 )
				{
					osc3 = tri_saw_pipeline & ( no_pulse | pulse_output ) & no_noise_or_noise_output;
					if ( pulldown )
						osc3 = pulldown[ osc3 ];

					tri_saw_pipeline = wave[ ix ];
				}
				else
				{
					osc3 = waveform_output;
				}
			}

			write_shift_register ();
		}
		else
		{
			// Age floating DAC input.
			if ( floating_output_ttl && ( --floating_output_ttl == 0 ) ) [[ unlikely ]]
			{
				// Re-arm interval between decay steps. Same charge-leakage effect as the floating-DAC
				// hold TTL and shift-register reset; see setLeakageRate(). 6581: leakage_fade is the
				// rate-scaled reference (~38000 at leakageRate 1.0, ~1400-class near rate 10).
				constexpr auto	FLOATING_OUTPUT_FADE_8580R5 = 50000u;

				waveform_output &= waveform_output >> 1;
				osc3 = waveform_output;
				if ( waveform_output )
					floating_output_ttl = is6581 ? leakage_fade : FLOATING_OUTPUT_FADE_8580R5;
			}
		}

		// The result of the pulse width compare is delayed one cycle.
		// Push next pulse level into pulse level pipeline.
		pulse_output = pulseAt ( accumulator );

		return waveform_output;
	}

	/**
	* The accumulator as another voice sees it, it moves by the same step every cycle
	*/
	struct Phase final
	{
		unsigned int	accumulator;
		unsigned int	step;

		sidinline void clock ( const unsigned cycles ) noexcept	{	accumulator = ( accumulator + step * cycles ) & 0xffffff;	}
	};

	[[ nodiscard ]] sidinline Phase getPhase () const noexcept	{	return { accumulator, test ? 0 : freq };	}

	/**
	* Does the output depend on another oscillator? Only the triangle does
	*/
	[[ nodiscard ]] sidinline bool isRingModulated () const noexcept	{	return ring_msb_mask && ( waveform & 1 );	}

	/**
	* Can the output change the accumulator? Then it doesn't move by the same step anymore
	*/
	[[ nodiscard ]] sidinline bool isPullingDown () const noexcept
	{
		// A plain sawtooth can't pull a top bit down that isn't low already
		return is6581 && msb_pulldown && ( pulldown || waveform > 8 );
	}

	/**
	* Clock several cycles one by one, whatever happens in them
	*/
	sidnoinline void clockSingly ( const unsigned cycles, Phase ring, unsigned int* const levels ) noexcept
	{
		catchUp ();

		for ( auto i = 0u; i < cycles; ++i )
		{
			clock ();
			ring.clock ( 1 );
			levels[ i ] = output ( ring.accumulator );
		}
	}

	/**
	* Clock several cycles, few enough for the noise to be clocked once at most.
	*
	* @param cycles how many, up to 8
	* @param ring the oscillator that ring modulates this one, as it was before these cycles
	* @param isAudible false = nobody needs the output, only the state it leaves behind
	* @param play gets every output level and the number of cycles it lasts
	*/
	template <typename Fn>
	sidinline void clock ( const unsigned cycles, Phase ring, const bool isAudible, Fn&& play ) noexcept
	{
		const auto	isFading = ! waveform && floating_output_ttl && floating_output_ttl <= cycles;

		// Only after a sync in the very cycle of the last trigger
		const auto	isTriggeredTwice = shift_pipeline && isNoiseTriggered ( cycles );

		// With the top bit low all the way there's nothing to pull down
		const auto	isPulled = isPullingDown () && ( ( accumulator | ( accumulator + freq * cycles ) ) & 0x800000 );

		const auto	dac = tables->oscDac.data ();

		if ( test || waveform > 8 || isPulled || isFading || isTriggeredTwice ) [[ unlikely ]]
		{
			unsigned int	levels[ 8 ];
			clockSingly ( cycles, ring, levels );

			for ( auto i = 0u; i < cycles; ++i )
				play ( dac[ levels[ i ] ], 1u );
			return;
		}

		const auto	oldNoise = noise_output;
		const auto	noiseCycles = clockShiftRegister ( cycles );

		// The first cycle takes what the pipelines hold, the second to last one fills them for the last
		const auto	start = accumulator;
		const auto	previous = ( start + freq * ( cycles - 1 ) ) & 0xffffff;
		const auto	firstPulse = no_pulse | pulse_output;

		accumulator = ( previous + freq ) & 0xffffff;
		msb_rising = ~previous & accumulator & 0x800000;
		pulse_output = pulseAt ( accumulator );

		switch ( waveform )
		{
			case 0:
				play ( dac[ waveform_output ], cycles );

				if ( floating_output_ttl )
					floating_output_ttl -= cycles;
				return;

			case 4:
			{
				const auto	second = ( start + freq ) & 0xffffff;
				const auto	lastPulse = cycles > 1 ? pulseAt ( previous ) : firstPulse;

				if ( firstPulse == lastPulse && pulseAt ( second ) == lastPulse && second <= previous ) [[ likely ]]
				{
					// No edge in between, or a lone cycle
					play ( dac[ lastPulse ], cycles );
				}
				else
				{
					play ( dac[ firstPulse ], 1u );

					auto	acc = start;
					for ( auto i = 1u; i < cycles; ++i )
					{
						acc = ( acc + freq ) & 0xffffff;
						play ( dac[ pulseAt ( acc ) ], 1u );
					}
				}

				waveform_output = osc3 = lastPulse;
				return;
			}

			case 8:
				play ( dac[ oldNoise ], noiseCycles );

				if ( noiseCycles < cycles )
					play ( dac[ noise_output ], cycles - noiseCycles );

				waveform_output = osc3 = noise_output;
				return;

			default:
				break;
		}

		// Triangle and sawtooth, alone or combined with a pulse
		const auto	table = wave;
		const auto	pull = pulldown;
		const auto	step = freq;
		const auto	ringMask = ring_msb_mask;

		auto waveAt = [ table, ringMask ] ( const unsigned int acc, const unsigned int ringAcc ) sidinline_lambda
		{
			return (unsigned int)table[ ( acc ^ ( ~ringAcc & ringMask ) ) >> 12 ];
		};

		auto pulled = [ pull ] ( const unsigned int value ) sidinline_lambda	{	return pull ? (unsigned int)pull[ value ] : value;	};

		if ( isAudible ) [[ likely ]]
		{
			const auto	levels = waveLevels;

			auto	acc = start;
			auto	modulator = ring;
			auto	pulse = firstPulse;

			for ( auto i = 0u; i < cycles; ++i )
			{
				acc = ( acc + step ) & 0xffffff;
				modulator.clock ( 1 );

				play ( pulse ? levels[ ( acc ^ ( ~modulator.accumulator & ringMask ) ) >> 12 ] : lowLevel, 1u );
				pulse = no_pulse | pulseAt ( acc );
			}
		}

		// What the last cycle leaves behind
		auto	lastPulse = firstPulse;
		auto	lastTriSaw = tri_saw_pipeline;

		if ( cycles > 1 )
		{
			ring.clock ( cycles - 1 );

			lastPulse = no_pulse | pulseAt ( previous );
			lastTriSaw = waveAt ( previous, ring.accumulator );
		}
		ring.clock ( 1 );

		const auto	triSaw = waveAt ( accumulator, ring.accumulator );
		waveform_output = pulled ( triSaw & lastPulse );

		if constexpr ( is6581 )
		{
			osc3 = waveform_output;
		}
		else
		{
			osc3 = pulled ( lastTriSaw & lastPulse );
			tri_saw_pipeline = triSaw;
		}
	}

	// The block functions work in steps of that many cycles
	static constexpr auto	stepCycles = 8u;

	/**
	* For how many cycles does the output have no effect on what comes next? Zero = clock () has to deal with it
	*/
	[[ nodiscard ]] sidinline unsigned regularCycles () const noexcept
	{
		// The cycle in which something fades doesn't count
		auto	cycles = waveform || ! floating_output_ttl ? ~0u : floating_output_ttl - 1;

		if ( isStopped () ) [[ unlikely ]]
		{
			if ( ! isHeld () )
				return 0;

			if ( test && shift_register_reset )
				cycles = std::min ( cycles, shift_register_reset - 1 );
		}
		else if ( waveform > 8 && ! isNoiseDead () ) [[ unlikely ]]
		{
			return 0;
		}

		return cycles;
	}

	/**
	* Clock a block of regular cycles.
	*
	* @param steps how many times stepCycles, at least one
	* @param ring the oscillator that ring modulates this one, as it was before
	* @param isAudible false = nobody needs the levels, only the state
	* @param sums gets the sum of the levels in each step
	*/
	void clockSteps ( const unsigned steps, const Phase ring, const bool isAudible, int* const sums ) noexcept
	{
		const auto	cycles = steps * stepCycles;

		if ( isStopped () ) [[ unlikely ]]
		{
			std::fill_n ( sums, steps, tables->oscDac[ waveform_output ] * int ( stepCycles ) );

			if ( ! waveform && floating_output_ttl )
				floating_output_ttl -= cycles;

			if ( test && shift_register_reset )
				shift_register_reset -= cycles;
			return;
		}

		const auto	start = accumulator;
		const auto	previous = ( start + freq * ( cycles - 1 ) ) & 0xffffff;

		if ( waveform < 8 ) [[ likely ]]
			countShifts ( cycles );
		else if ( waveform == 8 )
			playNoise ( cycles, sums );
		else
			clockNoise ( cycles, [] ( unsigned ) {} );

		if ( waveform > 8 ) [[ unlikely ]]
		{
			skipDeadNoise ( cycles );
			std::fill_n ( sums, steps, tables->oscDac[ 0 ] * int ( stepCycles ) );
			return;
		}

		if ( isPullingDown () )
		{
			playPullingDown ( steps, sums );
			return;
		}

		accumulator = ( previous + freq ) & 0xffffff;
		msb_rising = ~previous & accumulator & 0x800000;

		const auto	firstPulse = no_pulse | pulse_output;
		const auto	lastPulse = no_pulse | pulseAt ( previous );
		pulse_output = pulseAt ( accumulator );

		switch ( waveform )
		{
			case 0:
				std::fill_n ( sums, steps, tables->oscDac[ waveform_output ] * int ( stepCycles ) );

				if ( floating_output_ttl )
					floating_output_ttl -= cycles;
				return;

			case 4:
				if ( isAudible )
					playPulse ( start, firstPulse, steps, sums );

				waveform_output = osc3 = lastPulse;
				return;

			case 8:
				waveform_output = osc3 = noise_output;
				return;

			default:
				break;
		}

		if ( isAudible )
		{
			if ( ring_msb_mask )
				playRingModulated ( start, ring, firstPulse, steps, sums );
			else if ( no_pulse )
				playWave ( start, steps, sums );
			else
				playWaveAndPulse ( start, firstPulse, steps, sums );
		}

		// What the last cycle leaves behind
		auto waveAt = [ this, &ring ] ( const unsigned int acc, const unsigned int cycle )
		{
			return (unsigned int)wave[ ( acc ^ ( ~( ring.accumulator + ring.step * cycle ) & ring_msb_mask ) ) >> 12 ];
		};

		auto pulled = [ this ] ( const unsigned int value )	{	return pulldown ? (unsigned int)pulldown[ value ] : value;	};

		const auto	triSaw = waveAt ( accumulator, cycles );
		waveform_output = pulled ( triSaw & lastPulse );

		if constexpr ( is6581 )
		{
			osc3 = waveform_output;
		}
		else
		{
			osc3 = pulled ( waveAt ( previous, cycles - 1 ) & lastPulse );
			tri_saw_pipeline = triSaw;
		}
	}

private:
	/**
	* The test bit stops the oscillator, and so does a frequency of zero. That's a special case
	* only for the noise that writes back into its register
	*/
	[[ nodiscard ]] sidinline bool isStopped () const noexcept	{	return test || ( waveform > 8 && ! freq );	}

	/**
	* Would another cycle leave everything as it is? Takes a cycle or two after the oscillator stopped
	*/
	[[ nodiscard ]] bool isHeld () const noexcept
	{
		// What's still on its way, with the pulse being the one for the first cycle after the test bit
		if ( ( test ? ! test_or_reset : shift_pipeline || msb_rising ) || pulse_output != pulseAt ( accumulator ) || isRingModulated () )
			return false;

		if ( ! waveform )
			return true;

		const auto	triSaw = (unsigned int)wave[ accumulator >> 12 ];
		const auto	digital = triSaw & ( test ? 0xfff : no_pulse | pulse_output ) & no_noise_or_noise_output;
		const auto	output = pulldown ? (unsigned int)pulldown[ digital ] : digital;

		if ( waveform_output != output || osc3 != output || ( ! is6581 && ( waveform & 3 ) && tri_saw_pipeline != triSaw ) || ( msb_pulldown && ( accumulator & 0x800000 ) ) )
			return false;

		// Nothing left for the output to pull out of the noise register
		return waveform <= 8 || ( test ? noise_output == output : ! ( noise_output & ~output ) && ! ( shift_register & ~( shift_mask | get_noise_writeback ( output ) ) ) );
	}

	/**
	* The other waveforms pull all bits out of the noise register sooner or later. The output is zero from
	* then on, and with it everything that goes back into the register
	*/
	[[ nodiscard ]] bool isNoiseDead () const noexcept
	{
		return	! isRingModulated () && ! shift_register && ! shift_latch && ! noise_output && ! waveform_output && ! osc3 && ! ( pulldown && pulldown[ 0 ] )
			&&	! ( is6581 && msb_pulldown && ( accumulator & 0x800000 ) );
	}

	void skipDeadNoise ( const unsigned cycles ) noexcept
	{
		const auto	previous = accumulator + freq * ( cycles - 1 );

		// A zero pulls the top bit of the oscillator down in every cycle
		const auto	mask = is6581 && msb_pulldown ? 0x7fffffu : 0xffffffu;

		accumulator = ( previous + freq ) & mask;
		msb_rising = ~previous & accumulator & 0x800000;
		pulse_output = pulseAt ( accumulator );

		if constexpr ( ! is6581 )
			if ( waveform & 3 )
				tri_saw_pipeline = wave[ accumulator >> 12 ];
	}

	/*
	* In the play functions the 24 bits of an oscillator sit at the top of 32, so it wraps by itself
	*/
	static constexpr auto	wrapShift = 8;
	static constexpr auto	indexShift = 12 + wrapShift;

	void playWave ( const unsigned int start, const unsigned steps, int* const sums ) const noexcept
	{
		const auto	levels = waveLevels;
		const auto	step = uint32_t ( freq ) << wrapShift;

		auto	acc = uint32_t ( start ) << wrapShift;

		for ( auto s = 0u; s < steps; ++s )
		{
			// Independent of each other, so the CPU can do them side by side
			auto levelAfter = [ = ] ( const uint32_t cycles ) sidinline_lambda	{	return levels[ ( acc + step * cycles ) >> indexShift ];	};

			sums[ s ] = ( ( levelAfter ( 1 ) + levelAfter ( 2 ) ) + ( levelAfter ( 3 ) + levelAfter ( 4 ) ) )
					  + ( ( levelAfter ( 5 ) + levelAfter ( 6 ) ) + ( levelAfter ( 7 ) + levelAfter ( 8 ) ) );

			acc += step * stepCycles;
		}
	}

	/**
	* Adds up levels that last for a while
	*/
	class StepSums final
	{
	public:
		explicit StepSums ( int* const _sums ) noexcept : sums ( _sums ) {}

		sidinline void add ( const int level, unsigned cycles ) noexcept
		{
			if ( filled )
			{
				const auto	part = std::min ( cycles, stepCycles - filled );

				sum += level * int ( part );
				filled += part;
				cycles -= part;

				if ( filled < stepCycles )
					return;

				*sums++ = sum;
			}

			const auto	whole = cycles / stepCycles;
			sums = std::fill_n ( sums, whole, level * int ( stepCycles ) );

			filled = cycles % stepCycles;
			sum = level * int ( filled );
		}

	private:
		int*		sums;
		int			sum = 0;
		unsigned	filled = 0;		// cycles of the unfinished step
	};

	void playPulse ( const unsigned int start, const unsigned int firstPulse, const unsigned steps, int* const sums ) const noexcept
	{
		constexpr auto	wrap = 1u << 24;

		const int	levels[ 2 ] = { tables->oscDac[ 0 ], tables->oscDac[ 0xfff ] };
		const auto	edge = pw << 12;

		StepSums	result ( sums );

		// The first level was decided by the cycle before, maybe with a different pulse width
		result.add ( levels[ firstPulse != 0 ], 1 );

		auto	left = steps * stepCycles - 1;
		auto	acc = ( start + freq ) & ( wrap - 1 );

		while ( left )
		{
			const auto	isHigh = acc >= edge;
			const auto	missing = ( isHigh ? wrap : edge ) - acc;

			// Up to the next edge
			const auto	run = freq * left <= missing ? left : ( missing + freq - 1 ) / freq;

			result.add ( levels[ isHigh ], run );

			acc = ( acc + freq * run ) & ( wrap - 1 );
			left -= run;
		}
	}

	void playWaveAndPulse ( const unsigned int start, const unsigned int firstPulse, const unsigned steps, int* const sums ) const noexcept
	{
		const auto	levels = waveLevels;
		const auto	low = lowLevel;

		const auto	step = uint32_t ( freq ) << wrapShift;
		const auto	edge = uint32_t ( pw ) << indexShift;

		auto	acc = uint32_t ( start ) << wrapShift;
		auto	isHigh = firstPulse != 0;

		for ( auto s = 0u; s < steps; ++s )
		{
			const auto	last = acc + step * ( stepCycles - 1 );
			const auto	hasEdge = last < acc || ( last >= edge ) != isHigh || ( acc >= edge ) != isHigh;

			auto	sum = 0;

			if ( hasEdge ) [[ unlikely ]]
			{
				for ( auto i = 0u; i < stepCycles; ++i )
				{
					acc += step;
					sum += isHigh ? levels[ acc >> indexShift ] : low;
					isHigh = acc >= edge;
				}
			}
			else
			{
				if ( isHigh )
				{
					for ( auto i = 0u; i < stepCycles; ++i )
						sum += levels[ ( acc += step ) >> indexShift ];
				}
				else
				{
					sum = low * int ( stepCycles );
					acc += step * stepCycles;
				}

				isHigh = acc >= edge;
			}

			sums[ s ] = sum;
		}
	}

	/**
	* The combined waveforms with a sawtooth on the 6581. A low top bit in the output clears the one of the oscillator, too
	*/
	void playPullingDown ( const unsigned steps, int* const sums ) noexcept
	{
		constexpr auto	topBit = 0x80000000u;

		const auto	levels = waveLevels;
		const auto	low = lowLevel;

		const auto	step = uint32_t ( freq ) << wrapShift;
		const auto	edge = no_pulse ? 0u : uint32_t ( pw ) << indexShift;

		auto output = [ this ] ( const bool isHigh, const uint32_t acc ) sidinline_lambda	{	return (unsigned int)pulldown[ isHigh ? wave[ acc >> indexShift ] : 0 ];	};

		auto	acc = uint32_t ( accumulator ) << wrapShift;
		auto	isHigh = ( no_pulse | pulse_output ) != 0;

		// The last cycle: the oscillator before it, and before the output changes it
		auto	previous = acc;
		auto	unpulled = acc;

		for ( auto s = 0u; s < steps; ++s )
		{
			const auto	last = acc + step * ( stepCycles - 1 );
			auto		sum = 0;

			if ( last + step < topBit && acc < topBit && ( last >= edge ) == isHigh && ( acc >= edge ) == isHigh ) [[ likely ]]
			{
				// No top bit and no pulse edge
				if ( isHigh )
				{
					for ( auto i = 0u; i < stepCycles; ++i )
						sum += levels[ ( acc += step ) >> indexShift ];
				}
				else
				{
					sum = low * int ( stepCycles );
					acc += step * stepCycles;
				}

				previous = last;
				unpulled = acc;
				isHigh = acc >= edge;
			}
			else
			{
				for ( auto i = 0u; i < stepCycles; ++i )
				{
					previous = acc;
					unpulled = acc += step;

					sum += isHigh ? levels[ acc >> indexShift ] : low;

					if ( ! ( output ( isHigh, acc ) & 0x800 ) )
						acc &= ~topBit;

					isHigh = acc >= edge;
				}
			}

			sums[ s ] = sum;
		}

		waveform_output = osc3 = output ( previous >= edge, unpulled );
		msb_rising = acc & ~previous & topBit;
		accumulator = acc >> wrapShift;
		pulse_output = pulseAt ( accumulator );
	}

	void playRingModulated ( const unsigned int start, const Phase& ring, const unsigned int firstPulse, const unsigned steps, int* const sums ) const noexcept
	{
		const auto	levels = waveLevels;
		const auto	low = lowLevel;

		const auto	step = uint32_t ( freq ) << wrapShift;
		const auto	ringStep = uint32_t ( ring.step ) << wrapShift;
		const auto	edge = no_pulse ? 0u : uint32_t ( pw ) << indexShift;

		auto	acc = uint32_t ( start ) << wrapShift;
		auto	ringAcc = uint32_t ( ring.accumulator ) << wrapShift;
		auto	isHigh = firstPulse != 0;

		for ( auto s = 0u; s < steps; ++s )
		{
			auto	sum = 0;

			for ( auto i = 0u; i < stepCycles; ++i )
			{
				acc += step;
				ringAcc += ringStep;

				sum += isHigh ? levels[ ( acc ^ ( ~ringAcc & 0x80000000u ) ) >> indexShift ] : low;
				isHigh = acc >= edge;
			}

			sums[ s ] = sum;
		}
	}

	void playNoise ( const unsigned cycles, int* const sums ) noexcept
	{
		StepSums	result ( sums );

		auto	position = 0u;
		auto	level = tables->oscDac[ noise_output ];

		clockNoise ( cycles, [ & ] ( const unsigned cycle )
		{
			result.add ( level, cycle - 1 - position );
			position = cycle - 1;

			set_noise_output ();
			level = tables->oscDac[ noise_output ];
		} );

		result.add ( level, cycles - position );
	}

	/**
	* The same for a waveform without noise: only count what happens
	*/
	sidinline void countShifts ( const unsigned cycles ) noexcept
	{
		// From the trigger to the shift
		constexpr auto	delay = 2u;

		if ( shift_pipeline )
		{
			++pendingShifts;
			shift_pipeline = 0;
			test_or_reset = false;
		}

		const auto	start = accumulator + noisePeriod / 2;

		auto triggersUpTo = [ this, start ] ( const unsigned cycle ) sidinline_lambda	{	return ( start + freq * cycle ) / noisePeriod - start / noisePeriod;	};

		const auto	triggers = triggersUpTo ( cycles );

		if ( ! triggers )
			return;

		const auto	shifts = triggersUpTo ( cycles - delay );

		test_or_reset = false;
		pendingShifts += shifts;

		// They are too far apart for a second one
		if ( shifts != triggers )
		{
			shift_pipeline = triggersUpTo ( cycles - 1 ) != shifts ? 1 : 2;

			if ( shift_pipeline == 1 )
				shift_latch = shift_register;	// catchUp () does it again if there's more to come
		}
	}

	sidinline void catchUp () noexcept
	{
		if ( pendingShifts )
			doPendingShifts ();
	}

	[[ nodiscard ]] static constexpr unsigned int shifted ( const unsigned int value ) noexcept	{	return ( value >> 1 ) | ( ( ( value << 22 ) ^ ( value << 17 ) ) & ( 1u << 22 ) );	}

	sidnoinline void doPendingShifts () noexcept
	{
		constexpr auto	registerBits = 23;

		// What 1, 2, 4, 8... shifts make out of each single bit. All bits together are those XORed
		using Jump = std::array<uint32_t, registerBits>;

		static constexpr auto	jumps = []
		{
			std::array<Jump, 32>	result {};

			for ( auto bit = 0; bit < registerBits; ++bit )
				result[ 0 ][ bit ] = shifted ( 1u << bit );

			for ( auto i = 1u; i < result.size (); ++i )
				for ( auto bit = 0; bit < registerBits; ++bit )
					for ( auto b = 0; b < registerBits; ++b )
						if ( result[ i - 1 ][ bit ] >> b & 1 )
							result[ i ][ bit ] ^= result[ i - 1 ][ b ];

			return result;
		} ();

		for ( ; pendingShifts & 15; --pendingShifts )
			shift_register = shifted ( shift_register );

		for ( auto i = 4u; pendingShifts >> i; ++i )
		{
			if ( ! ( pendingShifts >> i & 1 ) )
				continue;

			auto	result = 0u;
			for ( auto bit = 0; bit < registerBits; ++bit )
				result ^= jumps[ i ][ bit ] & ( 0u - ( shift_register >> bit & 1 ) );

			shift_register = result;
		}

		pendingShifts = 0;

		if ( shift_pipeline == 1 )
			shift_latch = shift_register;

		set_noise_output ();
	}

	/**
	* Clock the noise for a block of regular cycles
	*
	* @param onShift gets the cycle after each shift, the first one is 1
	*/
	template <typename Fn>
	sidinline void clockNoise ( const unsigned cycles, Fn&& onShift ) noexcept
	{
		// From the trigger to the shift
		constexpr auto	delay = 2u;

		auto	hasShifted = false;

		auto shift = [ & ] ( const unsigned cycle ) sidinline_lambda
		{
			shift_register = shifted ( shift_latch );
			hasShifted = true;
			onShift ( cycle );
		};

		if ( const auto pipeline = unsigned ( shift_pipeline ) )
		{
			if ( pipeline == delay )
				shift_latch = shift_register;

			test_or_reset = false;
			shift_pipeline = 0;
			shift ( pipeline );
		}

		if ( freq )
		{
			const auto	missing = noisePeriod - ( accumulator + noisePeriod / 2 ) % noisePeriod;

			// The first trigger, and how far the oscillator goes past it in that cycle
			auto	trigger = ( missing + freq - 1 ) / freq;

			if ( trigger <= cycles )
			{
				auto	excess = int ( trigger * freq - missing );

				const auto	periodCycles = noisePeriod / freq;
				const auto	periodRest = int ( noisePeriod % freq );

				test_or_reset = false;

				while ( trigger + delay <= cycles )
				{
					shift_latch = shift_register;
					shift ( trigger + delay );

					trigger += periodCycles;
					excess -= periodRest;
					if ( excess < 0 )
					{
						excess += int ( freq );
						++trigger;
					}
				}

				if ( trigger <= cycles )
				{
					shift_pipeline = int ( trigger + delay - cycles );

					if ( shift_pipeline == 1 )
						shift_latch = shift_register;
				}
			}
		}

		if ( hasShifted )
			set_noise_output ();
	}

public:
	/**
	* No waveform, no fading, and the oscillator stands still
	*/
	[[ nodiscard ]] bool isResting () const noexcept	{	return ! waveform && ! waveform_output && ! floating_output_ttl && ! freq && ! test && ! shift_pipeline;	}

	/**
	* Read OSC3 value.
	*/
	[[ nodiscard ]] sidinline uint8_t readOSC () const noexcept { return uint8_t ( osc3 >> 4 ); }

	/**
	* Read accumulator value.
	*/
	[[ nodiscard ]] sidinline unsigned int readAccumulator () const noexcept { return accumulator; }

	/**
	* Read freq value.
	*/
	[[ nodiscard ]] sidinline unsigned int readFreq () const noexcept { return freq; }

	/**
	* Read pulse-width value.
	*/
	[[ nodiscard ]] sidinline unsigned int readPW () const noexcept { return pw; }

	/**
	* Read test value.
	*/
	[[ nodiscard ]] sidinline bool readTest () const noexcept { return test; }

	/**
	* Read sync value.
	*/
	[[ nodiscard ]] sidinline bool readSync () const noexcept { return sync; }
};

} // namespace reSIDfp
