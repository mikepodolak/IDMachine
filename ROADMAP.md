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
