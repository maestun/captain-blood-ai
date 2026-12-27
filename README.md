# Captain Blood

A work-in-progress native C11/SDL2 port of the [Pocketsoft Atari ST release](https://www.atarimania.com/games/atari-st-games-captain-blood-31910).
It reads the original game data directly. No emulator is required.

## Build and run

Install a C11 compiler, Make and SDL2 development files with `sdl2-config`.
Place the [original files](ENGINE.md#from-disk-bytes-to-pixels) in `data/`
and run from the project root.

```sh
make
./build/blood
```

Use `./build/blood --run /path/to/data` for another data directory.
You can combine these options.

- `--skip-intro` starts in orbit with English selected.
- `--skip-flight` skips probe flights and lands directly. Map jumps still play.
- `--god-mode` disables hand tremor. Time and probe damage still apply.

## Quick controls

Right-click or press **Space** to switch between orbit and the bridge.
Press **M** for the map, click a destination, fine-tune with the **arrow keys**
and press **Enter** to jump. In orbit, **S** scans and **F** launches a probe.
Steer with the mouse, hold **right** to accelerate or **left** to brake.
Press **S** during a jump, planet destruction or probe flight to skip it.
Click the globe to advance or send a message.

In orbit, **F5** overwrites the single `BLOOD.CPT` save in the working
directory. **F9** loads it. **Esc** quits.

[Walkthrough (spoilers)](SOLUTION.md) · [Extract and rebuild mods](tools/MODDING.md) · [Full controls](ENGINE.md#controls-and-gameplay) · [Engine and research tools](ENGINE.md) · [Remaining work](TODO.md)
