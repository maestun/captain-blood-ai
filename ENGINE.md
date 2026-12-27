# Captain Blood engine and compatibility report

This guide covers the C11/SDL2 engine in this directory and the **Pocketsoft Atari ST release** in [data](data/). It contains story spoilers. The comparison uses the supplied files, recovered routine addresses, recorded Hatari experiments and the native regression suite. There is no instruction-by-instruction coverage map of the unpacked program. A percentage complete would be misleading.

**Both the native game and the original Pocketsoft executable reach Torka from a fresh galaxy.** The [continuous replay](#continuous-atari-replay) follows six clues through seven full flights, five disintegrations and the rescue. The native run uses a simulated clock. The Atari run uses Hatari for reference only.

[Controls](#controls-and-gameplay) · [Research tools](#research-tools) · [Reference comparison](#comparing-the-references-with-pocketsoft) · [Architecture](#architecture-and-ownership) · [Graphics](#from-disk-bytes-to-pixels) · [World state](#world-time-and-consequences) · [Planet effects](#procedural-images-and-travel) · [Flight](#probe-flight-and-touchdown) · [Dialogue](#upcom-and-the-dialogue-interpreter) · [Portraits](#portrait-animation-and-transport) · [Audio](#sample-playback) · [Saves](#save-layout-and-restoration) · [Verification](#reproducing-the-evidence)

## Compatibility evidence

The [completion checklist](TODO.md) tracks fixes, open questions and tests still needed.

| Area | Evidence and limits |
|---|---|
| Startup and title | Both BLOOD_I images decode. The sample list plays and loops. Language selection and bridge have reference frame checks. |
| Cockpit, arm and map | Thirteen hand frames, a severe tremor trace, button masks and a map comparison. The complete map and hand frame matches at VBL 10600. |
| Galaxy and navigation | A replay of 174 random words reproduced the starting state and all 64 site pairs, including a duplicate restart. |
| Orbit and scanner | All 114,688 terrain bytes matched across seven planets. The globe, scanner, markers and starfield are implemented. |
| Hyperspace and destruction | Raster tables, two generated wave fields and phase changes are implemented. |
| Probe flight | Seven full flights match 4,336 manual updates, seven terrain buffers and all 229,376 landing pixels. Separate tests check pre-HUD projections and loss static. |
| UPCOM and story | All 16 banks indexed. Checks include six MIGRAX replies and 98 controlled replies across SINOX, TROMPS and NUMEROS, plus editing, selected panel frames and pickup. |
| Portraits and transfers | Both streams run for all 16 banks in tests. One BUGGOL sprite comparison and selected full MIGRAX transfer frames match. |
| Audio | Title sample playback, sampled effects and speech run. All 6,144 source lookup indices matched for the MIGRAX greeting. |
| Saves and rescue | A starting save matched 1,200 payload bytes. An ST restore accepted a native passenger state. One restored rescue frame matched. |

Three distinctions matter when investigating a discrepancy.

* **Known missing or simplified behavior** includes the analog PSG response, jump phase timing and the original interrupt schedule.
* **Unverified behavior** includes most late-game branches. A lack of reference captures does not establish that a feature is absent.
* **Deliberate port choices** include keyboard shortcuts, captions, destructive-action confirmation, a resizable display, interpolated flight, the longer jump and the three optional gameplay switches. The disk loader, GEMDOS and hardware interrupts are outside the native runtime.

## Comparing the references with Pocketsoft

The local references are Kroah’s [Main](ref/Kroah%27s%20Game%20Reverse%20Engineering%20Page%20-%20Captain%20Blood%20-%20Main.html) and [All Scripts](ref/Kroah%27s%20Game%20Reverse%20Engineering%20Page%20-%20Captain%20Blood%20-%20All%20Scripts.html). The former describes an Atari ST version and a separate experimental viewer. The latter is a symbolic rendering of scripts. Neither establishes the exact revision of the executable. Treat the captured Pocketsoft instructions as the deciding evidence for this port.

Run `make` and then `python3 tools/compare_scripts.py` from the project root. The [comparison tool](tools/compare_scripts.py) reads the saved HTML locally, aligns its tables to the directory in BLOOD.DIK and compares the cells to `./build/blood --dump`. It uses the HTML styling classes because plain text loses hidden words and matching rules. The references are optional for development and never loaded in gameplay.

| Compared field | Result for the supplied files |
|---|---|
| Bank boundaries, record sequence and classes | All 16 banks and 2,167 rows align in order. |
| Line behavior | All 1,650 low mode nibbles agree on reuse, random skip and matching strategy. |
| Decoded sentences | All 1,649 strings agree including keyword flags, visibility and operands. Of 218 site references, 204 select the wanted location and 14 the actual location. |
| Conditions and actions | All 236 guard modes and nine time comparisons agree with the decoded rules. All 281 effects agree on return-to-ship status and reuse. |
| Variables | All 672 signed bit operands agree on polarity. The 120 distinct symbolic names map consistently to bit numbers. |
| Exceptional row | Both sources contain the same two invalid token values at $4e49. |

No script difference requiring a release-specific workaround emerged in these fields. This is a structural comparison. It cannot verify that the runtime selects the correct row after each click, consumes random numbers in the same order, or reproduces original visuals. The timed-guard bug illustrates why the distinction matters.

### Two corrections confirmed in Pocketsoft RAM

1. **Time checks were inverted.** At $19984–$1998a the game obtains whole minutes by dividing the clock word by 100. D0 holds the script threshold and D2 holds elapsed minutes. Both branches use `CMP.W D2,D0`. For kind 5 ($a0), unsigned higher at $199a0 leads to failure at $199c6. For kind 6 ($c0), unsigned higher at $1999a proceeds to the remaining tests at $199a2. The port now applies the following boundaries. Regression tests satisfy the remaining bit tests and evaluate each record one second before, at and one minute after the threshold.
2. **Session flags could survive a new encounter.** Kroah’s local variables A through P map to bits 10–25. The instruction at $18c5c is `ANDI.W #$00c0,2(A4)`. On a big-endian ST that clears byte 2 and keeps the top two bits of byte 3. The old code kept bits 22 and 23 instead of 30 and 31. This could carry variables M and N from an earlier conversation into IZWAL or TUBULAR-BRAIN. The regression now initializes both bytes to $ff and checks the result $00c0.

| Bank | Before threshold, kind 6 | At or after threshold, kind 5 |
|---|---|---|
| IZWAL | — | $23cf at 160 minutes |
| YUKAS | — | $4154 at 200 |
| SINOX | — | $4a5e at 350 |
| TUBULAR BRAI | $4c6a, $4ca4, $4cb2 before 125 | $4cc0 at 125 |
| NUMEROS | $53c0 before 320 | $53fc at 320 |

### What the names clarify

The bank names in the file differ from the characters used in the reference. For example ONDO BELLE is the Torka bank, ONDO MOCHE is Trauma, and NUMEROS contains the Duplicate script. The reference numbers aliens 1–64. Subtract one for the C site index. Its fourth Torka slot is #28, index 27, on Corpo. A bank name alone does not identify a particular resident.

The Duplicate bank uses four slots for five characters. The first slot serves both #1 and #5. At $547e the original interpreter processes $5486, $548a and $548e before displaying the line. It permits boarding, sets bit 998 and sets bits 400–403 on site #61. In the controlled capture the first site's status went from $1a to $1f. Both position words stayed unchanged. The operation cannot clear a destroyed planet's coordinate flag.

The native test in `contact.c` uses normal dialogue, pickup and disintegration logic for all five. It answers YES to #1 and reads the return destination from the decimal slots at $533c. After #4 has been disintegrated, $549c admits #5 when bit 998 is set and bits 405, 410 and 415 are clear. The test follows #5's $54e3 clue to Torka and boards her after $442f. It uses a fixed clock, direct destinations for #1–4 and no canyon simulation.

Kroah’s shorthand for a failed [S] condition suggests ending the session. In the Pocketsoft code the mode-$80 failure branch at $1990c goes to the end-of-search path at $19936. An empty assignment uses a separate close path at $19a50. Keep those outcomes distinct until a controlled encounter confirms when the interface actually closes.

### Flight, landscape and speech

* The reference describes fractional Brownian motion by midpoint displacement. The ten projected profiles, 512-sample ridge working area, near interpolation and distant sample skipping all correspond to flight.c. The native 16 × 1,024 ring includes storage outside the active profiles. The reference's seven starting vertices should be checked against the five explicit random writes and retained edge samples in `next_row()` before changing the generator.
* The reference describes 50 interpolations per pair of profiles. Pocketsoft’s table at $1cb44 confirms 50 for each of five near pairs and 25 for each of four far pairs with twice the depth stride. Kroah’s real-time shaded flight demonstration belongs to his experimental viewer. The game switches from wireframe to shading at touchdown.
* The 17 sample ranges agree with the division into 14 speech clips and three engine ranges. The shared sample bank, per-race pitch, reversible fragments, 1,437-byte spacing and 1,024-byte length agree with the native voice path. The earlier MIGRAX source-index comparison is independent evidence. The description does not establish exact output filtering or the timing of the continuous engine sound.

## Architecture and ownership

The ST program loads into RAM and reuses memory between scenes. The port gives the corresponding data separate C storage. A dollar sign denotes hexadecimal. Addresses such as $19898 refer to the **running Pocketsoft image**. Offsets such as BLOOD.DIK + $355e refer to a file. The 5,604-byte BLOOD.PRG is the loader. Looking up $19898 in that file will not locate the dialogue interpreter.

| Source | Owns | Important entry points |
|---|---|---|
| [blood.h](src/blood.h) | Shared types, dimensions, limits and interfaces | Galaxy, Record, Token, Upcom, Tremor |
| [main.c](src/main.c) | SDL lifetime, page, clocks, input routing, scene composition and test driver | pointer_click, cockpit, finish_landing, respond, draw, present_scene |
| [resources.c](src/resources.c) | Asset buffers, record index, icon maps, portrait machine, cockpit and UPCOM drawing | load, index_dialogue, prepare_icons, commands, animate, upcom_draw |
| [world.c](src/world.c) | Ship, sites, passenger, histories, map and world mutations | generate_world, arrive, travel, board, unload, disintegrate, destroy_planet |
| [clock.c](src/clock.c) | Clock conversion and hand motion | game_clock, tremor_strength, tremor_step |
| [planet.c](src/planet.c) | Orbital terrain, stars, globe, scanner and shock waves | planet_generate, begin_approach, orbit, scan_surface, destruction_frame |
| [flight.c](src/flight.c) | Probe physics, row generator, projection, loss and landing cache | launch_probe, fly_probe, project, landing_prepare |
| [contact.c](src/contact.c) | Writable story table and encounter interpreter | contact_begin, contact_reply, guards, accepts, effects |
| [dialogue.c](src/dialogue.c) | Numeric expansion and the separate research preview | expand_phrase, exchange |
| [audio.c](src/audio.c) | Clip sequences, title data, speech and SDL callback | load_title_audio, speak, submit, render |
| [save.c](src/save.c) | Pocketsoft byte layout and validation | encode, decode, save_game, load_game |
| [tools/capture.py](tools/capture.py) | Offline reference experiments | Hatari scenes and memory comparisons |

The native executable never dispatches 68000 instructions. It interprets two kinds of **game data** at runtime, the dialogue records in BLOOD.DIK and sprite commands in BLOOD_P. The title playlist is a third, much smaller command format. None needs Hatari. Small fixed tables recovered from the running image, including color ramps and longitude offsets, are compiled into the C code.

### Page transitions and state lifetime

```text
Title -> Languages -> Orbit <-> Bridge -> Map -> Orbit (jump and arrival)
                        |         |
                        |         +-> Revisit -> Flight
                        +-> Scanner -> Orbit
                        +-> Destruction -> ruined Orbit
                        +-> Flight
                              |-- loss -> static -> Bridge
                              |-- empty landing -> wait / unload
                              +-- eligible resident -> Contact -> Orbit
                                                        |
                                                        +-> Boarding -> Bridge
Bridge with passenger -> Disintegrating -> Bridge
Empty landing with passenger -> Unloading -> Contact if eligible
```

This is the main mouse route. The keyboard offers shortcuts. Vocabulary and Portraits belong to the separate inspection mode. A landing is a positive result on the Flight page. A jump is an age within Orbit. These distinctions explain why changing one screen timer can leave a different screen unaffected.

1. Startup loads assets, copies the initial story bytes, builds the record and icon indices, generates the world and prepares the starting planet. The initial orbit bypasses the warp sweep.
2. The main loop advances transfer, destruction, sound cues, loss and fixed flight steps as appropriate. It updates the hand, draws the current scene and waits for input or a timeout. An event can wake it early.
3. The video thread owns game state. SDL audio consumes a separate playback description. Submitting a new sound replaces the active one under the audio device lock. The contact screen reads back the current speech slot.
4. World mutations usually happen **before** their animation. Travel commits the destination before the stars move. Boarding frees the resident slot before the portrait vanishes. Destruction marks the planet before the first flash. Skipping the flash cannot undo destruction.
5. Cached state has different lifetimes. The landing landscape survives portrait redraws, the encounter cursor survives a click to continue, and the galaxy survives screen changes. Only selected world and clock state survives a save.

### Timing in the native build

A VBL is a vertical blank interval. The port uses 20 ms as the unit for many 50 Hz effects. It does not replay a global ST interrupt schedule.

| Subsystem | Native schedule |
|---|---|
| Title | First change after 30 seconds, then every 1,534 nominal 60 Hz refreshes |
| Fade / shutter / iris | 200 / 240 / 360 ms |
| Warp / planet growth | 255 × 25 ms followed by 36 × 20 ms, totaling 7,095 ms |
| Scanner | Phase decreases by two every 100 ms |
| Probe | 100 ms simulation, up to 200 ms of catch-up, roughly 16 ms requested presentation interval during flight |
| Probe loss | Ten noise images at 125 ms each |
| Boarding / unloading / disintegration | 107 / 99 / 194 steps of 20 ms |
| Destruction | 904 × 20 ms unless skipped |
| Speech | Audio slot changes advance the actor. Idle updates use a separate timer. |

A timeout is a scheduling target. Rendering cost, event traffic and the host audio buffer can affect visible pacing. The port's longer warp changes the star and raster clock together. Growth, scanner rotation and probe physics keep their own rates.

## From disk bytes to pixels

| Input | Use |
|---|---|
| ARCHE, BLOOD_K | Cockpit background, palette and map. The map bitmap starts at K + 34 decimal. |
| BLOOD_I | Two 32,000-byte frames and two 16-entry palettes |
| BLOOD_M | Arm, moving tip, control masks and sliding panel |
| BLOOD_P | Special cockpit plus 16 actor banks, animation streams and speech periods |
| IKON.DTA | Slot mapping and monochrome icon rows |
| BLOOD.DIK | Labels, initial story bits, directory, token flags and scripts |
| BLOOD_VX | 46,905 bytes shared by effects and alien speech |
| BLOOD_H, ETHNICOL.JAR | Title sequence directory and playback commands in the last 324 bytes of H, with samples in JAR |

[Modding tools](tools/MODDING.md) extract and rebuild the ten native assets. The loader accepts variable-length BLOOD.DIK files up to 160 KiB. It checks the fixed $1a30 prefix, declared flag and record sizes, every directory span, bank terminators and consumed flag groups before using the data. Original offsets in this report apply to the unmodified disk.

The first eight files are required by `load()`. Missing title audio produces a warning in normal play. The STX disk image is an input to the capture tool. The native application reads extracted files.

Compared with the earlier extraction, Pocketsoft has an identical BLOOD.PRG. BLOOD_H is 32,894 bytes instead of 32,898, and 210 bytes differ in the second BLOOD_I frame. Tests accept both known frame checksums. The ARCHE palette assignment from BLOOD_K offset 2 is provisional.

An ST low-resolution screen has 200 rows of 160 bytes. For pixel (x,y), start at `160*y + 8*(x/16)` using integer division. Read four big-endian words. Bit `15-(x%16)` of word p contributes bit p of the palette index. Four planes give 16 colors. The ST palette uses three bits per channel. The port expands each component with integer `component*255/7` and draws into a 320 × 200 ARGB8888 buffer. SDL scales the streaming texture to the window.

A raster effect changes the meaning of an index as the display traverses the image. A single palette applied to a captured framebuffer can therefore be wrong even if every plane byte matches. The port computes these colors in software per row.

### Cockpit, hand and transitions

The hit table at $187e2 uses inclusive bounds in half-width X and bottom-origin Y. A native hit compares `x/2` and `200-y`. The control mask gates the result. Orbit normally permits $01c0, the map $0020, scanner $0108 and the bridge $001c plus conditional passenger and revisit bits. During arrival the orbit controls are locked.

The credits appear first. The original switches to the gray alien at $1680e when its playlist reaches $1dfc8. The port uses elapsed time so a missing audio device or mute does not freeze the cycle. It uses 17 refreshes to switch pages, 16 to fade back up, and a 1,500-refresh hold plus the remaining boundary tick. Each fade subtracts brightness separately from all three ST channels every other refresh. The credits always map ink 1 to ink 0 to hide the red prompt and its border. The PNG export retains the original art.

The four 16-row tip poses occupy BLOOD_M rows 0–63. The resting hand begins at 64 and the shared wrist at 80. Holding a button or speaking raises the tip six pixels. The phase advances by 96 per VBL. Speech has its own press flag so that finishing a line cannot release a physical button.

Maximum upward reach is a **minimum SDL row**. The limits are 12 on the map, 85 in language selection, 91 on the bridge or in normal orbit, 96 in ruined orbit, 100 after landing, 111 in contact 146 in the scanner and 150 during a jump. The map clips the arm to 40 rows. Tremor changes the hit position as well as the drawn pointer.

`present_scene()` saves the composed scene before drawing the pointer. An interrupted transition starts from the last visible composite, avoiding a stale hand or a jump to the original source. Inside rows 15–148 the iris tests `(2*x-319)^2 + (4*(y-81))^2` against four times the squared radius. Radius changes quadratically. The shutter reveals rows symmetrically around row 81 with a four-pixel soft edge. Outside the viewport the interface crossfades. The white ellipse follows the idea of $19b80, extended to cover the corners.

## World, time and consequences

### Creating and moving between sites

A packed coordinate is `(y << 8) | x`, with x in 0–255 and y in 0–127. Bit 15 can mark destruction. The map converts the mouse using `x=clamp(mouseX-32,0,255)` and `y=145-mouseY`. The left readout tracks the mouse. The right readout shows the selected crosshairs. Arrow movement wraps each axis. A jump to zero or the current position fails.

The EmuTOS XBIOS Random stream uses unsigned 32-bit arithmetic. Copy a timer word into both halves of the seed, then advance with `state = state * 0xbb40e62d + 1`. The result is `state >> 8`. The port seeds from wall time unless given a hexadecimal timer word with `--seed`. A replay from $535f535f gives position $26e0, the entire captured site table and next word $096d. The world, contact events and idle timer use the low word. The phrase gate at $19b74 shifts the result another eight bits before comparing. Live portrait opcode 5 reads the same stream. The idle timer counts down during speech, but $18e5a checks it once when control returns to the editor. Redrawing a frame does not advance this stream.

At $16968 generation fills the 64 sites backwards. Shift a random word right by one, retain X from 9 through 247 and require the packed value to be greater than $1400 and at most $7800. A duplicate restarts the **entire** placement pass. The next random word selects starting site `(word & 0x30)/4`, one of 0, 4, 8 or 12.

Each site has two words, **current position** and **home position**. Arrival searches from site 63 down and checks tombstones. An onboard passenger can still match the departure site. Its guard status determines detection during the approach. At touchdown $18c4a detects the passenger, clears the resident via $18b96 and offers unloading without starting a conversation. It also checks the separate destroyed list for empty destinations. Before first contact the starting resident follows the ship to an otherwise empty intact planet, moving both words. Entering contact clears this special behavior. Normal unloading changes only the current word. This is why a script can give two different valid coordinates for one alien.

### Shared story bits

The 256 bytes copied from BLOOD.DIK + $1730 correspond to $62b30 in the running image. Bit b uses byte `b/8` and mask `1 << (b%8)`. This little-end-first bit numbering within a byte differs from the MSB-first dialogue flag planes. The site field begins at bit `100 + 5*site` and can cross a byte boundary.

| Bit or field | Observed use in the port |
|---|---|
| 1–4 | One of four residents within the active dialogue bank |
| 5, 6 | Time bonus eligibility and permission to board |
| 7, 9 | Contact indicators and random events |
| 40–49 | Cleared in sequence by the first ten planet destructions |
| Site +0 and +3 | Alive and present respectively. Both must be set to begin contact |
| Site +1 | Planet intact. Disintegration can clear the alive flag while leaving this bit set. |
| Site +2 | At the wanted planet. Cleared on pickup, restored on unloading at home |
| Site +4 | Scanner markers and heightened probe detection |
| 420 | Small Yoko introduction flag |
| 998 | Distinguishes Duplicate #5 from #1 in their shared slot |
| 999 | Special rescue invitation, reset on contact entry |
| 2039 | Persistent rescue test, the high bit of byte 254 |

Boarding requires an eligible resident, an empty passenger slot, bit 6 and no previous rescue. Pickup latches a bonus of 6000 clock units if bit 5 is set. Disintegration clears site bit 0 and credits the stored bonus. Destruction clears site bits 0, 1 and 4 and marks the current coordinate, or records an empty planet in a 128-word circular list. A second 128-word list remembers successful landings. Destroyed locations cannot be revisited through the landing control.

### Clock and tremor

The native clock converts elapsed seconds modulo a day into a 16-bit word `minutes*100 + secondsWithinMinute`. Thus 01:51 elapsed is 151, two hours is 12000 and an hour of credit is 6000. Subtraction is performed on this representation. It is unsafe to substitute a raw seconds count in script conditions.

The initial deadline is 12000. Through 1500 units late, bit 3 of the lateness periodically suppresses the tremor. Above 2000 units late, horizontal motion grows from one to three pixels and vertical motion from one to two. X reverses every 12 steps, Y every four. The native test checks 26 sampled positions from a late restored game. God mode suppresses this motion while elapsed time and dialogue conditions continue.

## Procedural images and travel

### Planet synthesis

The orbit texture and flight terrain both occupy 16 KiB of useful samples. **They are generated separately.** The scanner enlarges the orbital texture. The landing background uses the final probe rows.

The generator at $1a8b6 splits a 32-bit state into high and low words. Let swap exchange the two 16-bit halves of a 32-bit product. With unsigned wraparound the update is

```text
state = lo * $e62d + swap(hi * $e62d) + swap(lo * $bb40) + 1
sample = (state >> 2) & $ffff
```

Keeping both halves of each swapped product matters. Planet generation starts from the packed position. The first draw selects a color ramp, the second selects distortion parameters and the sixth selects a grid interval of 64, 32, 16 or 8. The texture has 256 rows of 64 samples plus scratch space for wrapping.

1. Seed coarse samples. Fill the edges and then the interior in successively finer horizontal and vertical passes.
2. At each midpoint average the endpoints. Advance a 16-bit noise word by multiplying by the position and adding one. Add its signed low byte shifted down by the subdivision depth, then saturate to 0–255.
3. Preserve a quirk of $1b3f6. After a vertical overflow the next midpoint can inherit a high byte of $ff, equivalent to adding −256. The horizontal path clears it.
4. Depending on the distortion word, shear the texture in memory and optionally remap each column's row index modulo 256. The branch at $1b3dc advances the signed displacement once per column. The order and direction of copying affect overlapping samples.

The globe uses integer half-widths derived from a circle, widened by 5/4. It repeats the last width at the equator. For each of 48 longitude offsets it draws mirrored samples around (128,88), reflecting latitude near the poles. The upper three sample bits select the color ramp, with zero remapped to one. Rotation subtracts two from the byte phase per orbit tick. The projected radius grows from 2 to 38.

### Hyperspace and scanner

During a map jump, each star has signed lateral coordinates and a 12-bit initial depth. Depth changes by `-128 + floor((step+1)/2)`. Stars leaving the view are marked for respawn. Perspective uses `scale=$fffff/(z+16)` and fixed-point products around (160,80). The native seed comes from the destination. The ST shares random state across more effects.

The jump uses the 512 colors expanded by $1a5c6 at $1d234, separately from the destruction palette. Twelve sweeps from $19c02 draw progressively smaller arcs. The stroke routine mirrors octants and halves vertical displacement as at $19ce4. The renderer caches the 4-bit ink at each pixel. Each scanline selects 16 colors from the travel palette according to the mirrored band height and the current phase. Stars appear through ink zero. The position display shows underscores until arrival.

The native sweep maps the observed 1,780 VBL sequence onto 6.375 seconds. Sweep boundaries and the changes in palette speed and direction are approximate. Jump audio changes to approach audio halfway through. At the end the globe grows unless the planet is ruined.

The scanner starts with the orbit longitude. It interpolates along latitude and between adjacent longitudes at 2× or 4× magnification. Every other pixel receives an eight-unit bias before four-bit quantization. The palette is clamped to entries 3–15. Site bit 4 adds two interleaved sets of sixteen candidate marker latitudes. Each 16-column strip draws the part of a pulsing diamond that falls inside it.

### Destruction

At $1acf0 and $1bb34 the important intermediate result is a field of color indices. The port generates two 320 × 124 fields. Each is built from a coarse grid and twenty strips of 16 columns. The preceding strip's edge seeds the next one. Subdivision and checkerboard bias produce the final four-bit values.

The animation uses half-rate phase steps. It recolors the globe for 32 steps, sweeps the first field twice for 100 steps each, then changes fields for a cooling pass and a reverse sweep. Only the palette needs to move. The native seed, flash and phase boundaries remain approximate. The final state is ruined orbit, including when the player skips the effect.

## Probe flight and touchdown

### Terrain ring and path

`heights[16][1024]` stores lateral height profiles in a ring. The current row is `front`. A separate 256 × 127 buffer holds the terrain projection. Each row has a lateral camera track in 1/512-sample units. Some 512-byte ridge operations cross a row boundary, so they wrap around the full 16 KiB buffer.

Launch chooses five terrain functions from a state seeded with `$70000 + position`. A separate 16-bit sequence at $1c6de starts at $1234 on cold boot and advances by `seed = seed*$3171 - 1` modulo 65536. The five choices control four progress regions and the canyon. Midpoint perturbations can use signed, biased, incremental or constant values. The last subdivision pass interpolates without further noise.

Several values survive a launch. The landing interpolation at $1cd1e advances the same random word used for ridges. Repeating a coordinate can therefore produce a different canyon. The final light ray retains its fractional height at $1ce8a across landscapes because $1cd96 clears only its integer half. Resetting that fraction changed the second landing hash from the Atari value $927684e8 to $423e8abf despite an identical flight and terrain.

The launch code at $1bcae and $1bd54 clears just the integer half of the heading. The first steering calculation at $1cb1a uses the previous horizontal input at $1c2c8. With a cold start this means X = 48. A prior heading of $ffd41000 and X = 48 gave $fffe5800 at the next manual handoff. The detection pulse at $17a80 also survives while $1ca6c resets the counter. This explains the 45 or 46 warning ticks observed after guarded descents.

* **Descent** starts at altitude 1008 and speed 22. Altitude falls by 12 per update until the manual handoff near 256.
* **Ridges** are generated around the predicted track. Progress advances by `4*(64-abs(turn))` on generated approach rows. Steering can therefore change the number of rows before the entrance.
* **Entrance** begins at progress 32768. At $1c78a the track is centred by replacing the integer word, retaining the fractional steering offset. The opening narrows from width parameter 112 toward 32 in steps of eight. Each entrance row shares the 512-sample floor clamp at $1c9ba.
* **Canyon** uses a 16-entry slope sequence, randomized straight stretches and lateral bounds. It carves a low floor between high walls, subdivides the edges and clamps low samples to 28. Only the held-slope path at $1c8bc tests the lateral bounds. It adjusts an overshoot by two samples and changes the next bend. After 128 canyon rows the next generator check marks the goal and falls through $1c956 to generate a final ridge. Its random draws affect the landing even when the ridge lies beyond the viewport.

Revisit enters manual control at altitude 34 and speed 1 with ten canyon rows already generated. `--skip-flight` generates rows to the goal, centers the track and prepares the landing. It bypasses player steering, damage and detection, so it cannot validate an actual flown route.

### Physics, visibility and loss

`fly_probe()` first subtracts speed from distance. At a row crossing it averages two adjacent terrain samples. Outside descent, a collision occurs if that average plus one exceeds altitude. A hit increments damage, stops the probe and resets distance to eight. A clear crossing generates another row and adds 50 to distance. The player must accelerate again after a hit.

The code records the camera and projects before applying the next controls. Steering adds progressively larger offsets to thirteen rows using the previous aim. Speed one quarters the turning rate. Vertical control retains eighths of a height unit through the clamp and then adds three units of lift. Changing the update order alters both the horizon and the first collision.

The IKBD handler at $1799c latches the buttons. Bit 0 adds one to speed and bit 2 subtracts one, bounded to 0–22. In a Hatari left double-click trace, $17775 alternated $04 and $08 while speed at $1c2ba fell from 22 to 20. SDL samples held buttons at simulation ticks and buffers a short tap until the next tick.

Projection walks near to far and maintains the highest visible point in each screen column. Near segments span multiple pixels and need slope interpolation. Far samples can fall into the same column, so the renderer skips samples until the projected column changes. Intermediate display frames interpolate the camera and project the same rows again. They consume no terrain randomness. The HUD can follow the latest mouse position independently.

On guarded planets, high samples at altitude 160 or above count toward detection. The native exposure counter arms the alarm at 17 modulo 18. While armed, the warning grows if altitude exceeds 240 or speed exceeds `6 + floor(altitude/8)`. Otherwise it shrinks. Reaching 128 forces damage to eight, the loss threshold. Loss fills two planes with 2,017 duplicated noise words per image. The unfilled tail stays black.

### Landing

A successful flight records the location before attempting contact. The renderer freezes ten profiles and interpolates 350 slices across the nine pairs. The fixed-point projection is shared with the wireframe renderer. A column horizon masks hidden ground. The shadow pass at $1cd58–$1ce94 scans from right to left with six fixed-point slope thresholds. It applies the water cutoff and clears the sky along the projected silhouette before caching the landscape. Flight and contact share the same viewport rails and shutters.

At $1cbaa the original draws the wireframe down to depth two. The shaded terrain overwrites most of it. The sky mask at $1cc64 starts one column before the projected silhouette, leaving a few blue wireframe pixels in gaps. Starting from a blank buffer caused the previous 17-pixel discrepancy on a forced landing. The port now projects the last wireframe before the shading pass. Across the seven complete flights this accounts for one to seven surviving pixels per view. The optional skip uses the canyon centre and altitude 128, with no preceding wireframe.

## UPCOM and the dialogue interpreter

There are three different operations a developer might call dialogue. `matches()` finds contiguous token IDs for the vocabulary viewer. `exchange()` previews marked input in order and strips hidden tokens. **Only `contact_reply()` executes the encounter**, including persistent conditions, random choices and world changes. A successful search in the viewer says nothing about reachability in play.

### Binary layout of BLOOD.DIK

All offsets in this section are hexadecimal file offsets. Multi-byte integers are big-endian.

| Offset | Meaning |
|---|---|
| $0000, $0790, $0f30 | Three vocabulary blocks. Each 16-byte entry starts with a flag byte, followed by its label. |
| $0f24, $0f28 | 32-bit auxiliary length and record stream length |
| $1730 | Initial 256-byte story table |
| $1830 | Sixteen 32-byte directory entries. The reader takes 14 name bytes, relative record and auxiliary offsets at +16 and +20 decimal, then two 16-bit spans at +24 and +26. |
| $1a30 | $987 bytes of auxiliary token flags |
| $23b7 | First record. Each bank ends with a single $ff. |

The header is `kind = byte0 >> 5`, `payloadBytes = byte0 & 31`, followed by one mode byte and exactly that many payload bytes. The next header starts at `offset + 2 + payloadBytes`. For example $a4 at $23cf is a kind 5 record with four payload bytes. Interpreting the low six bits as a length would lose synchronization.

### Inventory of the supplied disk

The counts below come from walking the bank boundaries in the supplied 21,765-byte file. Sites are zero-based in C. A script's coordinate operands use one-based site numbers. The line column counts **all** kind 0 records, including the raw exception. Guards include kinds 4, 5 and 6.

| Bank | Directory name | Start | Sites | Lines | Effects | Guards | Total |
|---:|---|---|---|---:|---:|---:|---:|
| 0 | IZWAL | $23b7 | 0–3 | 346 | 47 | 38 | 431 |
| 1 | BUGGOL | $2d76 | 4–7 | 220 | 34 | 22 | 276 |
| 2 | MIGRAX | $33a7 | 8–11 | 151 | 22 | 25 | 198 |
| 3 | CROOLI ULVE | $3879 | 12–15 | 157 | 29 | 25 | 211 |
| 4 | CROOLI VAREU | $3d8b | 16–19 | 118 | 14 | 14 | 146 |
| 5 | YUKAS | $4117 | 20–23 | 53 | 11 | 9 | 73 |
| 6 | ONDO BELLE | $4283 | 24–27 | 62 | 8 | 6 | 76 |
| 7 | ONDO MOCHE | $4442 | 28–31 | 53 | 7 | 5 | 65 |
| 8 | TRICEPHALS | $45de | 32–35 | 48 | 4 | 4 | 56 |
| 9 | SINOX | $4755 | 36–39 | 127 | 28 | 29 | 184 |
| 10 | ANTENNAS | $4b6d | 40–43 | 26 | 14 | 9 | 49 |
| 11 | TUBULAR BRAI | $4c6a | 44–47 | 50 | 18 | 8 | 76 |
| 12 | TROMPS | $4e22 | 48–51 | 5 | 3 | 3 | 11 |
| 13 | ROBOT HEAD | $4e50 | 52–55 | 97 | 15 | 21 | 133 |
| 14 | KING PAK | $50f8 | 56–59 | 59 | 10 | 8 | 77 |
| 15 | NUMEROS | $52ad | 60–63 | 78 | 17 | 10 | 105 |
| | **Total** | | | **1,650** | **281** | **236** | **2,167** |

The 236 guards consist of 227 ordinary guards, four before-time checks and five at-or-after checks. There are no kinds 1, 3 or 7 in this stream. Of 1,650 line-shaped records, **1,649 decode to candidate lines** containing 6,446 tokens. Those include 12 HOUR operands and 218 coordinate references covering 51 distinct site numbers. These are structural counts, not playthrough coverage.

### Symbols, operands and flag planes

IKON.DTA separates screen order from token identity. The first 120 visible masks start at byte 200 with a 36-byte stride. The preview infers polarity and margins. Token 121 has no dictionary label. The port expands 128 records of 38 bytes and keeps the original and inverse maps. The first two expanded slots are reserved. The public icon index is the expanded slot minus two. Each glyph has 18 rows of 16 bits. The two visible keyboard rows alternate in slot order. The enabled keyboard for a bank is derived from tokens present in that bank plus a range of always-enabled slots.

The editor holds up to eight symbols. The input decoder combines numbers following IDs 1–3. IDs 111–120 represent digits 0–9 and 121 separates coordinate components. In a file record, IDs 1–3 instead consume two operand bytes directly. Each such token consumes **one** position in the flag stream, regardless of its byte length.

Each bank has its own token counter k, continuous across lines. The three flag bytes for a group start at `auxBase + 3*floor(k/8)`. Test `0x80 >> (k%8)` in each plane. A bank with N decoded tokens needs `3*ceil(N/8)` auxiliary bytes.

| Flag | Meaning in the current interpreter |
|---|---|
| 1 | Required in keyword matching |
| 2 | Hidden from the outgoing alien reply |
| 4 | Ignored as a keyword candidate |
| 3 | Both required and hidden, a common way to encode the player's query inside the response |

Mode bits and token flags belong to different layers. An exact match compares the full decoded line including operands. The plane rules for keyword matching do not weaken that test.

### Encounter control flow

At $18c3e the resident must exist and satisfy `(site_status & 9) == 9`. The interpreter chooses bank `resident/4`, sets the corresponding one-of-four selector, clears transient bits including 999, resets used lines for this bank and releases the following first resident. The opening calls the same interpreter with an empty message.

```text
new question -> update random flags -> rewind to bank start -> leading effects
continue     -> resume after previous line and its effects
                |
                v
             inspect next record
                |-- guard group -> enter or skip its body
                |-- rejected line or unclaimed effect -> advance
                +-- accepted line -> mark used -> apply adjacent effects
                                       -> substitute operands -> hide tokens
                                       -> return visible line or keep scanning
end of scan  -> retry eligible unanswered question, compose, or close
```

**Guards, $1996a.** Read signed 16-bit operands. A nonnegative value requires its story bit set, a negative value requires the absolute bit clear. All operands of one guard must pass. Consecutive guards must also all pass. Success at $199e0 advances to the next test via $199f0. Failure at $199c6 latches the failure and $199cc accumulates the remaining mode bits without evaluating more conditions. This affects the MIGRAX pair $354d/$3551 and the SINOX pair $47d0/$47d4. In the latter test, bit 280 was set but the second resident failed the first-resident selector. With the code accepted and bit 7 set, the ST chose $4ab0. The earlier port incorrectly displayed $47dc. Kind 5 requires the current whole minute to be at least the threshold. Kind 6 requires it to be strictly below the threshold. Remaining words test bits. For example $23cf requires minute ≥ 160 and bit 400 set.

Guard modes are combined across the group. On failure $80 ends the search. With $40 the scan skips forward to a guard carrying $20. Otherwise it resumes at the next guard. A passing group executes immediate effects. The nine time-sensitive records start at $23cf, $4154, $4a5e, $4c6a, $4ca4, $4cb2, $4cc0, $53c0 and $53fc.

**Matching, $19a60.** Mode $01 permits reuse. Without it an already selected line is rejected in the encounter. Mode $08 performs a random test, rejecting samples above $8000. Mode $04 requires equal lengths and identical ordered tokens and operands. Otherwise $02 accepts without keywords. The default path requires every unignored flag-1 token and at least one match overall. It searches the entire input for each candidate and does not consume matched positions.

**Effects, $199f6.** A run of kind 2 records immediately after a selected line can change the world before the player sees the line. Positive operands set bits and negative ones clear them. An empty effect requests closure. The resident status is refreshed after changes. The implementation checks mode bit 0 for one-shot effects, but the disk contains 280 mode-zero effects and one mode-$02 effect. No supplied effect exercises that one-shot path.

**Continuation and retries.** A visible response leaves the cursor after its effects. Clicking the blinking globe continues from there. A continuation that exhausts the bank returns to composition. The next unanswered question can get up to seven further searches. On a fresh search, two random samples can toggle bit 9 or set bit 7. World generation, idle timing and responses share the XBIOS stream. Reproducing the same player input alone does not force the same branch.

**Display and speech.** HOUR[0,0] takes the current whole minute. COORDINATE[n,0] reads the home word of site n−1. COORDINATE[0,n] reads its current word. Expansion converts the values to decimal icon slots with a slash between X and Y. The expanded buffer has 16 slots. Speech uses at most the first eight. The native captions resolve localized labels separately.

### Two examples from the disk

**MIGRAX at $33a7.** The payload is `4d 56 70 03 01 00`. The first three tokens are CODE, IZWAL and digit 1, each with flags 3. The last is COORDINATE[1,0]. Keyword mode lets the three input symbols appear in another order. They are required but disappear from the reply. The result gives site zero's home coordinates. The native test deliberately sends digit 1 first. The separate viewer preview requires the marked order.

**Torka at site 27.** ONDO BELLE guard $43eb tests bit 4, the fourth resident selector. The final invitation at $442f is followed by $4434 setting bit 999 and $4438 setting bit 6. The player can board immediately. At $18b82 the special bit changes the pickup outcome. The port sets story bytes 254 and 255 to $ff, frees the passenger slot and raises the deadline to $ffff. The renderer then selects BLOOD_P entry zero. The test in save.c travels directly to site 27, advances the lines, boards and round-trips the state. It bypasses the task of discovering the destination through other conversations.

### Following the clues

For a playable route, see [SOLUTION.md](SOLUTION.md). The test starts with timer seed $5357 and reaches BUGGOL at 101/30. Send CODE INFORMATION HELP ($2d76), then DUPLICATE. Replies $2e97 through $2ea9 give 196/26, 126/57, 15/54 and 111/97. Answer YES as needed and disintegrate each passenger. The coordinate from $533c points back to the first home for the fifth pickup. The $54e3 clue then sends the ship to 149/112 for Torka. The regression decodes the displayed decimal symbols, holds the clock at 01:51 and calls travel and contact directly. The full replay below exercises the same clues through the controls with an advancing clock.

### Replaying the complete native route

Run `make route-test` from the repository root. [The test](tools/route_test.c) replaces SDL's clock and calls the game handlers directly. It selects English, generates the same galaxy, uses the icon slider and transmitter and reads the coordinates from the expanded symbols. The known reply offsets identify which lines contain clues. Every map jump waits out the approach. No gameplay switches, encounter overrides, forced canyon exits or site-table writes are used. The replay simulates input timing without opening the window or playing sound.

| Destination | Flight ticks | Native touchdown clock |
|---|---:|---:|
| BUGGOL 101/30 | 678 | 01:07 |
| Duplicate 1 at 196/26 | 678 | 02:36 |
| Duplicate 2 at 126/57 | 700 | 04:18 |
| Duplicate 3 at 15/54 | 689 | 05:47 |
| Duplicate 4 at 111/97 | 678 | 07:15 |
| Duplicate 5 at 196/26 | 698 | 08:48 |
| Torka 149/112 | 746 | 10:32 |
| Empty 45/67 | 678 | 12:00 |

[Route inputs](tools/route_inputs.txt) were found by an offline search for steering corrections around the canyon bends. The replay reads only the resulting inputs. Each section starts with a packed hexadecimal coordinate, decimal touchdown tick, and three hexadecimal reference hashes for motion, terrain and the landing image. Each following row is a one-based tick and absolute mouse X and Y. The right button stays held. Three zeroes terminate a section.

The separate [cold-start recordings](tools/flight_inputs.txt) exercise one planet per run with `tools/capture.py --scene landing --position 1ac4` or another listed coordinate. This isolated test supplies the terrain coordinate and guard flag and injects the recorded IKBD packets. It never writes the canyon counter. After the 63 descent updates it samples $1bf66 on each manual update. The motion hash folds damage, ring row, distance, speed, high and low heading words and altitude, in that order. The other hashes cover the 16 KiB at $70400 on entry to $1bf94 and the 256 × 128 palette indices at $1bf98, before any portrait. All three use a zero seed and `h = h * 31 + value` modulo 2³². The continuous replay uses the same three checks with its own sequential recordings.

The native route writes `build/route-passenger.cpt` after the first pickup and `build/route-rescue.cpt` after rescue. A branch reloads the passenger, revisits the departure planet, lands on 45/67 and unloads into contact. Reloading the rescue restores the same cockpit, clock and passenger state. The test advances 12 hours to check tremor suppression, then starts a revisit.

### Continuous Atari replay

Run `make atari-route` with Hatari and EmuTOS installed as described under [reference capture](#native-routines-and-reference-capture). The target runs the native test first to produce checkpoint files, then [the Atari driver](tools/atari_route.py) boots one write-protected AUTO copy of the supplied STX. Set `TOS_IMAGE` to override the default ROM path. The driver expects the Pocketsoft memory layout and Hatari debugger output. The reference run used Hatari 2.6.1.

At the first XBIOS Random call the driver sets the EmuTOS 200 Hz clock at $4ba to $5357. It checks the resulting $7df9d0 and all 64 generated site pairs. During play it supplies mouse events at $1792c and flight packets at $17775. It never writes coordinates into the world, changes program flow, injects a saved game or forces a landing. The title key goes through Hatari's event FIFO.

The driver reads each clue from the selected record at $197ca and its outgoing coordinate operand at $19800. On the map, $1a03a moves whichever red bar is nearer the pointer. The driver drags one bar at a time and checks both coordinates before pressing the drive control. The second visit to 196/26 takes 698 ticks, compared with 678 on the first visit.

The six consent, six boarding and five disintegration checkpoints compare the 256 story bytes, position, resident, cached status, passenger, 64 coordinate pairs and deadline. At pickup $18af0 refreshes status after clearing the home bit. Then $18af4 clears the resident and leaves status $1b. After $442f, boarding Torka sets $62c2e and the deadline to $ffff, empties the passenger slot and returns to cockpit controls $021c.

Clock values are reported separately because the input schedules differ. The full-flight test reports differences in the random indicators (bits 7 and 9) without failing on them. In the latest run both builds had $04 at $62b31 after the first pickup. The faster native input schedule produced $f0 at $62b30 after the fourth pickup, where Atari had $70. The separate dialogue replay below checks both bits exactly. The debugger transcript, rescue memory and screenshots are in `build/atari-route/`.

### Replaying the dialogue random stream

The first mismatch in the earlier port was bit 9 when boarding Duplicate 1. Its speech loop calls $16e5a 65 times per animation step. A three-symbol greeting and the final mouth movement therefore advance XBIOS Random 260 times. A private portrait generator left the game stream at the wrong position. An independent source of drift was replaying every missed idle expiry after speech. The original runs its speech routine synchronously and tests the idle timer upon returning.

[The trace reducer](tools/dialogue_trace.py) checks every observed 24-bit return against the EmuTOS sequence after the 78 world-generation calls for this seed. Two uninterrupted captures gave identical [dialogue inputs](tools/dialogue_inputs.txt). The 20,177 calls during contact break down as follows.

| Return address | Use | Calls |
|---|---|---:|
| $16e5e | Portrait descriptor selection | 20,025 |
| $18e66 | Idle delay | 111 |
| $1984a and $19864 | Toggle and alert | 20 |
| $19b74 | Phrase gate | 21 |

Each `visit` row contains the packed destination. Each `line` row stores the number of idle expiries during composition, the eight player slots, expected record offset, eight visible reply slots, first two story bytes, the subsequent idle count and expected 32-bit generator state. Offset zero marks a return to composition. Only the destination, input symbols and event counts drive the native interpreter. The test checks the generator state after all 93 exchanges and the symbols and flags of all 83 visible replies. It varies audio polling and repeated redraws to catch accidental random draws.

`make route-test` runs the recorded dialogue test, the flight route and a separate walkthrough with `--skip-flight`. `make atari-route` additionally generates a fresh trace and replays its events. The matched schedule checks event order and consumption. Exact wall-clock synchronization of audio and animation remains open.

### Controlled dialogue traces

The four encounter scenes force touchdown and seed the resident and prerequisite flags. The game initializes each encounter and chooses the replies. The debugger redirects the transmitter to its continuation path at $195d4 after slot expansion, skipping speech. For a second visit it re-enters $18c3e with the first visit's story table. These checks cover dialogue execution independently of travel and UI timing.

Each visit starts with a zero checksum. For each visible reply, multiply by 31 and add the dictionary offset from $197ca minus $61400. Repeat the multiply and add for each output byte at $19800, including zero coordinate operands. Keep the low 32 bits each time. The native tests use the same offsets and visible token bytes.

* **TROMPS** has a malformed phrase at $4e49 with mode $45 and payload `40 ff fd 58`. With bit 7 clear the failed guard at $4e3e skips its body. The cursor reads the malformed header at $1982a and skips it at $19b40. With bit 7 set the game selects $4e42 and executes the close at $4e47. Neither path sends the malformed line to the matcher at $19a60. Its bytes stay raw.
* **SINOX** with bits 600, 603 and 420 set, bit 103 clear and the four Antennas away from home reaches $4a43. The following effect at $4a49 sets bit 602 before $4a4d closes the session. Bit 602 survives re-entry. The guard at $4a4f then admits $4a55 (ME WANT TELEPORT) and $4a5a sets boarding permission.
* A static scan of signed operands finds 105 distinct story bits read by guards and 69 written by effects, excluding clock thresholds. Of these, 51 are read only and 15 written only **within those two record classes**. Initialization, cockpit actions and site logic also touch the table. These counts do not identify dead code.

### Comparing all 16 dialogue banks

`make atari-banks` runs the native regression suite for the route, boots Pocketsoft in Hatari and compares a fresh set of controlled conversations with the C interpreter. `make test` replays the checked-in observations in [bank_inputs.txt](tools/bank_inputs.txt) without Hatari. The capture covers 41 visits, 80 exchanges and 375 visible lines. [atari_banks.py](tools/atari_banks.py) restores the initial story bytes between visits, enables the selected site, applies signed bit edits and sets local flags M and N. It supplies the clock at each search and skips speech. This isolates the interpreter from travel, input timing and portrait animation. Repeating the 124:59 visit lets the original random stream vary indicator bits 7 and 9.

The initializer at $18c3e exits early for an empty site or the passenger's departure site. For any other resident, $18c54 clears bits 0–29 and 999 **before** checking site bits 0 and 3. A disabled resident therefore clears M and N too. Only a successful check refreshes the cached site status at $18c7c and selects the resident within the bank.

| Minute | Observed change from the preceding second to the threshold |
| --- | --- |
| 125 | Site 44 switches from $4c6e to $4cc6. Before the threshold the teleport question can reach $4caa or $4cb8 depending on the indicators. |
| 160 | With bit 400 set, site 0 adds $23d5 and $23d9 to its reply to PLANET DUPLICATE. |
| 200 | Site 20 answers PLANET KINGPAK with $4136 followed by $4158 and $415c instead of $4174 and $417d. |
| 320 | With bit 410 set, site 62 opens with $5404 instead of $53c8. |
| 350 | With 600, 602 and 603 set and 282 clear, site 36 continues past $4a55 through $4a99 and closes. At 349:59 it returns to composition after $4a55. |

Each `visit` gives the site, decimal clock and signed bit edits terminated by zero. Each `ask` gives the initial random state, zero-terminated input tokens, search count, event count and checksum, final random state, transmitter status, story checksum and visible line count. Each line packs a four-digit dictionary offset and the eight expanded bytes at $18fee in hex. The two checksums use the multiply-by-31 rule above, once per event or story byte. The random state is synchronized separately for each question.

The 2,566 events comprise 102 search starts ($1984a), 1,403 random gates ($19b74), 139 timed comparisons (dictionary offset in A5 relative to $61400) and 922 failed guard groups (mode byte at $197d6 when execution reaches $1990c). All nine timed offsets were observed on both sides of their thresholds. Failed modes include $00, $20, $40, $60, $80 and $a0. A failed $80 guard ends the search without executing a close effect. After the single digit zero, sites 4 and 8 exhaust eight searches and return to composition with status $00. Site 16 finds a match on search eight, sends 15 lines and closes with status $81.

## Portrait animation and transport

BLOOD_P starts with 17 big-endian offset and size pairs relative to byte 136. Entry zero supplies the special cockpit. Actor bank n uses entry n+1. The first eight words of a bank are palette entries. The following offsets are decimal bytes within the bank.

| Offset | Interpretation |
|---|---|
| +20, +36 | Idle and speaking sequence targets, relative to +16 |
| +24, +28 | Normal and alternate composition streams, relative to +16 |
| +32 | Pixel data pointer, relative to +16 |
| +46 | Speech playback period |
| +48 | Base of eight-byte part descriptors |

Each 32-pixel sprite row has one 32-bit coverage mask and three 32-bit color planes. The renderer retains a canvas, stream cursor, saved regions, flip flags, placement-list offset and loop counters. Standalone previews keep a private seed. Live encounters use the shared XBIOS stream and redraw a cached canvas.

At $1702e an update runs one command and continues while the **next** word has its high bit set. The low 15 bits select the operation. For example $8001 draws a part as part of the current update. The native dispatcher bounds each update to 4,096 commands and checks offsets before reading.

| Op | Operand words | Native behavior |
|---:|---:|---|
| 0 | 0 | Jump to idle stream |
| 1 | 1 | Draw descriptor at +48 plus displacement |
| 2 | 1 | Restore a keyed rectangle |
| 3 | 4 | Save a rectangle. Native storage allows two patches up to 64 × 64. |
| 4 | 2 | Toggle mirroring for a range of sprite rows |
| 5 | 2 | Choose a descriptor by adding a masked random value to a base |
| 6 | 1 | Draw one placement from a list and revisit the command until the signed terminator |
| 7 | 3 | Count down and branch relative to the displacement word, then reload on fall-through |
| 8 | 0 | Consumed without a drawing action in the port |
| 9 | 0 | Jump to speaking stream |

During speech the actor advances once for every voiced slot and once more at completion. The port catches up missing slots when polling is late. If idle and speaking pointers coincide, as for BUGGOL and ONDO BELLE, switching modes preserves the cursor. The native test runs both sequences across all banks. A stronger original comparison for BUGGOL checks 2,740 covered pixels in one pose. Transparent background pixels are outside that comparison.

Transfer presentation uses the alternate portrait. The original routines at $18b38 and $17f24 alternate blank and visible slices or cycle seven palette colors during disintegration. The native transfer state retains the actor bank and clock from the start of the operation because the world mutation may already have cleared the passenger. Boarding progressively relights the bridge controls. Unloading re-enters the contact check on the landed scene.

## Sample playback

The audio device produces mono signed 16-bit output at 48 kHz. A playback description holds up to 256 parts. A part specifies a half-open source range, timer period, direction and optional symbol slot. The callback tracks its part index, fractional phase and filtered output.

* **Effects** use the clip ranges recovered from $1cf0c relative to BLOOD_VX at $4b400. Repetition and changing periods produce the two stages of jump sound. The port replaces the active sequence when a new one is submitted.
* **Title** reads the directory and playback commands from BLOOD_H. It translates source addresses relative to $1e080 into offsets in the supplied ETHNICOL.JAR, validates the ranges, follows period and direction changes and loops while the title is active.
* **Speech** uses up to eight expanded slots. For slot s, let `v=s-2`. The two fragment indices are `v >> 2` and `(v >> 2) XOR 31`. Bits 0 and 1 of v independently reverse them. Each fragment starts at `1437*index` and contains 1,024 samples.

The ST Timer A rate is `614400/period`. At 48 kHz a source sample spans `5*period/64` output frames. The callback adds 64 phase units per output frame and carries the remainder across clip boundaries. The source byte loses its bottom two bits. The native renderer maps level linearly and applies a quarter-step smoothing filter. The ST's two PSG volume channels have a different analog response.

The MIGRAX opening at $355e contains three laugh symbols. Six fragments give 6,144 source samples. At period 110 this yields exactly 52,800 output frames, or 1.1 seconds, excluding the contact cue. The source order has a Hatari comparison. Listening quality, PSG response and device latency require separate checks.

### Probe sound

The ST starts the flight mixer at $1bc16 after the launch or revisit samples finish. Each mouse packet updates a list of register/value pairs at $17a82. The code at $17a74 sends that list to the sound chip. The native flight step updates the same parameters under the SDL audio lock, leaving oscillator phase in the callback.

| Source | Recovered behavior |
| --- | --- |
| Channel A | Noise volume is `min(speed,7)`. The low five bits of the complemented speed select noise period 31 at rest through 9 at full throttle. |
| Channel B | Tone period 44. On guarded planets, alternating packets at or above altitude 160 select volume 8. Other packets select zero. The audible pulses start before the sustained warning. |
| Channel C | The program at $1bc3a combines tone period 511, noise period 31 and a descending envelope with period $1fff. A collision starts it alongside the sample sequence. Loss starts it during static and $171de silences the mixer afterward. |

The impact path at $1bef6 returns to the flight mixer after the samples. Touchdown resets the channels at $1cb6c. The native skip and abort paths stop or replace playback. The register checks cover the controlled speed sweep, the first collision, forced touchdown and warning-induced loss. They do not measure analog output. The native oscillator uses a nominal 2 MHz clock, a 17-bit noise register and approximate volume and envelope levels. Pulse durations follow the native flight step.


## Save layout and restoration

The port reads and writes one 4,096-byte BLOOD.CPT in the working directory. The original writer at $183fa copies four bytes, 256 story bytes and 235 longwords from $16aae. This gives 1,200 meaningful bytes at $018 through $4c7 inclusive. The restore routine at $18356 skips the first 24 bytes. Native writes zero unused padding.

| File offset | Data |
|---|---|
| $018, $01a | Ruined flag and planet position |
| $01c–$11b | Story bytes |
| $11c, $120, $124, $126 | Bonus, packed minute/second fields, decimal game clock and deadline |
| $12c–$135 | Writer constants and BCD hours, minutes, seconds starting at $132 |
| $136–$1b5 | 128 opaque bytes preserved on load and save |
| $1b6–$1be | Destruction count, position, resident offset, status, passenger offset |
| $1c0–$2bf | 64 pairs of current and home coordinates |
| $2c0–$3bf | 128 destroyed coordinates |
| $3c0, $3c2, $3c4 | Destruction write offset, landing lookup result, landing write offset |
| $3c6–$4c5 | 128 landing coordinates |
| $4c6 | First encounter offset |

A site reference is four times the zero-based site index, or $ffff for none. Circular list offsets count bytes. The decoder validates position copies, site references, list offsets, home positions and BCD time before installing the new state. The original calls $1afe0 from $1839a after copying the blocks. The port likewise looks up the site and status from the restored position. Hatari recovered site 60 in the route passenger save and 27 in the rescue save, both with status $1b, even though pickup had cleared the resident field in both files. It does not resume a half-entered sentence, active probe, title track, hand position or pending jump. The restored game opens on the bridge.

## Controls and gameplay

Run `./build/blood --help` for all modes. The startup options can be combined in any order with an optional data directory.

- `--seed 5357` selects the walkthrough galaxy. The timer word is hexadecimal, from 0000 to ffff.
- `--skip-intro` bypasses title playback and language selection, starting in orbit in English.
- `--skip-flight` records a successful landing on launch or revisit. An eligible resident opens contact. An empty site shows the landscape until you click. Map jumps are unaffected.
- `--god-mode` suppresses hand tremor for this run, even after loading a save. It leaves deadlines, story conditions and probe damage intact. The setting is never saved.

### Cockpit and flight

Click or press a key on the title screen to stop the music and show the
language flags. Q toggles audio without leaving the title.
F, E and D select French, English and German. Enter selects English.
Escape quits. The game continues silently if SDL cannot
open an audio device.

The game starts in orbit. Click the left half of the display or right-click
to open the bridge. Right-click on the bridge to return to orbit.
Space also switches views. The hand points at the active control and the
window title describes its function. The following positions are in the
original 320 × 200 screen coordinates.

| View | Control | Position | Key |
|---|---|---|---|
| Bridge | Save or load | 64,164 | F5 / F9 |
| Bridge | Return to planet | 96,176 | Space |
| Bridge | Open map | 126,184 | M |
| Empty landing site | Unload passenger | 16,164 | T |
| Bridge | Disintegrate passenger | 64,132 | X |
| Bridge | Revisit landing | 252,132 | V |
| Map | Jump to destination | 160,164 | Enter |
| Orbit | Launch probe | 188,184 | F |
| Orbit | Destroy planet | 224,176 | D |
| Orbit | Scan planet | 252,164 | S |

Click the map to position the red crosshairs. Each arrow key step moves
one coordinate, wrapping at the edges. Press Enter to jump.
Click the drive in the centre below the map to jump. Right-click to cancel.
The psychedelic sweep lasts about 6.4 seconds. The planet then grows into view over 0.72 seconds.
The ship cannot jump to 0/0 or its current position. M also opens the map
directly from orbit. Click the scanner control again to switch magnification.
Right-click or press Space to leave the scanner. Space aborts a probe flight.

S skips the current jump, destruction sequence or active probe flight.
A skipped flight still records the landing and opens contact when possible.
An empty site stays on the landing view. Skipping destruction leaves the
planet destroyed. In settled orbit S opens the scanner and in the scanner it zooms.

After automatic descent, steer sideways with the mouse. The probe has
upward lift. Hold the sight near y=102 to maintain altitude, above it
to climb or below it to descend. Hold the right button to accelerate or
the left to brake. The wheel or Up and Down also adjust speed.
A collision stops the probe. Climb clear and accelerate to move again.
On guarded planets, reduce altitude and speed if the red warning bars
close in. If the bars meet or you take eight hits, the probe is lost and
the bridge returns after a burst of static.
F restarts the flight. Completing the canyon opens contact if the
current site has a reachable resident. C in orbit is a development shortcut
to the same encounter, using a fresh landscape. Both routes update story
flags and end the initial encounter's ability to follow the ship.

### Talking to an alien

The alien's reply appears on the left of the central globe. Your message
appears on the right. **Click the globe** to advance through the opening
lines. When the globe stops blinking and the title says “Select symbols”,
choose up to eight symbols and click the globe again to send. Enter is the
keyboard equivalent. R replays the spoken reply.

* Captions beside the portrait show the alien's words in white, the
  current spoken symbol in orange and your outgoing message in blue.
  Press L to switch language. Hover over a symbol to read its meaning
  above the keyboard. Dark blue keys are unavailable for this alien.
* Drag the orange slider at the bottom to move through the vocabulary.
  Hold either end control for fine scrolling. The wheel and left/right
  arrow keys also scroll.
* Click an outgoing symbol to position the insertion marker. Click the
  left arrow beside the keyboard or press Backspace to erase.
* Click the triangle below that arrow, right-click or press Space to leave.

With MIGRAX, try CODE, IZWAL and digit 1 for coordinates. To take MIGRAX
aboard, advance through the greeting, select TELEPORT and send it.
When transport becomes available, click the lower-left button near
(16,164) or press T. Launch a probe at an empty planet. After landing,
click the same button to unload and resume contact. T in orbit or on the
bridge is a shortcut to unload at an empty planet. V revisits a recorded
landing, starting directly in the canyon. `--skip-flight`
also skips this flight. D destroys the current planet
and X disintegrates a passenger. Repeat the same click or key within four seconds
to confirm. Right-click skips the destruction animation after confirmation.
These actions change the current game.

### Clock and saves

The cockpit clock shows elapsed minutes followed by two seconds digits.
After two hours the hand starts shaking intermittently. After another
15 minutes it shakes continuously and after 20 minutes the motion grows
stronger. Shaking affects clicks. Keyboard map adjustments remain available.
Disintegrating a passenger who grants a time bonus adds an hour to the
deadline. Bringing Torka aboard after her final invitation opens the
rescue scene and stops the tremor.

In orbit F5 writes a single 4096-byte `BLOOD.CPT` in the working directory
and F9 restores it. Saving replaces the previous slot. The original cockpit
button near (64,164) loads before five minutes and saves thereafter.
The native engine never writes a save into the supplied data directory
when launched from the project root. To try a Pocketsoft save, put a copy
in the working directory and use F9. Keep a backup of the original.

## Research tools

Run `./build/blood --tools` for the vocabulary viewer. Press P for portraits and Tab to return. Left/right select a bank and A switches pose.
S switches animation sequences. F pauses or resumes and N advances a frame.
The alternate pose is static. The 120 ms preview interval is provisional.

Hover over a symbol to see its meaning in the window title. L cycles through
English, German and French. Click symbols to search for a contiguous sequence
in the dialogue banks. Backspace removes one symbol and right click clears.
Left and right step through matches. The top row shows the result and the
second row shows the query. The title gives the bank and hexadecimal file
offset. This is a concordance. Matches do not imply a valid in-game response.

Press Enter in the vocabulary tool to preview marked exchanges. Up/down
changes the bank. For example, in IZWAL select CODE, BUGGOL and digit 1.
The proposed response displays the original coordinates of site 5. Press Enter again to return to
search. The preview requires an exact ordered match of tokens with either
low flag bit set and hides tokens with bit 1 set in the response. This is
a hypothesis. It ignores story state, conditions, priorities and effects.

Run `./build/blood --dump` to print the file offset, bank name, record kind, hexadecimal mode, raw payload and decoded text. Braces mark nonzero token flags. Brackets preserve the two numeric operands before runtime substitution. The exceptional TROMPS line at $4e49 stays raw.

For `./build/blood --portrait`, supply three decimal numbers on standard input, the zero-based bank, update count and sequence (0 idle, 1 speaking). The output format and an example follow below.

## Reproducing the evidence

From the project root, run the native suite and export inspectable intermediate data. The commands below write only to the local build directory apart from the normal executable build.

```sh
make test
mkdir -p build
./build/blood --dump > build/dialogue.txt
./build/blood --icons > build/icons.bin
printf '29ba\n' | ./build/blood --terrain > build/terrain.bin
printf '1 141 0\n' | ./build/blood --portrait > build/buggol.argb
wc -l build/dialogue.txt
wc -c build/icons.bin build/terrain.bin build/buggol.argb
```

Expected sizes for this disk are 2,167 text lines and 5,120, 16,384 and 256,000 bytes respectively. The portrait export is native-endian ARGB8888 with zero for untouched pixels. The terrain example packs Y=41 and X=186. The world replay mode accepts hexadecimal random words on standard input. It requires the same random sequence to reproduce the same starting galaxy.

### Native routines and reference capture

Run `python3 tools/capture.py` from the project root for the baseline in `build/reference`. The [capture script](tools/capture.py) expects the supplied Pocketsoft STX layout. The recorded setup used Hatari 2.6.1, EmuTOS 1.4 and 1 MiB of RAM. Set `TOS_IMAGE` to override the Homebrew ROM location. The desktop leaves too little low RAM for the loader, so the script adds an AUTO directory to a temporary disk copy, boots it write-protected and selects English. Addresses and timings depend on the release and emulator configuration.

Use `python3 tools/capture.py --scene NAME` for the scenes below. Output goes to `build/NAME/`. These captures are optional for native play.

| Scene | Check and scope |
|---|---|
| `title` | Trace $16606 and the screen pointer. After the initial credits reload, the alien, credits and alien screens are 1,534 refreshes apart. |
| `terrain` | Compare the 16 KiB fields at $70000 after $1b3e8 for $1522, $1523, $1526, $1530, $1544, $154c and $29ba. |
| `reference` | Replaying 174 random words through `./build/blood --world` reproduced six bytes at $16b4a and 256 at $16b52, including a restart after 53 accepted sites. The icon export matched all 5,120 bytes at $60000. |
| `bridge` | Compare the bridge and map. The bridge and language tests cover full frames. At VBL 10600 use the last drawn pose (126,184), derived from $17938 and $17946, with the palette at $17ff8. Using the pending IKBD packet caused the previous 20-pixel discrepancy. At position $26e0 the native frame hash is 83d30723. |
| `arm` | Read $17940 and $17942 and compare the 32-pixel-wide hand region at VBL 9510–9522, including all four pressed poses. |
| `destroy` | Follow the planet flash and raster sweeps. The framebuffer alone omits mid-frame palette writes. |
| `scanner`, `flight` | Select the relevant cockpit control and record a second snapshot at VBL 10000. |
| `landing --position 1e65` | Replay a complete approach from the route. Other positions are 1ac4, 397e, 360f, 616f, 7095 and 432d. Output goes to `build/landing-POSITION/`. |
| `steering` | Pin position $29ba, enable detection and fix the mouse after descent. Compare 16 KiB of terrain, 120 updates and seven 256 × 127 pre-HUD images. The first collision occurs on manual update 94. |
| `probe-audio` | Set speed 0 through 22 in consecutive IKBD packets, then force touchdown. Check the five PSG writes per packet and flight mixer resets. |
| `probe-loss` | Hold the probe high through detection. Compare ten static images and final checksum 56310c4c. |
| `contact` | Set the canyon counter at $1c736 to −1 at the first $1bf6e check. This exercises landing and the opening exchange while bypassing the remaining flight. XBIOS Random can change the resident. |
| `sinox` | Second resident with the code accepted and bit 7 set. Eight replies starting at $4ab0. |
| `sinox-return` | First resident, 33 replies through $4a43, then 24 through $4a55 after re-entry. |
| `tromps` | Three replies with bit 7 clear, four with it set. Trace header reads, skips and matcher entry for $4e49. |
| `duplicate` | Seed the state after #1–3. Check ten lines for #4, simulate its removal, then check 16 lines for #5. Compare the entire site table before and after. |
| `upcom` | Advance six MIGRAX replies, drag the slider, enter two symbols, insert a digit and erase it. The 320 × 94 panel including the hand gives 7828aaf7 and c92f4acf for the opening globe states and 4102a53a after editing. |
| `portrait` | Count BUGGOL updates through VBL 13000, then render the same count natively. One capture matched 2,740 covered pixels at update 141. Native tests exercise both sequences of all 16 banks through 420 updates. |
| `transfer`, `disintegrate` | Pick up MIGRAX and either revisit and unload or disintegrate. Flight completion is forced at $1bf6e. The transfer control remained active for 98 frames after unloading. Tests include full MIGRAX frames and the hand. |
| `voice` | Trace the MIGRAX opening at $17500 and compare 6,144 source indices before analog conversion. |
| `save` | Force the early save branch and capture $1843c in `build/save/original.cpt`. A native round trip reproduced all 1,200 payload bytes. |
| `restore --state BLOOD.CPT` | Inject the buffer at $70000 and resume at $18356, bypassing GEMDOS. The ship, passenger, story, sites and first encounter matched for a native save at 117/92 with MIGRAX aboard. |

A restored rescue fixture with words $11a and $126 set to $ffff matched a full frame at VBL 11000. The position was 186/41, the clock showed 1:15, the hand was at 88/164 and the checksum was f6774943. The severe tremor fixture uses a zero deadline and checks 26 consecutive VBLs.

A native regression checksum protects against changes to the port. A reference comparison needs a specified original state, input sequence, time and region. For example, $197ca points at $6495e in one MIGRAX capture. Subtract the loaded dictionary base $61400 to get file offset $355e. The raw reply at $19800 begins `40 40 40 00`. This compares the selected record and reply independently of caption rendering, icon layout or speech.

### Pocketsoft routine index

These addresses refer to the captured running image. Some work buffers serve several purposes at different times.

| System | Entry points and data |
|---|---|
| World | $16968–$169d0 generates sites. $1afe0 finds a site and $16a50 reads its status. Contact releases the starting resident by writing −1 to $16e58. |
| Controls | $187e2 holds hit regions, $17e02 the enabled mask. $186e0 and $16ede draw buttons and the sliding panel. $17422 advances the tip, $18590 draws the wrist. |
| Clock | $1783c converts time, $178d8 checks the deadline and $1744e moves the hand. |
| Navigation | $19e46 and $19ebe place crosshairs, $19ffc processes keys and $1a1ca validates jumps. $1a328 and $1a392 sweep raster colors. |
| Planet | $1b1ec fills the grid. At 186/41 all 16,384 bytes matched $70000. $1abea and $1b0c8 project the globe using tables at $1aa2a and $1ac78. $1a920 projects stars. |
| Scanner | $1b5f6 and $1b65c magnify terrain. $1b518 seeds markers. |
| Probe | $1bc54 selects terrain functions, $1c9d0 generates ridges and $1c794–$1c954 shapes the canyon. $1c274 steers, $1be6a checks collisions and $1c3f0 projects slopes. $1bddc enters revisit, $1bfd2 draws static and $1cb6c–$1cd52 builds the landing. |
| UPCOM | $17ac4 expands icons and $18d00 enables vocabulary. $1883c dispatches clicks, $1943c selects slots, $19474 moves the slider, $191ca inserts, $19188 erases and $18e28 toggles the globe. |
| Interpreter | $18c54 resets flags. $19846 handles random events, $19898 scans records and $19936 controls retries. $19646 hides tokens and $19692–$19744 expands numbers. |
| Transport | $18aa0 boards, $18bc2 unloads and $18908 disintegrates. $18980 selects the rescue cockpit. $1ad90 marks destroyed planets. |
| Sound | All 46,905 BLOOD_VX bytes matched $4b400. $174de consumes six-bit levels, $192ae reads the actor period and $192ec sequences fragments. |
