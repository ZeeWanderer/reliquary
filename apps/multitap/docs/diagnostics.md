# Troubleshooting Multitap

## Check Steam first

- **Steam is running but disconnected.** Finish signing in and choose **Retry**. Multitap checks `~/.steam/steam.pid` and looks for the client under `~/.steam/steam` or `~/.local/share/Steam`.
- **The guest has no video.** Refocus the game and check that **Shift+Tab** opens the Steam overlay. In Steam’s `logs/streaming_log.txt`, `Desktop Placeholder` can indicate that capture switched away from the game.
- **Steam panel shows Leave Stream instead of host controls.** Keep Multitap connected and restart the game. Steam can remember an empty group from when the overlay loaded. You can still invite and manage guests in Multitap.
- **A guest or input is missing.** Check the Remote Play Together panel in the overlay. If Multitap disconnects, use Steam to confirm who can still see or control the game.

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
| `settings-observed` | Steam confirmed permissions. Add 1 for gamepad, 2 for keyboard and 4 for mouse. |
| `roster-cleared` | Multitap cleared its last guest or invitation. |

To isolate a jumping pointer, grant only mouse access. Wait for a steady `settings-observed 4`, then keep your mouse still while the guest draws slow circles. If both screens show stalls, see [Guest mouse on Wayland](../README.md#guest-mouse-on-wayland).

## Steam compatibility

Click the orange or red light next to the four colored marks. Each entry names the affected feature, the Steam API and the check that failed. **Copy details** excludes account IDs, friend names and guest links. The same checks are available without a game through `bin/multitap-steam --check`.

Orange means Multitap can still manage sessions. If an input switch is missing, check Steam’s Remote Play Together panel before inviting. Some games lack this panel. If you can’t verify a permission, assume the guest may have access. Missing desktop sharing can limit non-Steam games to **Friends only**. Red means Multitap can’t manage sessions, even if friends are visible.

The interoperability work draws on [RemotePlayWhatever](https://github.com/m4dEngi/RemotePlayWhatever), the [Linux compatibility work](https://github.com/m4dEngi/RemotePlayWhatever/pull/289), [guest control changes](https://github.com/m4dEngi/RemotePlayWhatever/pull/290), [OpenSteamworks](https://github.com/m4dEngi/open-steamworks) and [steamworker](https://github.com/m4dEngi/steamworker).
