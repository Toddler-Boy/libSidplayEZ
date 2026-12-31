# libUltra64

A Commodore 64 as a library: the machine itself, and a player for its music. It's the engine of [ultraSID](https://github.com/Toddler-Boy/ultraSID).

**The machine**
- 6510, both CIAs, VIC-II and memory, every cycle at its time. PAL, NTSC, and the variants from South America
- The VIC-II draws the complete picture, borders and sprites and all the tricks of the demos. For music there's one without a picture
- MOS 6581 and 8580, up to 15 of them, with the filters calculated from their circuits
- No two 6581s sound alike: capacitors, filter curve, distortion, leakage and more can be set, even while it plays
- The FM chip (YM3812) of the SFX Sound Expander
- The Datasette, down to the pulses on the tape: all turbo loaders work, and it can record. The files are .tap and .t64
- Cartridges, from plain ROMs to the ones with flash memory and freezers
- Up to four disk drives, 1541, 1571 or 1581, each with its own 6502, down to the bits on the disk. Fast loaders and copy protections work. The files are .d64, .g64, .d71, .g71 and .d81

**The music player**
- PSID and RSID files up to version 5, and Basic programs
- Databases for the chips of the composers, loudness and digis
- Several hundred times faster than real time

## How to play a tune

```cpp
#include "libUltra64/src/player/Player.h"

using namespace libUltra64;

auto	config = std::make_shared<player::profiles::SharedConfig> ();	// the databases, can stay empty

player::Player	tunePlayer;
tunePlayer.setSharedConfig ( config );
tunePlayer.setSampleRate ( 44'100 );

if ( const auto error = tunePlayer.load ( "Commando.sid" ) )
	return report ( error );

if ( const auto error = tunePlayer.selectSong () )
	return report ( error );

std::array<float, 735>	samples;
tunePlayer.render ( samples, {}, {} );
```

It needs C++23, clang and a CPU with SSE4.2 or NEON. There is nothing to configure, compile all .cpp files in `src`, best as one file.

| Folder | What's in it |
| --- | --- |
| `src` | `EventScheduler` keeps the time, `Mixer` puts the sound together |
| `src/c64` | the C64: `Machine`, `Mmu`, `cpu`, `cia`, `vic`, `cartridge`, and `expansion` with the REU and the GeoRAM |
| `src/tape` | the Datasette: `Tape` has the pulses, `T64` the programs from its files |
| `src/drive` | the disk drives: `SerialBus` connects them, `Drive` makes all of them, `FiveInchDrive` and `Drive1581` are what's behind it. `Mechanism` and `FloppyController` are between the head and the CPU, `Disk` has the files |
| `src/sid` | the SIDs: `Chip`, `Settings`, voices and filters |
| `src/fm` | the Sound Expander |
| `src/dsp` | resampling and the stereo image |
| `src/player` | `Player`, and `TuneResolver` for everything the file and the databases say about a tune |
| `src/player/tune` | the files |
| `src/player/profiles` | the databases |
| `src/player/driver` | the small C64 program that starts a tune |

The player builds on the machine, never the other way round.

## Where it comes from

It started as a copy of [libsidplayfp](https://github.com/libsidplayfp/libsidplayfp) with its SID emulation reSIDfp by Leandro Nini, Antti Lankila, Dag Lem and others. The model of the chips is still theirs, the parts of the chip have the same names, so improvements can move between the two. The VIC-II with its picture, the cartridges, the disk drives and the REU's timing come from [VICE](https://vice-emu.sourceforge.io) by Hannu Nuotio, Daniel Kahlin, Ettore Perazzoli, Andreas Boose, Andre Fachat, Istvan Fabian, Groepaz and others. Everything around it has been rewritten by Michael Hartmann together with Claude (Anthropic). See [AUTHORS](AUTHORS) for everybody who made this possible.

GNU General Public License, version 2 or later, see [COPYING](COPYING).

Sidplayer files (MUS) aren't supported.
