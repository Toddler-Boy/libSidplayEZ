# libUltraSID

The engine of [ultraSID](https://github.com/Toddler-Boy/ultraSID): plays music from the Commodore 64 the way the real machine does.

- A complete C64 around the music: 6510, both CIAs, VIC-II and memory, PAL and NTSC, every cycle at its time
- MOS 6581 and 8580, up to 15 of them, with the filters calculated from their circuits
- No two 6581s sound alike: capacitors, filter curve, distortion, leakage and more can be set for every tune, even while it plays
- The FM chip (YM3812) of the SFX Sound Expander
- PSID and RSID files up to version 5, and Basic programs
- Several hundred times faster than real time

## How to use it

```cpp
#include "libUltraSID/src/Player.h"

auto	config = std::make_shared<libUltraSID::profiles::SharedConfig> ();	// the databases, can stay empty

libUltraSID::Player	player;
player.setSharedConfig ( config );
player.setSampleRate ( 44'100 );

if ( const auto error = player.load ( "Commando.sid" ) )
	return report ( error );

if ( const auto error = player.selectSong () )
	return report ( error );

std::array<float, 735>	samples;
player.render ( samples, {}, {} );
```

It needs C++23, clang and a CPU with SSE4.2 or NEON. There is nothing to configure, compile all .cpp files in `src`, best as one file.

| Folder | What's in it |
| --- | --- |
| `src` | `Player`, `Mixer`, `TuneResolver` (everything the file and the databases say about a tune), `EventScheduler` |
| `src/c64` | the C64: `Machine`, `Mmu`, `cpu`, `cia`, `vic`, `driver` (the small program that plays PSID files) |
| `src/sid` | the SIDs: `Chip`, `Settings`, voices and filters |
| `src/fm` | the Sound Expander |
| `src/dsp` | resampling and the stereo mix |
| `src/tune` | the files |
| `src/profiles` | databases: the chips of the composers, loudness, digis, corrections for tunes |

## Where it comes from

It started as a copy of [libsidplayfp](https://github.com/libsidplayfp/libsidplayfp) with its SID emulation reSIDfp by Leandro Nini, Antti Lankila, Dag Lem and others. The model of the chips is still theirs, the parts of the chip have the same names, so improvements can move between the two. Everything around it has been rewritten by Michael Hartmann together with Claude (Anthropic). See [AUTHORS](AUTHORS) for everybody who made this possible.

GNU General Public License, version 2 or later, see [COPYING](COPYING).

Sidplayer files (MUS) aren't supported.
