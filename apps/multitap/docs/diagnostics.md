# Troubleshooting Multitap

## Check Steam first

- **Steam is running but disconnected.** Finish signing in and choose **Retry**. Multitap checks `~/.steam/steam.pid` and looks for the client under `~/.steam/steam` or `~/.local/share/Steam`.
- **The guest has no video.** Refocus the game and check that **Shift+Tab** opens the Steam overlay. In Steam’s `logs/streaming_log.txt`, `Desktop Placeholder` can indicate that capture switched away from the game.
- **A guest or input is missing.** Check the Remote Play Together panel in the overlay. If Multitap disconnects, use Steam to confirm who can still see or control the game.

## Trace an invitation

Close Multitap, then start it from the repository root.

```sh
MULTITAP_DIAGNOSTICS=1 bin/multitap
```

Lines beginning with `Multitap` include local timestamps and omit names, Steam IDs and links.

| Event | What it tells you |
| --- | --- |
| `group-ready` or `group-reused` | Steam created a group or used an existing one. |
| `chat-submitted` | Multitap submitted the link. Confirm delivery with your guest. |
| `friend-connected` or `link-connected` | Steam reported a matching guest session. |
| `settings-observed` | Steam confirmed permissions. Add 1 for gamepad, 2 for keyboard and 4 for mouse. |
| `roster-cleared` | Multitap cleared its last guest or invitation. |

To isolate a jumping pointer, grant only mouse access. Wait for a steady `settings-observed 4`, then keep your mouse still while the guest draws slow circles. If both screens show stalls, see [Guest mouse on Wayland](../README.md#guest-mouse-on-wayland).

## Steam compatibility

Run `bin/multitap-steam --check` without a game to see which features the installed client supports. The [helper](../src/compatibility.cpp) checks Steam’s private interfaces on connection. An update can disable an individual device or invitation feature while the rest continues working.

The interoperability work draws on [RemotePlayWhatever](https://github.com/m4dEngi/RemotePlayWhatever), the [Linux compatibility work](https://github.com/m4dEngi/RemotePlayWhatever/pull/289), [guest control changes](https://github.com/m4dEngi/RemotePlayWhatever/pull/290), [OpenSteamworks](https://github.com/m4dEngi/open-steamworks) and [steamworker](https://github.com/m4dEngi/steamworker).
