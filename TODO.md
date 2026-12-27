# Captain Blood — remaining work

Both the native game and the original Atari executable reach Torka and continue to an empty landing. Run `make atari-route` to repeat the [continuous replay](ENGINE.md#continuous-atari-replay). The [dialogue replay](ENGINE.md#replaying-the-dialogue-random-stream) now verifies all seven route visits with recorded idle counts. The remaining comparisons include off-route conversations, real-time audio and animation timing, and late-game branches.

This checklist contains story spoilers. See [ENGINE.md](ENGINE.md) for the architecture, recovered addresses and current evidence. Use the [Pocketsoft capture instructions](ENGINE.md#native-routines-and-reference-capture) to resolve differences between releases. Hatari is an offline reference tool. The native game must continue to run without it or BLOOD.PRG.

**Fix** marks a known gap or approximation. **Verify** means the behavior exists but needs comparison. **Investigate** means the original behavior is still uncertain. For each discrepancy, record the starting state, inputs, first divergent result and reference scene. Add a regression test when fixing it.

## Verified in the latest pass

- [x] Follow all six clues through the native map, full flights and UPCOM. Board and disintegrate five Duplicates, reach $442f, board Torka and check bits 999 and 6.
- [x] Compare seven uninterrupted flight traces in Hatari through the final bend. All 4,336 manual updates, 114,688 terrain bytes and 229,376 landing pixels match.
- [x] Check natural empty landings, passenger return and unloading into contact. Reload rescue, compare the cockpit, check the hand after 12 hours and start a revisit. Both route saves were also accepted by the Atari restore routine.
- [x] Reproduce the alternating title pages and stepped fades. Keep the red prompt hidden as requested.
- [x] Match the complete VBL 10600 map and hand frame with the last drawn pose and active palette.
- [x] Match seven planetary grids, correct the per-column distortion and keep star respawns consistent when warp frames drop.
- [x] Replay the EmuTOS world generator and next random word. Exercise all 16 dialogue banks, keyword and retry paths, and decode the six destination clues from visible symbols.
- [x] Test first-resident movement, wanted flags, one-shot bonuses and history wraparound. Preserve all 128 opaque save bytes and verify rollback on invalid input.
- [x] Load an original save natively and verify late passenger and rescue fixtures in the original restore routine with `python3 tools/save_compat_test.py`.

## P0 — Prove the game can be completed

- [x] **Replay the entire route on Atari.** One uninterrupted boot followed all six clues, disintegrated five Duplicates, rescued Torka and landed at 45/67. All eight flights matched across 5,041 manual updates, 131,072 terrain bytes and 262,144 landing pixels.
- [x] **Compare 17 story checkpoints.** Check consent, boarding and disintegration against native saves. The first pickup exposed a cached site status bug, now fixed. Bits 7 and 9 are reported separately because the two runs have different idle timings.
- [x] **Compare the full route dialogue.** Verified 83 visible lines, ten returns to composition, both indicator bits and all 20,177 XBIOS draws. Fixed the first pickup discrepancy by sharing the portrait random stream and handling idle expiry after speech.
- [ ] **Verify the remaining story transitions.** Compare exact clocks during speech, jumps, unloading and destruction. Extend the recorded dialogue checks to those branches.
- [x] **Verify Duplicate #5 in controlled encounters.** The original restores bits 400–403, sets 998 and preserves both position words. The native test follows the $533c clue back to #5 and the $54e3 clue to Torka. Both clues now also appear in the continuous Atari replay.
- [x] **Verify rescue and continued play on Atari.** Check $442f, boarding, passenger release, the special cockpit, the removed deadline and the next jump and landing.
- [ ] **Compare long-term rescue behavior.** Check tremor cessation after prolonged idle time, available actions and a manual revisit on Atari. Compare cockpit pixels with the native rescue at the same hand pose.

## P1 — Dialogue and world state

Work in [contact.c](src/contact.c), [dialogue.c](src/dialogue.c), [world.c](src/world.c) and [clock.c](src/clock.c). The [script comparison](ENGINE.md#comparing-the-references-with-pocketsoft) already covers all 2,167 records. The remaining questions concern execution.

- [x] **Compare all 16 banks under controlled conditions.** [The Atari replay](ENGINE.md#comparing-all-16-dialogue-banks) matches 41 visits, 80 exchanges and 375 visible lines, including continuations, missing and reordered keywords, expanded slots and story checksums.
- [ ] **Verify off-route conversations in ordinary play.** Reach the remaining residents through travel, repeat visits with persistent state and check departures. Record exact, optional-keyword and hidden-token matches through the UPCOM editor.
- [x] **Trace TROMPS.** With bit 7 clear the cursor skips $4e49. With it set the close at $4e47 stops the search. Neither branch matches the malformed line.
- [x] **Verify SINOX.** A controlled return after $4a49 preserves bit 602, reaches $4a55 and enables pickup. The second resident also exposed a consecutive guard bug, now fixed. See [controlled dialogue traces](ENGINE.md#controlled-dialogue-traces).
- [x] **Compare failed guards and retries.** Matched 922 failed guard groups and 1,403 random gates in sequence. Verified both eighth-search success and exhaustion, including return to composition versus an explicit close.
- [x] **Compare all nine timed guards and session reset.** Captured both sides of minutes 125, 160, 200, 320 and 350 with a supplied clock and M and N preloaded. Fixed the reset order for unavailable residents. Natural clock progression during speech remains under P0.
- [x] **Verify random consumption in live play.** Two uninterrupted captures gave identical schedules across seven visits. The matched native replay checks all 93 exchange boundaries.
- [ ] **Compare real-time contact timing.** Measure speech start and end, first idle expiry and hand motion against Atari VBL timings without supplying recorded idle counts.
- [ ] **Verify location and destruction rules.** Test the following first resident, moving a passenger home and elsewhere, wanted versus actual coordinate clues, occupied and empty destroyed planets, the first ten destruction flags and wraparound in both 128-entry histories.
- [ ] **Verify clock consequences.** Compare intermittent and severe tremor, input restrictions, disintegration credits, repeated bonuses and clock rollover. Check that god mode leaves timed story conditions active.

## P1 — Probe, landing and audio

- [ ] **Verify flight beyond the existing steering trace** in [flight.c](src/flight.c). Compare full HUD frames, steering, detection, collision recovery, speed limits and late bends on several terrain types. Include loss and manual revisit.
- [ ] **Compare the presentation around landing.** Check the last HUD frame, transition to the matched landscape and first portrait. Test the centred skip-flight view separately.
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
- [x] **Run the release regression suite on macOS.** Native tests, the reference script comparison, ASan and UBSan, eight switch combinations with dummy SDL, the full route without skips and a separate fast walkthrough passed. See [the dialogue timing comparison](ENGINE.md#replaying-the-dialogue-random-stream).

## Checks to run while working

```sh
make test
python3 tools/compare_scripts.py
```

`make test` includes the native route, fast walkthrough, recorded dialogue replay, native regressions and dummy-SDL smoke tests. The Python comparison uses the saved All Scripts HTML in `ref/`. Run `make atari-route` for fresh original-executable evidence.

Keep captions, keyboard shortcuts, confirmation prompts, smoother flight presentation, the extended warp and the optional switches. Support for other disk editions and physical floppy handling can be tracked separately from Pocketsoft completion.
