# Test sharing with one guest

Use a single-player game that reads native Steam Input actions. Allow about three minutes. The goal is for each of you to move the same menu selection with your own controller.

## Check an ordinary launch first

Start the game normally and open Multitap after it reaches the menu. In **Separate**, run **Settings → Test controllers → Test for 15 s**. Return to the game and move the host pad. Repeat with a permitted guest when available. Compare the displayed slot with **Controller order**. A lit lamp confirms Steam reported activity to Multitap. Check who moved the menu independently. This baseline needs no launch option or virtual controller.

## Compare with the adapter in Separate

1. Set up the [launch adapter](control.md#launch-adapter), connect your pad and launch the game in **Separate**. Keep your usual Proton version and controller order. Avoid the experimental first-controller command during play. It has left the game paused.
2. Invite one guest with one pad. Enable only their gamepad and wait for the colored key to settle. Resolve any **Check input** warning in Steam first.
3. Pick a vertical menu. Start away from either end and avoid confirming anything. Tap Down once, then ask the guest to tap Up while you stay hands off. Note who moved the selection and how smoothly. If neither did, [check Steam](diagnostics.md) first.

## Pass control without sharing

Open **Settings → Controller order**. If a working pad has [No slot](diagnostics.md#give-a-working-controller-a-steam-slot), check its Steam layout before testing the swap. Choose **Make first** on the second pad, repeat the solo taps and choose **Undo**. Check both the slot numbers and who moved the menu. This test works on a normal launch without an adapter.

With the launch adapter, try **Game control → Give control** on the second pad. Only that pad should move player one. Choose **Take back** and confirm the original pad controls the menu again. This check also works when Steam reports **No slot**.

## Check both pads together

Choose **Shared → Share controller** and refocus the game. In **Settings → Test controllers**, check the host and guest slots. A guest listed twice may be sending two controllers. [Resolve blocked or unidentified pads](control.md#find-a-missing-controller) before continuing.

Choose **Test for 15 s**. Leave Settings open behind the game. **Back** and **Done** cancel the test.

| Seconds | Action | Expected result |
| --- | --- | --- |
| 0–3 | Focus the game. Center both sticks. | The selection stays still. |
| 3–6 | Host taps Down once. | One step down. |
| 6–9 | Guest taps Up once. Host stays hands off. | One step back up. |
| 9–12 | Both hold Up together for one second. | Movement in the same direction. Repeat speed varies by menu. |
| 12–15 | Both release. Wait for the timer. | Movement stops. |

**Save the result before changing permissions, order or mode.** With one pad per person, look for **2 of 2 detected · 2 at once**. **Applied** on the guest’s row means the adapter returned a changed action to the game. The guest’s solo step checks that the menu responded.

For a compact record, run this from the repository root.

```sh
bin/multitap status | jq '{
  guests: [.players[] | {pending, mask, requested, awaiting, unknown}],
  pads: (.gamepad | {live, outputSlot, selected, enabled, handoff, driving, order, check})
}'
```

Expect `enabled: true`, `mask` and `requested` both 1, and `awaiting` and `unknown` both 0.

| Result | Next check |
| --- | --- |
| Missing or incomplete `check` | Wait for completion. Changes to order, permissions or sharing can clear the result. |
| Two detected, `peak` is 1 | Each pad registered. Repeat with a longer overlap. |
| `peak` is 2 but only one person moves the menu | Check focus and record which player moved it and the slot order. |

## Check recovery

- Take turns moving the left stick. Center it before handing over. Check for drift after release.
- Revoke gamepad access. Wait for confirmation, refocus the game and repeat the solo taps. Only the host should move the selection. Restore permission and verify the guest regains control.
- Switch away and back with both pads idle. Check that Shared stays down and the lamp changes while polling is paused. Check for stuck movement and retry the guest tap.
- Choose **Separate → Stop sharing**. The original behavior should return with the guest still connected.

Keep the compact result and note who moved the menu at each stage, any double steps, slow releases, stutter or disconnects. Leave out names and invite links.
