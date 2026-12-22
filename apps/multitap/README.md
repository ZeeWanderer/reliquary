<p align="center">
  <a href="README.md"><img src="resources/multitap.svg" width="112" height="112" alt="Multitap"></a>
</p>
<h1 align="center">Multitap</h1>
<p align="center">A desktop controller for Steam Remote Play Together.</p>

Multitap puts guests, invitations and input switches above a searchable list of friends. The player section fits three sockets per row at the default width. Widen the window for more columns. Drag the divider to set the number of visible rows, or double-click it to restore automatic sizing. When a group outgrows the screen, the two lists scroll independently.

The player grid and friend list follow the desktop wheel settings. Touchpad movement follows the gesture directly. You can also drag either grip or click its track to jump through a long list.

## Try the controller

Follow the [Reliquary build instructions](../../README.md#build-and-run) and run `make install multitap` from the repository root to build Multitap and register its desktop launcher. Use `make run multitap` to open the controller.

To try the demo without installing, run the following from the same directory.

```sh
make release multitap
bin/multitap --demo --guests 12
```

The demo uses 768 fictional friends and stays disconnected from Steam. Try **Ctrl+F** and search for `Teddy` or `Alvaro` to match a nickname or an accented name. Choose **Invite**, confirm and click the pending socket to simulate a join. The three buttons under each player control gamepad, keyboard and mouse. Click the player's name to remove them.

Use `--guests 0` to start with empty sockets or `--desktop-demo` to see the warning for non-Steam games. A demo guest link uses the reserved domain `play.invalid`. **Copy link** writes to the system clipboard.

## Host a game

**Experimental.** Live hosting uses private interfaces in the native x86-64 Linux Steam client. The helper checks the installed client before connecting. A guest can join successfully even if Steam cannot capture the game. Check that the Steam overlay opens in the game before inviting.

1. Start Steam from your desktop, sign in and launch the game in Steam. Multitap connects automatically. If you opened Multitap first, **Retry** checks again immediately. Run `bin/multitap-steam --check` to see which features the installed client supports without starting a session.
2. Check the title on Multitap’s display before inviting. **Non-Steam games can share the whole desktop, including other windows.**
3. Choose **Invite** beside a friend and confirm. The socket stays **Pending** while Multitap requests a link and submits it to Steam chat. If the message never arrives, open the pending socket and **Copy link**. **Guest link** creates a separate invitation. Keep links private.
4. When Steam reports a matching live guest, Multitap shows **Joined** and asks Steam to disable each supported device. Check disabled controls in Steam because they may still be on. A lit key means Steam reported permission for that device. **Input on** tells you a device is enabled. Verify with your guest that the game receives it.
5. **End** asks Steam to disconnect guests and cancel invitations created here. Check Steam if the helper disconnects or the session fails to close.

**Friends only** means you can still browse, filter and favorite friends, but Multitap cannot safely manage invitations for the current client or game. When only one input control is unavailable, the other controls continue to work. The confirmation dialog identifies permissions you need to manage in Steam.

The number of sockets follows the roster. Actual group capacity depends on Steam and the game. A live launch activates the existing window if one is already open.

## Local files

`~/.config/Reliquary/multitap.conf` stores favorites by Steam account, window preferences and any confirmed experimental game and display choices. A manually resized controller keeps its size. Double-click the divider to return to automatic sizing. Demo runs leave the saved window alone.

Multitap checks `~/.steam/steam.pid` and looks for Steam libraries under `~/.steam/steam` or `~/.local/share/Steam`. The directory, guest names and invitation links stay in memory. See [Windows and local files](../../README.md#windows-and-local-files) for XDG overrides and cache locations.

## Guest mouse on Wayland

Try guest mouse control in the game first. It can work normally in one game and jump or stall in another. On some Wayland desktops Steam can mistake guest mouse movement for local input. If that happens, try a gamepad where supported. Keyboard access still shares one keyboard.

### Experimental launch controls

**Use at your own risk.** Multitap leaves Steam startup to your desktop by default. The optional Gamescope setup has shown display glitches, erratic frame counters and shutdown failures. Steam may also download large caches on restart.

To try the launcher, close Multitap and start a new instance from the repository root.

```sh
MULTITAP_EXPERIMENTAL_HOSTING=1 bin/multitap
```

With Steam closed, this enables **Open Steam** and **Host a game…**. Both prefer `bazzite-steam` when available and otherwise use `steam`. Ordinary mode uses Steam’s own display settings. The optional **Guest mouse fix** requires native Steam, Gamescope and Xwayland on your path.

The game picker reads local Steam libraries when you open it. It lists recent games first and skips missing installations and known tools. Use **Open Steam** for titles the picker cannot find. Multitap remembers the last game and its display choice only after Steam reports the selected title. Escape or **Cancel** discards the selection.

1. Exit Steam from its tray menu. Wait until Multitap shows **Steam closed**.
2. Choose **Host a game…**, select a game and enable **Guest mouse fix**. The default is fullscreen at the controller screen’s pixel size with a 60 Hz game display. Other choices include matching the monitor refresh rate and using 1080p at 60 Hz on larger screens. The game and guest video can run at different resolutions or frame rates.
3. Choose **Launch**. Steam and the game open together inside Gamescope. Multitap stays on Plasma. Check **Shift+Tab** in the game, invite through the overlay or switch back to Multitap, then refocus the game.
4. Grant mouse input separately and keep your mouse still while the guest plays. The game can respond to the guest while your desktop pointer stays put. Moving your mouse takes control back.

**End** ends sharing. Closing Multitap leaves Steam and the game running. Exit Steam and open it normally to return to your usual display. Reopen Multitap without the variable to hide both launch actions. The [nested Xwayland process](src/worker.cpp) also requires the opt-in.

## Check a session

**Syncing** means Multitap is waiting for input settings from Steam. After three seconds without confirmation, **Check input** and amber icons identify uncertain permissions. Verify them in Steam. You can still request a revoke. **Watching** means Steam reported all three inputs off.

If Steam loses the guest, the socket clears even if the disconnect notification goes missing. After five seconds without helper updates, the window clears guests and links. Multitap watches for Steam to restart and reconnects automatically. It restores your search, filter and scroll position for the same account. **Retry** checks immediately without starting Steam. If sign-in takes a while or automatic attempts stop, try it after Steam is ready. Startup checks run in the background. The waiting message stays in place across transient failures.

Check whether sharing is still active in Steam after a disconnect. Multitap can only manage invitations it owns.

To trace a test, close any existing Multitap window and start a fresh one from a terminal.

```sh
MULTITAP_DIAGNOSTICS=1 bin/multitap
```

Lines prefixed with `Multitap` include local time and omit names, Steam IDs and links. Verify that the guest received the message after `chat-submitted`. Compare `friend-connected` or `link-connected` with the Steam overlay. Requests use device numbers 0 for gamepad, 1 for keyboard and 2 for mouse. The `settings-observed` value adds 1 for gamepad, 2 for keyboard and 4 for mouse.

- **Missing video.** Compare the trace times with Steam’s `logs/streaming_log.txt`. A `Desktop Placeholder` capture can replace the game when it loses focus. Refocus the game and check for a switch back to game capture.
- **Missing overlay player.** Check Steam’s Remote Play Together panel after the guest joins. To test group creation, launch the game fresh and invite through Multitap first. Look for `game-group-requested` followed by `group-ready`. If you see `group-reused`, Steam already had a group for that game.
- **Jumping pointer.** Enable only the guest mouse and wait for a steady `settings-observed 4`. A brief 4 during startup can be part of switching all devices off. Keep the host mouse still while the guest draws slow circles. If both screens show the same stalls, see [Guest mouse on Wayland](#guest-mouse-on-wayland).
- **Timing.** The trace flags session checks and directory refreshes that take at least 17 ms. The time between `request-on` and `settings-observed` measures how long Multitap waited for permission feedback. Neither timing measures mouse latency.
- **Disconnect.** Look for `stream-stopped` or `session-gone` when the guest disconnects, or `game-stopped` if the game exits first. `roster-cleared` means Multitap has cleared the last guest or invitation. Confirm shutdown in Steam.

## Tests and client updates

`make test multitap` builds the Release app and runs its window, helper and compatibility tests. To save a sample frame, run `bin/multitap --demo --guests 6 --capture build/multitap.png`.

The [game picker](src/HostGame.qml), [launcher](src/launch.cpp) and [connection logic](src/connection.cpp) run in the controller. The [launch sequences](../../architecture/multitap-launch.c4) describe manual and automatic connection paths. The [launcher test](tests/guest_mouse.py) runs the window against disposable local commands.

The [helper](src/steam.cpp) uses [versioned Steam interfaces](src/client_p.cppm) for sign-in and friends. On every connection the [resolver](src/compatibility.cpp) uses Zydis to check the private Remote Play manager in the loaded client. A Steam update needs no manual approval. The resolver checks the interface identity, bounded method bodies, two uses of each unique name, common dispatch and serialization calls, and the widths of the arguments and reply. It can follow moved methods and either order of a player record and a scalar. It skips ambiguous signatures.

Session management requires group and guest lookup, invitation, cancellation, both directions of player mapping and safe disconnect. Group creation, overlay fallback, group updates, desktop sharing and each device are checked separately. An existing Steam group can work even if Multitap cannot create one. The demo stays independent of the installed Steam build.

The [roster](src/roster_p.cppm) matches each connected session to its group, slot and player. A private stream reservation can precede the invitation URL. Admission requires a matching public session, the reverse player mapping and either a join notification or a client display size. Input confirmation uses [settings callbacks](src/events_p.cppm). Calling the private settings getter across a process boundary can terminate Steam. The [host replay](tests/host.py) runs the production session logic against a test adapter. The [architecture model](../../architecture/multitap.c4) includes the `multitapUX` sequence.

For an optional independent check, use Python 3 and GNU binutils.

```sh
python3 apps/multitap/tools/review.py ~/.steam/steam/linux64/steamclient.so
```

The [review tool](tools/review.py) reads the file without loading it. It compares interface metadata, function boundaries, repeated method names and a common call destination. Its output identifies candidate methods. It cannot confirm callback layouts or guest behavior. The helper checks callback sizes before reading them.

The interoperability work draws on [RemotePlayWhatever](https://github.com/m4dEngi/RemotePlayWhatever), the [Linux compatibility work](https://github.com/m4dEngi/RemotePlayWhatever/pull/289), [guest control changes](https://github.com/m4dEngi/RemotePlayWhatever/pull/290), [OpenSteamworks](https://github.com/m4dEngi/open-steamworks) and [steamworker](https://github.com/m4dEngi/steamworker).
