# Troubleshooting Multitap

## Check Steam first

- **Steam is running but disconnected.** Finish signing in and choose **Retry**. Multitap checks `~/.steam/steam.pid` and looks for the client under `~/.steam/steam` or `~/.local/share/Steam`.
- **The guest has no video.** Refocus the game and check that **Shift+Tab** opens the Steam overlay. In Steam’s `logs/streaming_log.txt`, `Desktop Placeholder` can indicate that capture switched away from the game.
- **Steam panel shows Leave Stream instead of host controls.** Steam can remember that no group existed when the overlay loaded. Turn on **Settings → Auto-create group** and restart the game with Multitap connected. Switching it off leaves the current group in place.
- **A guest or input is missing.** Guests invited in the overlay appear once connected. **Steam** with amber keys means Multitap hasn’t received their current permissions. Check them in the overlay or explicitly set a device in Multitap.
- **Your own pad is missing from Steam’s panel.** Compare the connected and assigned counts under **Settings → Controller order** in Separate. Steam assigns a [gamepad index](https://partner.steamgames.com/doc/api/isteaminput#GetGamepadIndexForController) to emulated gamepads. A layout using only native game actions can work without one, even with Steam Input enabled. Test each pad in the game before changing the order. While sharing, use [Test controllers](control.md#find-a-missing-controller).

## Give a working controller a Steam slot

1. Open **Settings → Controller order** in Separate. For a shortcut, turn on **Settings → General → Check controller slots**. While Multitap is in front it checks for unassigned pads and shows **No slot** on the console.
2. Choose **Layout** and select your controller in Steam. Keep a personal copy of your current layout. In **Edit Layout**, add a **Gamepad** command such as **View/Back** to an unused button. Keep the existing native actions.
3. Focus the game and return to Multitap. Once Steam assigns a slot, choose **Make first** beside the pad that should control the game. **Undo** restores the order. Reapply the original Steam layout to remove the binding.

If changing the Steam slot leaves control with the same person, the game may read the native controller order. For compatible Proton games, [pass player one](control.md#pass-player-one-in-separate) with the launch adapter.

## Trace an invitation

Close Multitap, then start it from the repository root.

```sh
MULTITAP_DIAGNOSTICS=1 bin/multitap
```

Lines beginning with `Multitap` include local timestamps and omit names, Steam IDs and links.

| Event | What it tells you |
| --- | --- |
| `game-group-requested` or `panel-group-reused` | Multitap requested a game group or found one already prepared. |
| `panel-requested` | Multitap asked the game overlay to show Remote Play Together. Steam does not confirm that the panel opened. |
| `group-ready` or `group-reused` | Steam created a group or used an existing one. |
| `chat-submitted` | Multitap submitted the link. Confirm delivery with your guest. |
| `friend-connected` or `link-connected` | Steam reported a matching guest session. |
| `steam-guest-connected` | Multitap recognized a guest invited through Steam and preserved their permissions. |
| `settings-observed` | Steam confirmed permissions. Add 1 for gamepad, 2 for keyboard and 4 for mouse. |
| `roster-cleared` | Multitap cleared its last guest or invitation. |

To isolate a jumping pointer, grant only mouse access. Wait for a steady `settings-observed 4`, then keep your mouse still while the guest draws slow circles. If both screens show stalls, see [Guest mouse on Wayland](../README.md#guest-mouse-on-wayland).

## Steam compatibility

Click the orange or red light next to the four colored marks. Each entry names the affected feature, the Steam API and the check that failed. **Copy details** excludes account IDs, friend names and guest links. The same checks are available without a game through `bin/multitap-steam --check`.

Orange means Multitap can still manage sessions. If an input switch is missing, check Steam’s Remote Play Together panel before inviting. Some games lack this panel. If you can’t verify a permission, assume the guest may have access. Missing desktop sharing can limit non-Steam games to **Friends only**. Red means Multitap can’t manage sessions, even if friends are visible.

The interoperability work draws on [RemotePlayWhatever](https://github.com/m4dEngi/RemotePlayWhatever), the [Linux compatibility work](https://github.com/m4dEngi/RemotePlayWhatever/pull/289), [guest control changes](https://github.com/m4dEngi/RemotePlayWhatever/pull/290), [OpenSteamworks](https://github.com/m4dEngi/open-steamworks) and [steamworker](https://github.com/m4dEngi/steamworker).
