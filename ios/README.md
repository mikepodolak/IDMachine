# Nolve for iPhone and iPad

Nolve (a working name) is IDMachine's PULSE and SCAPE as one instrument for iPhone and iPad. The plan, the design
direction (04 Satin) and the open decisions are in the implementation plan doc.

## Build step 1: the shell

- SCAPE's real engine (`scape/`, `core/`, fm1-base's host build) running inside the app, on the audio thread
- the shared transport: play and stop, tempo, key and scale, position from the engine's clock
- SCAPE's demos, a track picker, and scale-degree pads to hear the selected track
- the project kept between launches (the engine's store, in the app's Application Support folder)
- World, Sequence and Sound are tabs only: they are the next step

PULSE joins later: both engines come from the same fm1-base host, so their symbols need keeping apart first.

## Building it

You need a Mac with Xcode 27 and, once, [XcodeGen](https://github.com/yonaskolb/XcodeGen):

```sh
brew install xcodegen                                  # once
git clone https://github.com/mikepodolak/IDMachine.git
cd IDMachine
git submodule update --init --recursive                # fm1-base, the engine's host
cd ios
xcodegen                                               # writes Nolve.xcodeproj from project.yml
open Nolve.xcodeproj
```

In Xcode:

1. Select the **Nolve** target, open **Signing & Capabilities**, and choose your Team (your Apple ID works; a
   free one makes the app run for 7 days per install).
2. Plug in the iPhone (or iPad), pick it as the run destination, and press **Run** (⌘R).
3. The first time, the phone asks you to trust the developer: Settings → General → VPN & Device Management.

After pulling new changes, run `xcodegen` again before building (it picks up new files).

If the build fails, copy the first red error from Xcode's Issue navigator and paste it to Claude.

## How it fits together

| Folder | What it holds |
| --- | --- |
| `Nolve/Engine` | `scape_engine.c`: SCAPE's whole app in one C unit, plus `nv_*`, the functions Swift calls (`nolve_engine.h`) |
| `Nolve/Audio` | `AudioHost`: AVAudioEngine with one source node that asks the engine for every block |
| `Nolve/Model` | `ProjectStore`: the one place the interface reads the project from |
| `Nolve/Theme` | 04 Satin's colours, type and the draft mark |
| `Nolve/App` | the app and its screens |

The engine renders at 44.1 kHz and keeps the musical clock; AVAudioEngine converts to the phone's rate. Commands
from the interface are queued and carried out on the audio thread, so the interface never blocks the sound.

`tools/ios_engine_check.c` builds the same engine on Linux and plays a demo; CI runs it, so a change to SCAPE that
breaks the app's engine shows up there.
