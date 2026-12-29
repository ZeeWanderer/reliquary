# Multitap CLI

Run commands from the repository root. `bin/multitap status` queries the open window. Add `--start` to open it if needed. A normal second launch brings the window forward.

Commands print one JSON object and return a nonzero exit code on failure. Use `players[].ref` from the latest response. A reference expires when the guest joins, leaves or the helper reconnects. Names, Steam account IDs and invitation links stay out of the response.

| Command | Effect |
| --- | --- |
| `status` | Report Steam, guest, permission and controller state. |
| `launcher option` | Check the launcher and print the quoted Steam launch option. |
| `launcher check [DIR]` | Check the launcher and optionally a Proton installation without opening Steam or Multitap. |
| `order` | Refresh `lastSteamOrder` in Separate. Rows list gamepad slots first, followed by any controllers marked `unassigned`. A zero controller number means empty. |
| `order first N` / `order move N M` / `order undo` | After `order`, put Steam slot N first, swap it with slot M or undo the last confirmed move. Slots start at 1. |
| `handoff N` / `handoff off` | Pass player one to controller N in `gamepad.order` or take back control. Requires Separate and the launch adapter. |
| `show` / `retry` / `panel` | Show Multitap, retry the Steam connection or open Steam’s Remote Play panel, creating a group if needed. |
| `input REF gamepad\|keyboard\|mouse on\|off` | Request a permission change for one guest. |
| `test-pads on` / `test-pads off` | Start a 15-second activity check or stop it early. |
| `share next` | Wait for the next Steam game’s launch adapter. |
| `share next-live` | Also allow a temporary Xbox pad for this launch if the game has no adapter. |
| `share on` / `share off` | Enable the configured adapter or cancel pending or active sharing. |
| `share attach` | Try [sharing the existing first controller](#first-controller-experimental) in a running game. |
| `share live` | Try a [temporary controller](#live-controller-experimental) in a running game. |
| `remove REF` / `end` | Disconnect one player or end invitations and streams created by Multitap. |
| `quit` | Close once Multitap’s own players and reservations are gone. Guests marked `external` stay connected. |

A successful request can still be waiting for Steam. In each player record, check `awaiting` and `unknown` before reading the confirmed `mask`. The bits are gamepad **1**, keyboard **2** and mouse **4**. After a timeout, query status before repeating any action.

`lastSteamOrder.groupReady` means Steam has a group for the game. The overlay can still open in guest mode if it started before the group existed.

For the standalone mouse and keyboard experiment, see the [Remote Play input lab](../lab/README.md).

## Two simulated guests

Close the live window first. Demo commands refuse to operate on a live session. This example uses Bash and jq. The first sample guest already has gamepad access.

```sh
demo() { bin/multitap --demo "$@"; }
state=$(demo --start --guests 2 status)
first=$(jq -r '.players[0].ref' <<<"$state")
second=$(jq -r '.players[1].ref' <<<"$state")
demo input "$second" gamepad on
demo share on
demo pad "$first" button_a on
demo pad "$second" button_b on | jq .gamepad
demo pad "$second" move -0.5 0 | jq .gamepad
demo end
demo quit
```

The combined result should contain both buttons and a leftward stick. Try `demo guest` for a new guest or `demo invite 1` followed by `demo join REF` to exercise a pending invitation. `pad` accepts `button_a`, `button_b`, `button_x`, `button_y`, `button_menu`, `LTRIGGER`, `RTRIGGER`, and `dpad_up`, `dpad_down`, `dpad_left` or `dpad_right`. Use `move` or `point` with two coordinates between −1 and 1. Simulated actions never reach Steam.

## Pass player one in Separate

- **Steam slots**. Open **Settings → Controller order** while hosting. Choose **Make first** beside an assigned pad, or **Move** and select the destination. **Undo** stays available until the assignments or group change. Steam cannot swap a [pad with no slot](diagnostics.md#give-a-working-controller-a-steam-slot).
- **Native Steam Input**. With the [launch adapter](#launch-adapter) and at least two controllers, choose **Game control → Give control** beside a permitted pad. The adapter uses that controller’s actions for player one. This works independently of emulated slot assignment. **Take back** restores the original input. The other controller reads and Steam order stay unchanged.

Use `bin/multitap status | jq .gamepad` to see the game’s controller list. For example, `bin/multitap handoff 2` requests the second controller. Wait for `driving` to reflect the selection while the game is focused. Choose the controller again if it reconnects or its permission changes. Run `bin/multitap handoff off` to cancel.

## Shared controller

The launch adapter combines actions for 64-bit Windows games that read the first controller through Steam Input 006 under Proton. Games using only XInput or raw devices, 32-bit games and native Linux games are outside its scope.

An ordinary launch in **Separate** leaves input alone. With the adapter installed, the adapter reports controller order. Choose **Shared** to combine permitted controllers. The key shows the selection. Its lamp turns amber while waiting or paused, green for active sharing and red when blocked.

With Steam idle, **Shared → Share once** or `bin/multitap --start share next` arms the next game for five minutes. **Launch adapter only** keeps your controller order and waits up to 90 seconds for the adapter. Choose **Separate** to cancel.

To try a temporary Xbox controller when the game has no adapter, select **Allow temporary Xbox pad** before you confirm, or use `bin/multitap share next-live`. This choice lasts for one launch. See [Live controller](#live-controller-experimental) for the required controller order.

### Launch adapter

1. Install Python 3 and [Bubblewrap](https://manpages.debian.org/unstable/bubblewrap/bwrap.1.en.html). Choose **Settings → Copy launch option** or run `bin/multitap launcher option | jq -r .option`. Paste the result into the game’s **Properties → General → Launch Options** in Steam. If you already use [ScopeBuddy](#existing-scopebuddy-launches), keep its command and link the profile instead.
2. Launch the game and focus it until it reads controllers. Grant each guest gamepad access. Choose **Shared → Share controller** or run `bin/multitap share on`.
3. Return to the game. **3 PADS → 1** means three controllers are contributing. **Waiting** means the game has yet to read a combined input. **Paused** means polling stopped.

Buttons stay down until everyone releases them. Each stick stays with whoever moves it until they center it. To check all three pads, run `bin/multitap status | jq .gamepad` while the game has focus. A local pad can count even if it’s missing from Steam’s guest list.

**Separate → Stop sharing** restores separate controls. Remove the launch option to skip the adapter entirely on the next launch.

### First controller (experimental)

**Avoid this trial during play.** Startup has left the game paused. Use the launch adapter or virtual pad for a guest session. Settings and `.gamepad.issue` distinguish setup failure, early exit and timeout.

This trial uses GDB with Python on Linux x86-64 and an XWayland game window. It checks the installed game and the running Proton bridge, then uses hardware breakpoints to adjust Steam Input results for the first controller. It creates no device. Debugging can briefly pause the game and add several milliseconds to a frame during shared input. If attachment fails, use the launch adapter instead. Leave system debugging restrictions in place.

`bin/multitap status | jq .gamepad` shows `firstPad` during the trial. `applied` turns true once the game reads a combined action. A change in contributors or loss of focus clears it. A blocked first pad cannot receive other players’ controls. **Separate** or `bin/multitap share off` detaches and leaves the game running.

### Live controller (experimental)

This route needs an XWayland game with a compatible Xbox action layout. **Without the launch option**, choose **Shared → Try live sharing** or run `bin/multitap --start share live`. Return to the game. This requires the XCB development package at build time and access to `/dev/uinput` at runtime.

Multitap adds an Xbox 360 controller for this session. Steam must put it first. Check `bin/multitap status | jq .gamepad`.

| `live` | What to do |
| --- | --- |
| `starting` | Wait for Steam to recognize the virtual pad. |
| `focus` | Return to the game. Output pauses while another window has focus. |
| `recovering` | **Syncing pads** releases held controls while Steam refreshes its list. Shared stays selected and waits for the same output. |
| `reorder` | **Share blocked** means the Multitap output needs slot 1. If Steam hides the controller, choose **Separate** and use the launch adapter next time. |
| `ready` | Connect your pad and give guests gamepad permission. The controller count excludes the virtual pad. |

Run `bin/multitap share off` to remove the pad. If the order changes back or the game misses input, use the launch option on your next run.

### Existing ScopeBuddy launches

If Steam already uses `scb -- %command%` or `SCB_NOSCOPE=1 scb -- %command%` for this title, use **Settings → Link ScopeBuddy** instead of replacing the command. Confirm **Create profile** and launch the game normally. This preserves your current Gamescope choice. `scopebuddy` also works in place of `scb`.

The profile applies to all Steam accounts under your Linux user that launch this game through ScopeBuddy. **Unlink ScopeBuddy** removes it on confirmation. Multitap leaves custom profiles untouched.

### Find a missing controller

Open **Settings → Test controllers**. You can run this check in **Separate** after launching a Steam game normally. **Host** includes local controllers that Steam’s Remote Play panel may omit. **Output** is the virtual pad. If one guest has two entries, their PC may be sending both a physical and an emulated controller.

Without an adapter, the test listens for native Steam Input actions in the focused game. A number beside a controller is its verified Steam gamepad slot. **—** means no slot and **?** means the mapping could not be verified. **Untested** means Steam reported no compatible action for that pad. Games using only XInput may list pads without lighting any activity lamps.

If a guest’s pad changes to **Unknown controller**, Multitap waits for Steam to identify the guest again. Check that the guest is connected and has gamepad permission. When the unknown pad is first, sharing into that slot pauses for everyone.

Choose **Test for 15 s**, focus the game and press a button on each pad. To check simultaneous input, hold buttons on two pads at the same time. Back and Done cancel a running test started here. Once the timer ends you can return to Settings to read the result. A new test, a change in order or permissions, or ending sharing clears it.

From the CLI, run `bin/multitap test-pads on` and check `bin/multitap status | jq .gamepad`. The `check` object gives the number of allowed pads sampled, the number detected and the peak active in a single poll. A peak of two confirms overlapping input at the reader. The game may still handle that input differently. Use `bin/multitap test-pads off` to clear the result.

With the launch adapter in **Shared**, **Applied** means that pad changed an action the game read for player one during this test. Look for `check.applied` and `returned` on the contributing row. Pressing the same button the host already holds can register as **Detected** alone. Try a solo tap and check the menu response.

The `order` array contains inputs only. During a check, `solo` means only the host or a single guest moved, even if that person exposed two pads. `withHost` records guest activity in the same sample as a local controller. The peak counts devices. The `slot` field is the one-based position in the Steam Input list, including the optional `outputSlot`. An unwrapped check reports the separate `gamepadSlot` field. A positive number is a confirmed one-based assignment, zero means unassigned and −1 means unverified. A positive `player` is a one-based index into `players`. For zero, check `local` to distinguish host pads from unmatched devices. When `available` is false the order is the last one reported. Live responses omit button and axis values. `active` marks a pulse and `seen` remembers it for the test result.

### Proton compatibility

Run either check without opening a window. For the second, set `PROTON_DIR` to the folder containing the game’s selected `proton` script.

```sh
bin/multitap launcher check
bin/multitap launcher check "$PROTON_DIR"
```

The first checks the installed launcher, its matching adapter and Bubblewrap access. The second also checks four Steam Input calls and tries the game’s temporary mounts. Both unified and split 32/64-bit Proton installations work. The game keeps its Proton version and prefix. The launcher leaves 32-bit calls alone.

**Ready** confirms those checks passed. The game still needs to poll Steam Input. In Settings, **Waiting** means Multitap is waiting for those reads. **Custom** means the saved launch option differs from the generated command. Steam can take time to save edits.

**Skipped** means the launcher ran Steam’s original command without sharing. Click the orange light or check `.gamepad.issue` for the reason. **Test controllers** can still check Steam Input in Separate. If the launcher itself fails to start, clear the launch option.

For a deeper test with simulated controllers, run `make test multitap` first. Pass your preset’s binary directory and one or more Proton directories. The test uses `unshare` to isolate the controller socket.

```sh
python3 -B apps/multitap/tests/pad_launch.py build/local/bin "$PROTON_DIR"
```

To test attachment separately, run `python3 -B apps/multitap/tests/first_pad.py build/local/bin "$PROTON_DIR"`. This requires GDB with Python, MinGW-w64 and user namespaces. A disposable Windows client polls the stock bridge before, during and after attachment. Steam and the retail game stay closed.
