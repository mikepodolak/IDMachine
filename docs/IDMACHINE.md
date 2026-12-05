# IDMachine — design

An IDM groovebox and drum-synth firmware for the M-VAVE FM-1, forked from [Felucca](https://github.com/hugelton/Felucca)
1.8.4 (GPL-3.0). The target sound is Autechre and Richard Devine: cold, metallic, highly rhythmic and polymetric,
with glitches, groove shifts and controlled chaos over thick beats, ghostly melodies and ambient pads.

## Reference points

| Source | What we take |
| --- | --- |
| Elektron (Digitakt, Machinedrum, Analog Rytm) | parameter locks on every step, trig conditions (1:2, 3:4, FILL, PRE, NEI, %), retrigs/ratchets, micro-timing, per-track length and scale (polymeter) |
| Max/MSP | modulation as patching: a small matrix of sources (LFO, random, sample & hold, step counters, Euclid phase) routed to any parameter, including sequencer parameters |
| Drummatic / LAZERS | percussion as *synthesis families* (FM metals, laser sweeps, wavefold zaps, modal ticks, ring hits, glitches, noise bursts, sub thumps) sharing one set of knobs, each family reading them differently; per-step engine/family switching; TAPZ multi-tap echo and REPEAT stutter |
| Autechre Machine (FM-1) | six FM percussion tracks, grid **or** Euclidean per track, a drone/shimmer bed underneath, MATRIX "worlds" (generative scenes kept dark and evolving, with occasional melodic breaths), a GLITCH performance section |
| Mike's M8 work / MaenglerBox | the vocabulary: cold pads, robot textures, polymetric groove shifts, metallic chaos under control |

## Hardware budget (what Felucca measured)

JieLi AC791N, two cores (the second optional), 44.1 kHz, 32-sample control blocks. Four parts, eight voices per part
from a shared budget. Fixed point only. Every new DSP block gets a host render and a CPU entry before it reaches the FM-1.

## Plan

**Phase 1 — SHARD engine (in progress).** `firmware/src/eng_shard.c`, engine 14 (ADPCM's slot, `FELUCCA_SHARD=1`).
Eight families: METL RING FOLD LZR TICK GLCH BRST SUB. Knobs: FAM PTCH SWP DEC / TONE RAT CRSH DRV. One-shot; its own
envelope. `tools/shard/render.c` renders it to WAV on any computer; CI uploads those renders with every build.

**Phase 2 — Kit mode.** One part plays eight SHARD lanes (like Felucca's DRUM), each lane its own family and knobs, so
one track is a whole IDM kit. Per-step family switching.

**Phase 3 — Sequencer.** Per-track length (1–64) and speed (1/8x–2x) for polymeter; Euclidean mode per track (pulses,
steps, rotation); trig conditions; probability; retrigs with velocity ramps; micro-timing; parameter locks on every
knob; FILL.

**Phase 4 — Mod matrix.** Sources: 2 LFOs, random (smooth / stepped), S&H off any track's trigs, step counter, Euclid
phase. Destinations: any engine knob, plus sequencer parameters (length, rotation, probability, retrig).

**Phase 5 — Worlds.** Generative scenes that drive the sequencer and matrix with bounded randomness: density, mutation
rate, a "breath" event that opens a melodic line, and morphs between two saved worlds on a knob.

**Phase 6 — Glitch and FX.** Per-part REPEAT (beat repeat / stutter, reverse, pitch-down tape stop) on the keys; a
multi-tap echo with freeze; bit/rate crush on the master; the drone/shimmer bed as a fourth part.

## Working loop

1. Change the C sources (Claude does this in chat).
2. `tools/shard/render.c` and the host regression run locally and in CI.
3. GitHub Actions builds `felucca.fwsc` (renamed later) → download the `idmachine-firmware` artifact.
4. Flash with the Felucca web installer (Chrome or Edge, USB). The installer's *Return to official V15* undoes it.

## Safety

Units with the M-VAVE logo under the screen use UC25HQ80 flash; Felucca 1.8.2+ (this base) recognises it. Back up
projects first. If a unit stays in boot mode, the official M-VAVE updater (or FM-1 Transporter) recovers it.
