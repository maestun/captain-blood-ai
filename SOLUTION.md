# Captain Blood walkthrough

**Spoilers for the Pocketsoft Atari ST release.** This is the route we played through in both the native engine and Hatari. Your goal is to find and disintegrate five Duplicates of Blood, then rescue Torka.

## Start in the tested galaxy

From the repository root, run

```sh
make
./build/blood --seed 5357
```

Select English. You should start at **101/30**. The first number is X and the second is Y. The game normally generates a fresh galaxy, so the numbers below apply only to this seed. If you have a different starting alien, the opening conversation can also change.

For a faster playthrough, add `--skip-intro --skip-flight`. You can also press **S** during a jump or flight to finish it immediately. In settled orbit S opens the scanner.

## Get the four leads

1. Press **F** to launch the probe. After the automatic descent, steer through the canyon with the mouse. Hold the right button to accelerate. If you hit the ground, climb and accelerate again.
2. On landing, talk to **BUGGOL**. Click the blinking globe or press **Enter** until you can compose a message.
3. Scroll the symbol strip with the wheel or orange slider. Hover to check each word. Select **CODE → INFORMATION → HELP** as a single message, then press **Enter**. Advance through the replies.
4. Send **DUPLICATE** by itself. Write down all four coordinate pairs in order. Press **Space** to leave once the clues are complete.

## Collect the Duplicates

Press **M**, click near the destination, then use the arrow keys to adjust the red bars one unit at a time. Check both numbers before pressing **Enter** to jump. Once in orbit, launch with **F**.

At each stop, advance the conversation until the transport control lights up. If the alien waits for a question, send **YES**. Press **T** to bring the Duplicate aboard. Back on the bridge, press **X** twice within four seconds to disintegrate the passenger. Do this before leaving for the next stop. **D destroys the planet.** Leave the planet intact, especially the first one.

| Stop | X/Y | What to watch for |
|---|---|---|
| Duplicate 1 | **196/26** | Send YES. Among the replies is the address for the fifth pickup. Keep the last pair, 196/26, for later. |
| Duplicate 2 | **126/57** | If transport stays dark after the replies, send YES again. The final response can be skipped at random. |
| Duplicate 3 | **15/54** | Advance the replies and send YES if prompted. |
| Duplicate 4 | **111/97** | Finish this pickup and disintegrate the passenger before returning to the first world. |
| Duplicate 5 | **196/26** | The first world now has another Duplicate. Record **149/112** during the conversation, then transport and disintegrate this last Duplicate. |

The return to 196/26 is deliberate. Expect a different canyon on the second approach. Save with **F5** on the bridge if you want a checkpoint. This overwrites the single save file.

## Rescue Torka

Jump to **149/112**, launch the probe and follow Torka's conversation until she invites you to take her aboard. Press **T**. The ship returns to a different cockpit with Torka visible on the left. **Do not disintegrate her.** The rescue removes Blood's deadline and frees the passenger slot.

You can keep exploring. The test flew to the empty planet **45/67** afterwards to verify that travel still works. That trip is optional.

For the script offsets, recorded controls and automated checks, see [the engine report](ENGINE.md#continuous-atari-replay).
