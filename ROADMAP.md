# IDMachine roadmap

PULSE's first public release is 0.37 (The FM-1 Firmware Hub, and mikepodolak.github.io/IDMachine). Everything below comes after it, roughly in order.

## Next updates to PULSE

- **Stems over USB.** The FM-1 records as 4 or 8 USB audio channels, so each track (or group of tracks) lands on its own channel in the DAW. fm1-base already has it (`usb_audio_in_channels`, `APP_USB_CAPTURE`); PULSE fills the channels.
- **USB audio at full level.** An option so the USB recording stays at full level whatever MASTER is set to (`plat_usb_audio_full`).
- **Ducking.** A timed version of CUT: one track holds another down for a beat or two, sidechain-style, not just choking what's ringing.
- **Punch in odd meters.** The punch grid and its repeats follow T1's own step grid, so stutters land right in 5s, 7s and 13s.
- **A cheat sheet.** One printable page of every key, combination and page, linked from the Hub card.
- **A 60-second video** of PULSE in use, for the Hub and the site.

## The look

- **Living family icons.** Each family's shape reacts when it plays: the kick's sphere squashes, the bell's rings ripple, the grains scatter.
- **An animation language.** Screens flow into each other (ORBITS' rings into SEQ's ring), values ease to their new number, hits ripple at the gate.
- **A bitmap font of our own,** two weights, numbers all one width.
- **Themes.** Selectable palettes beside the screen blue, such as a two-tone print look.
- **A performance view.** A full-screen generative visual that plays with the music.

Before any of it: every screen on one sheet for a design pass on spacing, headers, knobs and icons.

## SCAPE

The melodic unit: its own firmware for a second FM-1, with PULSE hosting it over USB-C (a powered hub between them).
The plan in full: [IDMachine SCAPE: the plan](https://claude.ai/artifact/L4x4D4JjJHt9d3Giumu5fT).

- **0.5 (in progress):** eight role tracks stacked as strata; key and scale; steps as scale degrees holding chords of
  up to four notes (colour, voicing); an FM voice on every track; the shared delay and reverb; following PULSE's clock.
- **Next:** the generative overlays (GEN, a Markov walk, chance), playing in and recording, presets and randomising,
  more engines (wavetable, physical models, granular), songs.

## In the browser

- **Bounce to WAV.** A page on the site that takes a backup (from the FM-1 over USB, or a file) and renders any of its songs to a WAV download, and stems once PULSE has them. It runs PULSE's own code in the browser, the same build as the emulator, so the file sounds exactly as the instrument plays.
- **The live mirror** (fm1-base's `live.html`) on the site: the FM-1's own screen mirrored in the browser and recorded as video, for footage of the real instrument.
