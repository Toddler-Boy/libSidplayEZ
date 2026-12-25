#pragma once

#include <cstdint>

namespace reSIDfp
{

// How the digi buffer derives its signed display-ready samples: the reading
// modes convert their register's shadow byte (volume nibble, whole byte
// through the model's Mahoney level table, centered freq-hi), the voice modes
// compute from live voice state, output copies the final mix (techniques
// resynthesizing audio on all voices at once), the speech modes do so only
// while the chip talks, named after the voice that gives it away, sync3 while
// voice 3 is hard-synced. fm is the output of the FM chip, the mixer fills it
// in for the first SID. The raw* modes are the measurement variants: the plain
// centered byte of a computed mode's write register. unknown is the scan mode
// for tunes without an established technique: nibble levels in the buffer plus
// per-register write rates
enum class DigiMode : uint8_t { nibble, mahoney, freq1, freq2, freq3, pwLo1, pwHi1, pwFull1, filt1, voice3Out, voice1Pwm, covox, carmina, escos, output, output2x, output3x, output4x, speech2, speech3, sync3, fm, rawCtrl3, rawPw1, unknown };

}
