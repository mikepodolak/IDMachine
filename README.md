# IDMachine

An IDM groovebox and drum synth for the M-VAVE FM-1, in the tradition of Autechre and Richard Devine: metallic hits,
glitches and polymetric groove shifts under a dark, evolving drone. Two firmwares from one codebase, one per FM-1:

- **PULSE** — six percussion tracks, each on a grid or a Euclidean ring; leads the clock.
- **SCAPE** — two kits, a drone and a ghost melody; follows PULSE over USB-C (a small powered hub between them).

**Try it in the browser:** <https://mikepodolak.github.io/IDMachine/> — the same code the FM-1 runs.

**Status: 0.11.** LFO: two a track (shape, rate synced or free, depth, destination: the sound's knobs, pitch,
volume, chance, the filter, the envelope, the EQ, warp; FREE, RETRIG or ONCE). GLO opens Global: MIDI (clock out,
notes in and out), AUDIO, ABOUT, then the help pages. Before that, 0.10: ENV: each track's AMP envelope (attack, hold, decay, into the filter), FILTER (LP, HP, BP, drive) and
EQ (low, mid, high), on its own bus; a CPU readout on HOME's Clock page. Before that, 0.9: EDIT has three pages: SOUND, TRIG (pitch, volume, chance, ratchet; a key sets the pitch) and TIME
(condition, offset, trigger, ramp), for the whole track or, with a step held in SEQ, for that step alone. Before that, 0.8: A step's own sound: hold a step in SEQ and tap EDIT to set that step's knobs (or lock it to another
sound with PRESET); GLO opens the help pages. Before that, 0.7: Song mode: 16 patterns (A1–D4) and a chain of up to 32 entries. Before that, 0.6: PULSE plays a bank of 64 sounds in eight families (KICKS & THUDS, CLAPS & HATS, METALS & BELLS,
ZAPS & LASERS, PINGS & BLOOPS, TICKS & STRINGS, GLITCH & TEXTURE, TONES), made by eight engines (FM, SUB, NOISE,
SWEEP, FOLD, PING, MODAL, GLITCH), four knobs a sound. Any step can be locked to another sound. It is an orbit sequencer: eight rings, each turning past a gate at the bottom of the map,
firing a hit as it crosses. Each ring has 1–16 steps (white keys toggle them), FILL, ROTATE, WARP (the same hits,
other timings), SPEED as a ratio (1/4 … 4), AUTO-ROTATE, CHANCE and SNAP. Only the kick ring starts with hits.
SCAPE is being redesigned as the melodic box (its 0.4 build stays meanwhile). Not yet tested on hardware.

PULSE's encoders mean the same everywhere: **SELECT** the page, **ALGO** the track, **PRESET** its sound
(hold SEL: a whole family), **K1–K4** the page. In SEQ, hold a step's white key and turn PRESET to lock that step to
another sound (turn back to the track's own to clear it); locked steps are ringed. Hold **HOME** and tap a white key
to play that pattern next (A1–D4, at the bar's end; at once when stopped); hold **SEL** too to copy the live pattern
there instead. With song mode on, PLAY runs the chain and loops it.

| Button | Page | K1 · K2 · K3 · K4 | Keys |
| --- | --- | --- | --- |
| HOME | Orbits | density · groove · mutate · filter (the whole song) | play the track |
| HOME | Clock | tempo · swing · tune · volume | play |
| HOME | Mixer | four tracks' levels | white keys mute, SEL + key solos |
| HOME | Chance | depth · what · who · drift | a key rolls, SEL undoes |
| HOME | Song | cursor · pattern · repeats · length (the chain) | a key writes that pattern into the chain; SEL: song on/off |
| SEQ | Pattern | steps · fill · rotate · warp | white keys are the steps; hold one + PRESET locks a sound |
| SEQ | Motion | speed · auto-rotate · chance · snap | white keys are the steps |
| EDIT | Sound | the sound's four knobs (named by its engine) | play; SEL solos |

## Layout

| Path | What |
| --- | --- |
| `core/` | `pulse_app.c` (PULSE: the orbits, its pages), `scape_app.c` (SCAPE, 0.4, until its redesign), `ui.c` (palette, IDM-5 type, HUD), `bank.c` (PULSE's engines, 64 sounds, eight families and their forms), `instr.c` (SCAPE's instrument table), `inst_*.c` (each engine's voices), `dsp.h` |
| `pulse/`, `scape/` | each role: `fm1.toml` (build settings), `app.h`, a two-line `app.c`, `tests/` |
| `tools/gen_type.py` | IDM-5, the pixel typeface, drawn as text → `core/type5x7.h` |
| `site/` | the emulator site's landing page |
| `base/` | [fm1-base](https://github.com/charlesvestal/fm1-base) (submodule): the hardware layer, simulator and emulator |

## Build

    git clone --recursive https://github.com/mikepodolak/IDMachine
    ./build.sh pulse --host && pulse/build/host/idmachine-pulse_host pulse/tests/basic.txt out   # simulator: screens, WAVs
    ./build.sh pulse --web                                                                       # browser emulator (emcc)
    ./build.sh pulse                                                                             # the .fwsc (JieLi toolchain)

CI builds both roles on every push; the packages are the `idmachine-firmware` artifact of each run.

## Licence

MIT for IDMachine's own code. fm1-base and felucca-bsp are MPL-2.0 (`base/LICENSING.md`). The earlier Felucca-based
experiments live in this repository's history (GPL-3.0, as Felucca).
