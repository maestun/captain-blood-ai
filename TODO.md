# Captain Blood — remaining work

The target is a complete native C11/SDL2 game using the supplied Pocketsoft Atari ST data. **The next milestone is a fresh game played through to Torka’s rescue using ordinary controls.** The native test now follows the six clues from BUGGOL to Torka, but bypasses the map controls and flight. Several reference captures also bypass the canyon. Those tests cover individual scenes but leave the route between them unproven.

This checklist contains story spoilers. See [ENGINE.md](ENGINE.md) for the architecture, recovered addresses and current evidence. Use the [Pocketsoft capture instructions](ENGINE.md#native-routines-and-reference-capture) to resolve differences between releases. Hatari is an offline reference tool. The native game must continue to run without it or BLOOD.PRG.

**Fix** marks a known gap or approximation. **Verify** means the behavior exists but needs comparison. **Investigate** means the original behavior is still uncertain. For each discrepancy, record the starting state, inputs, first divergent result and reference scene. Add a regression test when fixing it.

## Verified in the latest pass

- [x] Reproduce the alternating title pages and stepped fades. Keep the red prompt hidden as requested.
- [x] Match the complete VBL 10600 map and hand frame with the last drawn pose and active palette.
- [x] Match seven planetary grids, correct the per-column distortion and keep star respawns consistent when warp frames drop.
- [x] Replay the EmuTOS world generator and next random word. Exercise all 16 dialogue banks, keyword and retry paths, and decode the six destination clues from visible symbols.
- [x] Test first-resident movement, wanted flags, one-shot bonuses and history wraparound. Preserve all 128 opaque save bytes and verify rollback on invalid input.
- [x] Load an original save natively and verify late passenger and rescue fixtures in the original restore routine with `python3 tools/save_compat_test.py`.

## P0 — Prove the game can be completed

- [ ] **Verify the full route.** Start both versions with matching site pairs and recorded random inputs. Follow clues in play, fly the approaches, handle the duplicates and reach Torka without direct site selection, patched state, forced landings or gameplay switches. Save a reproducible route with checkpoints.
- [ ] **Verify each story transition.** After a conversation, jump, pickup, unload, disintegration or destruction, compare the selected dialogue offset, visible symbols, changed story bits, resident, passenger, clock, deadline and affected site coordinates. Turn the first divergence into a small test before continuing.
- [x] **Verify Duplicate #5 in controlled encounters.** The original restores bits 400–403, sets 998 and preserves both position words. The native test follows the $533c clue back to #5 and the $54e3 clue to Torka. The ordinary route remains open above.
- [ ] **Verify rescue and what follows.** Reach the invitation at $442f through play. Check bits 999 and 6, boarding, passenger release, the special cockpit, tremor cessation and the next available actions. Compare the sequence after saving and restoring.
- [ ] **Verify uninterrupted flight to contact.** Fly from launch through the final bend to an inhabited world, an empty world and a guarded world. Leave the original canyon counter untouched. Check that landing history, contact, unloading and revisit become available at the same points.

## P1 — Dialogue and world state

Work in [contact.c](src/contact.c), [dialogue.c](src/dialogue.c), [world.c](src/world.c) and [clock.c](src/clock.c). The [script comparison](ENGINE.md#comparing-the-references-with-pocketsoft) already covers all 2,167 records. The remaining questions concern execution.

- [ ] **Verify all 16 banks in play.** Record representative greetings, valid and unanswered questions, continuations, repeated visits and departures. Include exact, required-keyword, optional-keyword and hidden-token matches. Compare outgoing slots and side effects.
- [x] **Trace TROMPS.** With bit 7 clear the cursor skips $4e49. With it set the close at $4e47 stops the search. Neither branch matches the malformed line.
- [x] **Verify SINOX.** A controlled return after $4a49 preserves bit 602, reaches $4a55 and enables pickup. The second resident also exposed a consecutive guard bug, now fixed. See [controlled dialogue traces](ENGINE.md#controlled-dialogue-traces).
- [ ] **Investigate failed guards and retries.** Distinguish a failed mode-$80 guard from an empty close effect. Compare branching across $40/$20 boundaries, random skips, retry counts and the return to composition.
- [ ] **Verify time and session boundaries in live encounters.** The nine time predicates and the big-endian session reset have unit tests. Compare actual lines on either side of minutes 125, 160, 200, 320 and 350. Re-enter IZWAL and TUBULAR-BRAIN after setting local flags M and N.
- [ ] **Verify random consumption in live play.** Compare encounter idle expiry, speech and input timing against XBIOS calls through an entire visit.
- [ ] **Verify location and destruction rules.** Test the following first resident, moving a passenger home and elsewhere, wanted versus actual coordinate clues, occupied and empty destroyed planets, the first ten destruction flags and wraparound in both 128-entry histories.
- [ ] **Verify clock consequences.** Compare intermittent and severe tremor, input restrictions, disintegration credits, repeated bonuses and clock rollover. Check that god mode leaves timed story conditions active.

## P1 — Probe, landing and audio

- [ ] **Verify flight beyond the existing steering trace** in [flight.c](src/flight.c). Compare full HUD frames, steering, detection, collision recovery, speed limits and late bends on several terrain types. Include loss and manual revisit.
- [ ] **Verify natural landings on several planets.** Compare the last flight frame, landed backdrop and first portrait at the same camera position. Check whether the 17 differing sky pixels in the forced Hatari landing persist after an ordinary descent. Test the centred skip-flight view separately.
- [x] **Restore continuous probe sound.** The `probe-audio`, `steering` and `probe-loss` captures check the speed mapping, detection pulses and mixer changes. See [Probe sound](ENGINE.md#probe-sound).
- [ ] **Compare probe audio timing.** Measure the first audible engine packet, pulse spacing, collision recovery and loss decay against rendered ST audio. Check manual revisit, natural touchdown and abort separately.
- [ ] **Verify audio playback.** Compare the title loop and exit, jump cue changes, cockpit announcements, transfer effects and speech interruption. Check per-race pitch, reversed fragments and synchronization with the highlighted symbol and portrait.
- [ ] **Fix the approximate PSG response.** Compare captured output levels with the native linear conversion and smoothing. Preserve the verified source sample order and duration.

## P2 — Visual and input fidelity

- [ ] **Verify startup.** Compare an uninterrupted boot, title flash, language selection and first orbit. Test all three language choices.
- [ ] **Verify additional map input cases.** Check clipping, cursor acceleration, mouse selection at map edges and hit positions while pressed, speaking and shaking.
- [ ] **Verify orbit and scanner** in [planet.c](src/planet.c). Check globe pixels, longitude, scanner zoom, dithering and marker timing.
- [ ] **Fix remaining travel and destruction effects.** Compare star trajectories, per-row palette changes, the initial planet flash, both wave fields and the cooling sweep. Compare equal animation phases so the deliberately longer 6.375-second warp is preserved.
- [ ] **Verify screen changes** in [main.c](src/main.c). Compare iris and shutter boundaries, panel motion, button activation and interrupted transitions. Check for stale frames or duplicate pointers during rapid input.
- [ ] **Verify icon rendering.** Check mask polarity, margins and disabled slots against the original UPCOM panel across all three languages.
- [ ] **Verify portrait and transfer sequences** in [resources.c](src/resources.c). Extend original-frame comparisons beyond BUGGOL and MIGRAX. Cover idle and speaking streams, random parts, alternate poses, boarding, unloading and disintegration.

## P2 — Saves and release checks

- [ ] **Investigate opaque save fields** in [save.c](src/save.c). Compare bytes $136–$1b5 across controlled saves and identify which affect later play. Preserve unknown bytes on round trips.
- [ ] **Verify late saves from original gameplay.** Generate a late save on the Atari and resume natively. Include a relocated resident, a passenger with a bonus, destroyed sites, wrapped histories and rescue. Compare the next action as well as the saved bytes.
- [ ] **Verify a clean build and play session** on macOS, Linux and Windows with SDL2. Check missing or incompatible data, audio-device failure, window resizing, focus changes and a writable save location.
- [ ] **Run the release regression suite.** Run the commands below, sanitizer builds and smoke tests with each switch alone and in combination. Repeat the ordinary full route with all switches off. Record intentional differences in [ENGINE.md](ENGINE.md#compatibility-evidence).

## Checks to run while working

```sh
make test
python3 tools/compare_scripts.py
```

The first command builds the native game and runs regression and dummy-SDL smoke tests. The second requires the saved All Scripts HTML in `ref/` and checks the decoded data. Neither command plays the full game.

Keep captions, keyboard shortcuts, confirmation prompts, smoother flight presentation, the extended warp and the optional switches. Support for other disk editions and physical floppy handling can be tracked separately from Pocketsoft completion.
