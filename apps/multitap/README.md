<p align="center">
  <a href="README.md"><img src="resources/multitap.svg" width="112" height="112" alt="Multitap"></a>
</p>
<h1 align="center">Multitap</h1>
<p align="center">A desktop controller for Steam Remote Play Together.</p>

<p align="center">
  <img src="docs/controller.png" width="882" alt="Multitap with guest sockets and input keys on the left, friends on the right and session controls below">
</p>

## Install

Check the [build requirements](../../README.md#build-and-run), then run `make install multitap` from the repository root. Hosting uses the native x86-64 Linux Steam client.

To try the controller without Steam, run `bin/multitap --demo --guests 5`. For scripts, `bin/multitap --start status` opens Multitap if needed and returns JSON from the running window. [CLI and simulated guests](docs/control.md)

## Host a game

1. Open Multitap and launch a game in Steam. Check the game title on the display. **Non-Steam games can share your entire desktop.**
2. Find a friend with **Ctrl+F** and choose **Invite → Send invite** to send a link in Steam chat. Use **Guest link** to share a link outside Steam.
3. Use the keys beside each guest to grant gamepad, keyboard or mouse access. A lit key means Steam confirmed that permission.
4. Press the red power key and confirm **End session** to disconnect guests and cancel invitations created in Multitap.

Multitap waits until you send an invite, request a guest link or open **Steam panel** before creating a Remote Play group. If Steam’s panel lacks host controls, turn on **Settings → Auto-create group** and restart the game with Multitap open.

Guests invited through Steam appear when they connect. They keep their Steam permissions and stay connected when you close Multitap. Select a guest’s socket to disconnect just that guest.

## Check a session

| What you see | What to do |
| --- | --- |
| **Pending** but no chat message | Open the pending socket and choose **Copy link**. Share it privately. |
| **Watching** | Enable a device when the guest is ready to play. |
| **Check input** | Verify the amber permissions in Steam’s Remote Play Together panel if available. |
| **Orange light** | Multitap can still manage sessions. Click the light beside the four colored marks to see which features are limited. |
| **Red light** | Multitap can’t manage sessions. Click the light for the affected Steam APIs and **Copy details**. |

[Diagnose missing video, inputs or guests](docs/diagnostics.md)

## Controllers

In **Separate**, open **Settings → Controller order** and choose **Make first** to give someone slot 1. **Undo** restores the previous order. Turn on **Settings → General → Check controller slots** to see [No slot](docs/diagnostics.md#give-a-working-controller-a-steam-slot) on the console when a pad can’t be moved.

For 64-bit Proton games that read native Steam Input actions, use **Settings → Copy launch option** and [set it in Steam](docs/control.md#launch-adapter). Keep the game’s usual Proton version. You can [check the launcher](docs/control.md#proton-compatibility) before starting the game.

- **Separate → Controller order → Game control** lets you give player one to a guest and take control back, even without a Steam slot.
- **Shared** combines the permitted controllers into player one. [Test with a guest](docs/guest-test.md) or [check the controller list](docs/control.md#find-a-missing-controller).

## Guest mouse on Wayland

If the guest’s pointer jumps or stalls, try a gamepad or the Gamescope option below. Keyboard access remains shared.

<details>
<summary><strong>Experimental</strong> · Launch Steam and the game in Gamescope</summary>

**Guest mouse fix** separates guest mouse movement from your desktop pointer. Moving your own mouse takes control back. This mode can cause display glitches, shutdown problems and large Steam cache downloads.

Install Gamescope and Xwayland. Exit Steam from its tray menu, close Multitap and relaunch it from the repository root.

```sh
MULTITAP_EXPERIMENTAL_HOSTING=1 bin/multitap
```

1. When **Steam closed** appears, choose **Host a game…** and select the game.
2. Enable **Guest mouse fix** and choose **Launch**.
3. Invite your guest and grant mouse access. Keep your mouse still while they play.

To return to your usual setup, exit Steam and start it normally. Reopen Multitap without the variable to hide the launch controls.

</details>

## Local files

`~/.config/multitap/multitap.conf` stores the startup filter, favorites by Steam account and launch preferences. Guest names and invitation links stay in memory. An optional ScopeBuddy link uses `~/.config/scopebuddy/AppID/<app-id>.conf`. [Setup and removal](docs/control.md#existing-scopebuddy-launches)

The controller launcher records a temporary compatibility result in `$XDG_RUNTIME_DIR/multitap-pad-<app-id>`.

[XDG overrides and caches](../../README.md#local-files) · [Steam compatibility and credits](docs/diagnostics.md#steam-compatibility)
