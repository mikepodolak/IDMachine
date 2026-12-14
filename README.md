# IDMachine

![IDMachine PULSE on the FM-1's screen](docs/img/pulse.png)

**IDMachine PULSE** turns the M-VAVE FM-1 into an IDM groovebox and drum synth. Eight tracks turn as rings, each at
its own speed, so rhythms drift apart and lock back in. Free and open source (MIT).

- **Site, video and install:** <https://mikepodolak.github.io/IDMachine/>
- **Try it in the browser first:** <https://mikepodolak.github.io/IDMachine/pulse/>, the same code the FM-1 runs
- **Cheatsheet:** <https://mikepodolak.github.io/IDMachine/cheat/> (two pages, also as a PDF)
- **Back up your songs:** <https://mikepodolak.github.io/IDMachine/pulse/backup/>

## What it does

- **Eight orbit tracks.** Each is a ring of 1–16 steps with fill, rotate and warp, turning at its own speed from 1/4
  to 4 turns a bar, with auto-rotate, chance and snap.
- **104 synthesized sounds** in 13 families from three engines: classic voices, a 16-parameter FM drum and a noise
  voice. Every one is editable, and 32 named user sounds sit beside them.
- **Step locks.** Any step can play another sound and have its own knobs, pitch, volume, chance, ratchet, condition,
  offset, trigger, ramp and sends. Steps copy and paste; OCT- and OCT+ undo and redo.
- **Two LFOs per track,** mapped to nearly everything: the sound's knobs, pitch, volume, the filter, envelope and EQ,
  pan, the sends, the ring's steps, fill and speed, and GEN.
- **GEN,** a Turing machine on every track, writing hits, order, pitch, sound, volume or a knob. Lock it to loop, open
  it to mutate, print it to a pattern. **CHOP** jumps and loops the beat from the keys.
- **PUNCH,** sixteen performance effects held from the keys (repeats, tape stop, sweeps, crush, throw, wash, reverse,
  gate, octaves, wobble, roll), recordable into a pattern or over a whole song.
- **Shape and mix:** an envelope, filter with drive, three-band EQ and pan per track; delay and reverb; chokes (a
  track can cut another); a live mixer with meters, mutes and solos.
- **16 patterns and song chains,** eight named song slots and three demo songs.
- **MIDI and USB:** clock in and out, notes in and out, PUNCH from pads, USB audio. Patterns, songs, settings and user
  sounds back up to a file from the browser.
- **A CPU monitor** that shows which track and setting causes a spike.

## Install

From the site's installer, in Chrome or Edge, over USB. It installs from M-VAVE's V15 firmware or from another
firmware, and the package includes the update loader, so you can leave PULSE again the same way. Or from
[The Firmware Hub](https://thefirmwarehub.com/).

## Controls

SELECT turns the page, ALGO picks the track, PRESET picks its sound (with SEL, a family at a time), K1–K4 are the
page. HOME is the whole machine, SEQ the track's pattern, EDIT its sound, ENV its envelope, filter, EQ and pan, LFO
its LFOs and GEN (ARP goes straight to GEN), FX the sends, delay, reverb and PUNCH, GLO songs, MIDI, audio, CPU, user
sounds and the help pages. Every page and its knobs are on the [cheatsheet](https://mikepodolak.github.io/IDMachine/cheat/),
and the help pages are on the instrument.

## Layout

| Path | What |
| --- | --- |
| `core/` | `pulse_app.c` (PULSE: the sequencer and every page), `bank.c` (the engines, 104 sounds, 13 families), `inst_*.c` (each engine's voices), `fxbus.c` (PUNCH); shared by both: `idm_fx.c` (delay, reverb), `idm_lfo.c`, `idm_clock.c` (MIDI clock in), `ui.c`, `dsp.h` |
| `pulse/` | `fm1.toml` (build settings), `app.h`, `VERSION`, `tests/` (scripts the simulator runs in CI) |
| `scape/` | SCAPE, the melodic companion, in development (not released): `scape_app.c`, `fm1.toml`, `tests/` |
| `site/` | the landing page, its videos and the cheatsheet |
| `tools/` | the demo songs and the sizzle reel, written as scripts for the simulator |
| `base/` | [fm1-base](https://github.com/charlesvestal/fm1-base) (submodule): the hardware layer, simulator and emulator |

## Build

    git clone --recursive https://github.com/mikepodolak/IDMachine
    ./build.sh pulse --host && pulse/build/host/idmachine-pulse_host pulse/tests/basic.txt out   # simulator: screens, WAVs
    ./build.sh pulse --web                                                                       # browser emulator (emcc)
    ./build.sh pulse                                                                             # the .fwsc (JieLi toolchain)

CI builds and tests every push. A tag `vX.Y.Z` matching `pulse/VERSION` builds the release from source with the
Hub's shared builder ([zvenson/fm1-build](https://github.com/zvenson/fm1-build)) and publishes it as a GitHub release.

## Licence

MIT for IDMachine's own code. fm1-base and felucca-bsp are MPL-2.0 (`base/LICENSING.md`). The earlier Felucca-based
experiments live in this repository's history (GPL-3.0, as Felucca).
