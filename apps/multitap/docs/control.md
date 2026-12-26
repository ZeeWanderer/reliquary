# Multitap CLI

Run commands from the repository root. `bin/multitap status` queries the open window. Add `--start` to open it if needed. A normal second launch brings the window forward.

Commands print one JSON object and return a nonzero exit code on failure. Use `players[].ref` from the latest response. A reference expires when the guest joins, leaves or the helper reconnects. Names, Steam account IDs and invitation links stay out of the response.

| Command | Effect |
| --- | --- |
| `status` | Report Steam, guest, permission and controller state. |
| `show` / `retry` / `panel` | Show Multitap, retry the Steam connection or open Steam’s Remote Play panel. |
| `input REF gamepad\|keyboard\|mouse on\|off` | Request a permission change for one guest. |
| `share on` / `share off` | Change controller sharing for this session. |
| `remove REF` / `end` | Disconnect one player or end the session. |
| `quit` | Close a window with no players or reservations. |

A successful request can still be waiting for Steam. In each player record, check `awaiting` and `unknown` before reading the confirmed `mask`. The bits are gamepad **1**, keyboard **2** and mouse **4**. After a timeout, query status before repeating any action.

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

## Shared controller

*The Wolf Among Us Remastered* reads the first Steam Input controller. Multitap can combine your controls with those of guests who have gamepad permission.

1. Install Python 3 and [Bubblewrap](https://manpages.debian.org/unstable/bubblewrap/bwrap.1.en.html). In Multitap, open the gear and choose **Copy launch option**. Paste it into the game’s **Properties → General → Launch Options** in Steam.
2. Launch the game and focus it until it reads controllers. Grant each guest gamepad access. Choose **Shared → Share controller** or run `bin/multitap share on`.
3. Return to the game. **3 PADS → 1** means three controllers are contributing. **Waiting** means fewer than two. **Sharing on** means the game has paused input polling.

Buttons stay down until everyone releases them. Opposite D-pad presses cancel. Each stick stays with whoever moves it until they center it. To check all three pads, run `bin/multitap status | jq .gamepad` while the game has focus. A local pad can count even if it’s missing from Steam’s guest list.

**Separate → Stop sharing** restores separate controls. Remove the launch option to skip the adapter entirely on the next launch.

### Proton compatibility

The wrapper preserves Steam’s command, Proton selection and prefix. It checks six native Steam Input calls and uses the selected Proton’s own library for both 64-bit and WOW64 calls. Only the controller list and two action reads on the native side go through Multitap. The mounts last for this game and its children.

If a build is unrecognized or a dependency is missing, the launcher runs the original command. Click the orange light or check `.gamepad.issue` to see why sharing was skipped. If the launcher itself fails to start, clear the launch option.

To test installed Proton builds without Steam or guests, run `make test multitap` first. Pass your preset’s binary directory (`build/local/bin` for the local preset) and one or more Proton directories. The test uses `unshare` to isolate the controller socket.

```sh
python3 -B apps/multitap/tests/pad_launch.py build/linux/bin "$PROTON_DIR"
```
