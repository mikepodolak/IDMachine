# IDMachine

An IDM groovebox and drum synth for the M-VAVE FM-1, in the tradition of Autechre and Richard Devine: metallic hits,
glitches and polymetric groove shifts under a dark, evolving drone. Two firmwares from one codebase, one per FM-1:

- **PULSE** — six percussion tracks, each on a grid or a Euclidean ring; leads the clock.
- **SCAPE** — two kits, a drone and a ghost melody; follows PULSE over USB-C (a small powered hub between them).

**Try it in the browser:** <https://mikepodolak.github.io/IDMachine/> — the same code the FM-1 runs.

**Status: 0.3.** Five instruments, each with its own colour, living glyph and page: METAL (FM metal), KICKS,
NOISE, LASER, and DRONE (SCAPE's bed). Every track has its own instrument, knobs, length, Euclidean fill and
rotation. Not yet tested on hardware.

| Control | What it does |
| --- | --- |
| SELECT | the track to edit |
| K1–K4 | that track's instrument's four knobs (its glyph follows) |
| ALGO | its fill · with SEQ held: its rotation |
| PRESET | its length (ring nodes / strip steps) · with SEQ held: tempo |
| Keys | play its instrument (DRONE: move the root) |
| EDIT / HOME | its instrument's page / home |
| PLAY, SAVE | the clock; keep everything |

## Layout

| Path | What |
| --- | --- |
| `core/` | the shared app: `idm_app.c` (screens, clock, input), `ui.c` (palette, IDM-5 type, HUD), `instr.c` (the instrument table), `inst_*.c` (each instrument: voice and glyph), `dsp.h` |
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
