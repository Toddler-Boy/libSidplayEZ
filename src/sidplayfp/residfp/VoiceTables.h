#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace reSIDfp
{

/**
* What the voices of a chip look up, chips with the same settings share it
*/
struct VoiceTables final
{
	// The levels are integers, so adding them up gives the same result everywhere and in any order
	static constexpr auto	levelOne = 1 << 21;

	// The oscillator DAC, by the output of the waveform generator
	std::array<int, 4096>	oscDac;

	// The envelope DAC, level * envelope = analog output of the voice
	std::array<float, 256>	envDac;

	// The same as oscDac, but by the top bits of the oscillator, for all waveforms with a triangle or
	// a sawtooth. While their pulse is low it's the other one
	std::array<std::array<int, 4096>, 8>	waveLevels;
	std::array<int, 8>						lowLevels;

	// For the digital output of combined waveforms
	std::shared_ptr<const std::vector<int16_t>>	pulldown;

	[[ nodiscard ]] static std::shared_ptr<const VoiceTables> get ( bool is6581, int combinedWaveformStrength, float threshold, double dacLeakage );
};

} // namespace reSIDfp
