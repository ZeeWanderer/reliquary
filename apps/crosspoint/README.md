# Crosspoint

Crosspoint is a Linux hub for gaming peripherals. One profile can switch your mouse sensitivity, keyboard lighting and headset EQ together when you open a game. Profiles are saved locally. You choose which devices Crosspoint can control.

Currently supported Logitech devices are the PRO X TKL keyboard and G502 X mouse over USB or LIGHTSPEED, and the PRO X 2 headset through its USB receiver. When Crosspoint recognizes the same mouse or keyboard on another connection, its name, profiles and controls follow it automatically.

![Crosspoint previewing Echo on the Desktop keyboard profile with inherited and custom settings alongside the keys](docs/typing.png)

Run `make run crosspoint` from the repository root. Use `make install crosspoint` to add the launcher. To try twelve sample devices without saving changes, run `bin/crosspoint --demo` after building.

Press **F1** for help with the current controls. Select **?** to reopen the device guide where you left off. Use **Open** to try a step in the editor with the guide alongside it.

## Change a setting once

Choose **Editing → Defaults** for shared settings. **Desktop** and each game inherit them independently. For example, set your mouse report rate in Defaults, enable **Typing → Echo** in Desktop and adjust the DPI stages in one game. Later changes to the shared report rate reach both profiles.

Open **Profile settings** or use the panel on the right in a wide window. **This device** shows where each value comes from. **Changes → By feature** groups saved overrides by device. Select a group to review it. **Clear** removes just those changes in this profile. **Undo** restores the group.

To use the same sensitivity everywhere, select a mouse and the profile you want to share, then choose **Locks → Sensitivity → Lock**. Editing DPI in any game now changes that source profile. **Unlock** brings back each game’s previous stages. Lighting, Game Mode, report rate, buttons, surround, EQ and voice settings have independent locks.

- Returning a setting to its inherited value clears the change. Choose **Keep** to retain that value through future changes to Defaults. **Inherit** follows Defaults again.
- The DPI stages, default and Shift speed stay together so both speeds always refer to a stage. Report rate is separate.
- **Reset all** clears that profile’s overrides, including hidden ones. **Ctrl+Z** undoes the last edit in the selected profile.

## Switch devices and profiles

- **Ctrl+D** searches devices. **Offline** includes disconnected devices and saved keyboard permissions you can revoke. Click the pencil or press **F2** to give one a local name across profiles. You can still search by model. **Ctrl+Page Up** and **Ctrl+Page Down** step through devices.
- **Checking** means Crosspoint is waiting for the device to identify itself. If it stays **Unidentified**, wake it and choose **Refresh**.
- Open **Profiles** from the tray, press **Ctrl+F** or run `bin/crosspoint --profiles`. Use **New** for a manual profile. **Duplicate** copies only overrides.
- Under **Edit**, use **Add ID** or **From installed** to match several Steam or desktop app IDs to one game. Pausing switching affects every ID and variant.
- **Variants** lets you keep several setups for the same game. **New** starts from Defaults. **Copy from** copies a profile’s own changes. Macros stay linked within one game and get independent copies across games.
- **Use for game** chooses the setup that loads when you switch to the game. **Make default** chooses the fallback if you disable or delete that setup. **Edit** leaves the active setup alone.
- **Settings → Follow games** matches the foreground application through KWin. Opening Crosspoint keeps the game profile active until its window closes. A pinned profile takes priority. The profile you’re editing stays put.

## Profile scripts

Open **Profile settings → Scripts** on Desktop or a game profile. Name a new script and choose **Create and edit**, or select a script and choose **Open in editor**. Crosspoint opens VSCodium or VS Code with a Lua 5.4 workspace. Install **Lua** (`sumneko.lua`) for completions. Set `CROSSPOINT_EDITOR` to another editor executable to open the file directly.

Saving in your editor refreshes the preview. Press **F5** in Crosspoint to simulate an event. **Edit line** opens an error in the editor. **Save** updates the library. Working copies stay in `~/.config/crosspoint/workspaces/<script-id>/script.lua` even if you discard the preview. **Open in editor** brings them back.

To send input to the focused application, review the source first. A script can send keys as soon as the profile activates.

1. In **Assignments → Profiles**, assign **Profile script** to the controls you want to use. Enable **Fn inversion** and **Use assignments** for the keyboard, or **Apply DPI** and **Use buttons and rate** for the mouse.
2. In **Scripts**, save any changes and choose **Link to profile**. Use **Duplicate** for a private copy. Saving a shared script to the library clears approvals on every profile using it.
3. In **Live access**, check the device and controls, select allowed outputs, then choose **Review… → Allow outputs**.

**Pause device** stops scripts on that device until you resume or exit the tray. **Forget** removes its approval for this profile. Switching profiles, locking the screen or losing the device releases held inputs.

F1–F12 send G events 1–12. For mouse events, use the numbers in **Live access**. On the G502 X, G5 sends 6, G6 sends 5 and wheel tilt sends 7 or 8. Check older scripts against those numbers before allowing outputs again.

Track held controls with `MOUSE_BUTTON_PRESSED` and `MOUSE_BUTTON_RELEASED`. In a live script, `IsMouseButtonPressed(1–5)` checks the script’s own left, middle, right, back and forward clicks. **Pointer motion** allows `MoveMouseRelative(x, y)`. Live scripts cannot read cursor coordinates, position the cursor absolutely or change device settings.

Select individual **Shared macros** in **Live access**. Use the exact name in `PlayMacro("Copy")` or pair `PressMacro` with `ReleaseMacro`. `AbortMacro()` stops the script’s macro. Only input and delay steps are supported. Review access again after renaming a selected macro or changing its steps.

## Game lighting

Connect Counter-Strike 2 or Dota 2 in **Keys → Games → Setup**.

For other games with a compatible Logitech LED SDK runtime, edit the game profile and turn on its **LED SDK** permission in **Settings → Games**. Enable **Follow games** and live keyboard lighting. The **Allow LED SDK** switch pauses all SDK games while keeping their permissions and both native connections.

**Check setup** looks for the 32-bit and 64-bit runtimes in the game's Proton prefix. For a custom Wine setup, choose the folder containing `system.reg`. A matching DLL is only a file check. Start the game to confirm it sends colors.

For Wine games, the game’s prefix needs a machine-wide registration for the G HUB lighting runtime that matches the game’s architecture (32-bit or 64-bit). Crosspoint leaves the prefix untouched.

The local listener on port 9010 lets the runtime register before the game window appears. Any local app can supply key colors while the primary game ID has focus. Switching away restores profile lighting.

## Installed games and apps

Press **Ctrl+L** or choose **Profiles → Installed** to browse Steam games and desktop apps in a separate window. Double-click a title to open its profile or start a new one. **Rescan** refreshes game covers from Steam’s local cache and icons from installed desktop apps.

Use **Add manually** for a Linux executable, script or AppImage. For automatic profile switching, choose **Set window ID → Pick window**, click the running game and save the ID. Then create a profile or add the ID to an existing one. If you move the program, choose **Rescan → Missing → Locate program**.

**Hide** keeps a title out of the list. **Remove** forgets its library settings. A new scan can rediscover Steam and desktop entries. Select **Exclude from future scans** to keep it out. Restore titles from **Hidden** or **Excluded**. These choices leave installations and profiles intact.

Crosspoint saves library names, favorites, visibility, manual paths and window IDs in `~/.config/crosspoint/library.json`.

## Back up a profile

Open **Editing → Backups** to save the profile’s own changes, including values hidden by panel locks. Backups capture the steps of linked macros. **Restore** brings those steps back as independent copies. It won’t recreate deleted launch shortcuts. **Ctrl+Z** undoes the restore.

**All profiles → Save as new** makes a separate copy in the game you’re editing. From Defaults or Desktop it creates a manual profile. Backups stay in `~/.config/crosspoint/backups/` after you delete a profile. They exclude device permissions, locks and game connections.

## Check battery and receiver status

Hover over the tray icon to check charge while your mouse or keyboard is plugged in. If Linux has no current reading, Crosspoint checks the wired device directly. On LIGHTSPEED, use **Device → Refresh** for a fresh reading when the percentage is missing.

**Settings → Receivers** compares stored mouse and keyboard pairings with the devices Linux detects. Wake a missing device and choose **Refresh** to recheck its connection and charge. If you see **Firmware interface**, let the updater finish before refreshing. For a connection lost after an update, follow [Logitech’s recovery steps](https://support.logi.com/hc/en-150/articles/4412174511895-Device-lost-connection-to-LIGHTSPEED-receiver-after-G-HUB-update).

To [share the PRO X TKL’s receiver with the G502 X](https://support.logi.com/hc/en-us/articles/7707694960663-Connect-two-LIGHTSPEED-devices-to-one-receiver-using-the-Device-Pairing-Tool), look for **Keyboard receiver** with multiple slots. Hover over the slot count to check occupancy. G HUB’s Device Pairing Tool checks compatibility and changes pairings. Logitech recommends separate receivers for maximum performance. The headset always uses its own receiver.

## Check live controls

Open **Settings → Diagnostics** to compare saved keyboard access with the running lighting effect and typing listener. You can also see mouse control, headset routing and whether Crosspoint is following games.

Choose **Record changes**, reproduce the problem and press **Stop**. Recording stops after 60 seconds, at 120 lines or when you switch tabs. **Copy report** puts the displayed lines on the clipboard. Closing Settings discards the in-memory report.

## Try it on a device

Select the active profile or pin the profile you’re editing. Live controls follow the active profile, including while the editor is in the tray.

**PRO X TKL** · Open **Device** to check the Fn row, Game Mode, report rate, firmware and built-in lighting effects. Hover over **Built-in effects** to see which IDs apply to individual zones and which apply to the whole keyboard.

- **Keyboard brightness → Apply** changes the hardware level across all profiles. The profile’s own brightness still scales its colors.
- **Light shortcuts** lists the Brightness key combinations and checks for saved effect names and sleep fade. Choose **Use hardware** to return to the built-in effects.
- In onboard mode, **Slot details** compares both assignment layers. **Copy lighting** lets you review a compatible background before applying it to the profile you’re editing. The onboard slot stays intact.

Choose **Typing → Echo** or **Ripple** to start the effect when the profile is active. It follows the same keyboard across USB and LIGHTSPEED. **Settings → Start at login** restores the active profile’s effect when you sign in.

Choose **Desktop** for typing outside games or **Defaults** for games to inherit it. A **Lighting** lock shares the same effects across profiles, even when a different profile is pinned.

- **Echo** lights a held key and fades on release. **Ripple** spreads from the last key pressed. Each remembers its own colors and duration per profile. **Off** keeps both sets. **G HUB colors** sets red at rest and cyan on press.
- On the PRO X TKL, you can paint **Brightness** and the four media buttons above the function keys. Echo also reacts to media presses. The two connection lights and Game Mode show keyboard status.
- **Keys** marks local colors in orange and inherited ones in gray. Click or drag to select keys. Hold Shift to add keys or Ctrl+click to toggle one. Right-click to clear a color.
- **Keys → By color** groups keys by their current color. Hover to preview the matching keys or select a row to recolor them together. Save highlights in **Key sets**.
- **Mix RGB** accepts three or six hex digits. **Saved** keeps colors across profiles, even if you cancel the edit. To remove a saved color, select it and press Delete or drag it out of the mixer.
- **Alt+click** a key to sample its color for the current selection. In the animation editor’s **Brush** mode it loads the brush immediately. You can also use **Mix RGB → Pick key**.
- **Effects** animates the background behind painted keys. Choose **Right**, **Down**, **Center out**, **Center in**, **Left** or **Up** for Color wave. Color cycle has its own Forward or Reverse order. Both have a **Saturation** slider. At zero, unpainted keys stay white at the selected brightness. **Starlight** sets the sky, star color and number of stars. **Fade** sets the time for each half of the pulse. Color edits apply to the active profile without granting typing access. **Simulate damage** flashes a red wave.
- **Effects → Audio visualizer** shows simulated bars. Fixed and Reactive remember separate colors. **Allow audio** lets this keyboard follow the default PipeWire output across profiles, including calls. **Revoke audio** stops access. Requires `pw-cat` and `pw-dump`.
- **Effects → Screen sampler** maps monitor areas to keys. In **Edit regions**, open a local picture or take a one-time **Snapshot** through Plasma. The picture stays in the editor. For live colors, start lighting and choose **Share monitor**. Sharing continues in the tray. Share again after locking, switching profiles, reconnecting, game lighting or hiding every sampled key. Monitor access needs `gst-launch-1.0` with the PipeWire plugin. Snapshots also need `pngenc`.
- In **Effects → Animations**, load a built-in template or save an editable copy. Drag across keys to paint and pull a frame’s edge to change its length. Scroll the timeline with the wheel.
- **Play** starts at the selected frame. **Screen + keyboard** temporarily previews on that keyboard alone. Press **Escape** to stop. **Apply** changes the profile named above the timeline, even if you switch profiles in the main window.
- **Power** dims the keyboard or changes its color after inactivity. Both timers count from the last input. Below 15% charge you can switch to red or turn off the lights. These settings apply to this keyboard across profiles. Previewing them affects only the drawing.
- **Effects → Sync** shares a background effect across identified PRO X TKL keyboards in the current profile. Choose Fixed, Off, Breathing, Color cycle, Color wave, Two colors or Scanner. Adjust it on either keyboard. Brightness, painted keys, typing and live access stay separate. Unlink to keep the last effect. Resetting a synced field or choosing another kind of effect unlinks that keyboard. For an offline keyboard, use **Profile settings → Changes → Unlink**.
- **Commands** finds game actions by shortcut or category. Select keys on the board to match your bindings. **Commands → Colors** lights those keys by category. Painted keys and groups keep their colors.
- **Commands → Catalog** opens a local G HUB `applications.json` or loads Logitech’s public catalog on request. Choose a title and review its shortcuts. **Use these commands** sets defaults for all variants of this game. Remap **Unbound** entries with **Use selected**. **Assignments → Game** can send shortcuts even if the keyboard has no matching keys, such as a number pad. CS2 and Dota 2 have built-in catalogs.
- **Keys → Fn row** previews what pressing F1–F12 does with and without Fn. **Apply** changes this keyboard’s setting for the current host across all profiles. Secondary actions depend on existing assignments.
- In **Keys → Game Mode**, click a key or use the arrows and Space to toggle a block. Right-click or press Delete to inherit. **Refresh** checks the switch and available keys. **Fn + Game Mode** locks or unlocks the switch.
- **Keys → Games** previews **Counter-Strike 2** health, ammo and round events or **Dota 2** health, mana and cooldowns. In **Skills** or **Items**, choose a slot and press a key or click the preview to move its light.

For live game lighting, choose **Connect** in **Setup**. For Dota 2, add `-gamestateintegration` to the game’s [Steam launch options](https://www.dota2.com/newsentry/4491783379124370818). Restart the game, apply lighting and use **Follow games** or pin the game profile. Updates stay on this computer.

[Settings → Games](docs/game-lighting.png) shows which game is sending updates. Pause one game or both to return to profile lighting without removing game files. **Disconnect** in Setup removes the link.

**Connect** adds `gamestate_integration_crosspoint.cfg` under `game/csgo/cfg` or `game/dota/cfg/gamestate_integration` in the game folder. **Disconnect** removes it if unchanged.

**Keys → Assignments** maps F1–F12 to actions. Choose a slot, select any modifiers and click an action. For a second layer, assign **Hold for G-Shift** to one key and edit the others under **G-Shift**. Unchanged slots follow their primary action. Moving G-Shift disables its previous key. Undo restores both keys.

To hold G-Shift on one device and press a control on another, enable **Shared G-Shift** on the receiving device in **Assignments** or **Actions**. Both devices need live control. The layer stays active until the last selector is released. A held control keeps its action until you release it.

Turn on **Fn inversion** under **Fn row**, then choose **Use assignments**. Unassigned keys still send F1–F12. If the whole row returns to ordinary function keys, choose **Fn row → Refresh**. Enabling inversion again resumes saved assignments.

Assignments resume when the same keyboard reconnects over USB or LIGHTSPEED. Release any held keys before pressing them again. Text macros need **Allow text** again after reconnecting. If Crosspoint reports an error, correct it and choose **Retry**. **Stop assignments** releases the row and forgets permission. Close other remappers first. Crosspoint cannot restore another app’s diversion setting.

**Sync keyboard** replaces the Game Mode list as you switch profiles. **Revert** restores your opening profile edits. Crosspoint can’t read or restore the keyboard’s previous list. To leave just the five factory blocks, choose **Fixed only** in the active profile and wait for acknowledgement before **Stop sync**.

**Experimental keyboard effects** can run on the PRO X TKL over USB or LIGHTSPEED. Quit from the tray and run `CROSSPOINT_DEVICE_EFFECTS=1 bin/crosspoint`. Apply lighting. Launch normally to turn the experiment off.

- **Effects → Keyboard ripple** reacts on the keyboard without granting typing access. Set **Typing → Off** and clear key paint. Adjust the background, step interval and saturation. The preview shows the background. Locking the screen pauses the effect.
- Breathing, forward Color cycle and Color wave can also run on the keyboard. Look for **Keyboard effect active**. Painted keys, typing overlays and games use compressed per-key updates where supported.

Typing effects react in all apps, including password fields. They pause when you lock the screen and store no keystrokes. **Off** stops reactions for this profile. **Forget typing** stops them across profiles while keeping the lights on. **Use hardware** also releases lighting and playback access.

**G502 X** · Open **Device** to compare the mouse’s current DPI and report rate with the selected profile. In onboard mode, **Slot details** lets you inspect a saved slot without activating it.

- **Buttons** compares both assignment layers. Choose **Use hardware**, then **Use slot** to switch the mouse’s buttons, sensitivity and report rate. Select the previous slot the same way to switch back.
- **Edit DPI** opens a copy of the speeds. **Apply** saves them to the profile in the editor and leaves the mouse’s onboard slots intact.

Click a point to set the default or drag it to change its speed. A numbered marker cycles through overlapping speeds. Tab to the rail and use **←** or **→** to adjust the ringed speed. **Delete** removes it unless it’s the Shift speed or the last stage.

In **Edit table**, the dots show each speed’s [G502 X stage color](https://www.logitech.com/content/dam/support/g-mice/g502-x-plus-and-g502-x-lightspeed/user-manual/g502-x-plus-and-g502-x-lightspeed-web-qsg-ap.pdf#page=9) after sorting. **DPI sets** saves the stages, Default and Shift for reuse across games.

**Test DPI** lets you try the current pointer speed. A hit moves the target. A miss leaves it in place and shows how far off you clicked. Press **Esc** to stop or use **Edit table** to adjust sensitivity.

Changing DPI takes effect as soon as the profile is active. Choose **Apply DPI** to use the saved speed without editing it. Use **DPI −** or **DPI +** under the diagram to try another stage. Choose **Set as Shift** to keep it as the temporary speed for the paddle. Leaving the editor or locking the screen ends the trial.

**Use buttons and rate** follows the active profile until you stop software control or quit Crosspoint. If the mouse or active profile changes during confirmation, reopen the request. After approval you can switch games without confirming again.

Stopping restores the previous buttons and rate unless they changed outside Crosspoint. If virtual input fails, Crosspoint keeps live DPI. Fix the input error and choose **Use buttons and rate** again.

If a connection lacks the saved rate, Crosspoint uses the mouse’s starting rate and keeps your button assignments. The unavailable rate stays saved for the next compatible connection.

On the G502 X, the rear thumb button (**G4**) goes back and the front one (**G5**) goes forward. Press the wheel (**G3**) for middle click or tilt it to scroll horizontally. **Pass through** sends the raw software-mode button, which can differ from the usual action. **Disabled** suppresses it.

Choose **Buttons → Actions** for shortcuts, media controls and macros. Live DPI and software control resume on reconnect. Choose **Use hardware** while disconnected to cancel.

**Scroll trial** · In the sample editor, try **Buttons → Scroll**. For example, leave scrolling unchanged on Primary and assign volume up and down on G-Shift. Each notch sends one action. The trial has only been tested with simulated reports. On hardware, both the resident and editor need `CROSSPOINT_WHEEL_TEST=1` at startup, plus live DPI and software control. Stop software control to restore the original wheel mode.

In **Actions**, assign **Hold for G-Shift** to a primary button. Switch to **G-Shift** to edit the other buttons. For a second action on a **Pass through** button, first choose its usual click or **Disable** on Primary. **DPI Shift** changes speed while held. **Go to Shift DPI** stays at that speed after release.

### Keyboard and mouse actions

Choose a control and click an action, or drag the action onto the control. Drag between controls to copy a binding. Right-click a control or press **Shift+F10** for its options.

- **Mouse** includes **Double-click** and four scroll directions. Hold to scroll one notch every 100 ms. Double-click counts as two steps in a macro.
- **Plasma** shows the default key combinations. If you customized one, assign your own chord. **Game** copies the current shortcut.
- **System → Battery level** shows the keyboard or mouse’s latest tray reading when you press its assigned control. It works with low-battery warnings off. Keep desktop notifications enabled.
- **System → Cycle audio output** or **Cycle audio input** changes the desktop default once per press using `pactl`.
- **System → Launch shortcuts** opens programs, files, folders or web pages. Choose **New shortcut**, pick a target and enter one argument per row for programs. Editing a shortcut affects every linked control and macro. Deleting it resets direct assignments and pauses affected macros until you repair or remove the step.
**Profile Cycle** switches between a game’s enabled profiles. Assign it to a key or mouse button across all variants. **Undo** restores the previous bindings together. Each press updates **Use for game** and moves an existing pin.

On the G502 X, **G9** normally cycles the mouse’s onboard slots. Under software control it starts disabled. Choose **Buttons → G4 · G5 · G9 → Actions** on the G9 row and select **Profile Cycle** to switch game profiles.

**Macro → Record input** captures keys while the editor has focus. Click or scroll on the recording pad to include mouse input. Release all keys and buttons before pressing Escape. Stopping early drops the unfinished group.

To hold a key across other steps, choose **Split pair** on a tap or **Split keys** on a shortcut. Move the **Up** step after the other actions. **Custom delays** shows recorded timing. Double-click a duration or gap to edit it in milliseconds. Enter applies the number and Escape cancels it. A zero gap between actions uses 25 ms. **Group keys** folds the list without changing playback.

Shift-click selects a range. Ctrl-click adds rows or keeps your selection when switching sections. Drag rows to reorder them or drop them on a section button. **Ctrl+C** and **Ctrl+X** keep a copy until you close the editor. **Ctrl+V** appends it to the open section. Right-click a row to paste after it.

**Save + link** shares the macro across a game’s profiles. Find it by name in **Assignments** and drag it to another control. **Shared macros** shows where it’s used and lets you make a copy for another game. Deletion restores each linked control’s original action. Use **Keep copy** first to preserve a binding. For a private assignment, switch **Linked** to **This slot only**. Use **Templates** to save drafts for reuse across games.

Choose **Once**, **Repeat while held**, **Toggle** or **Sequence**. Sequence runs press, hold and release. Even a tap plays the hold section once.

Press again during playback to queue one more run. Further presses merge into that one. **Toggle** stops on the second press. Text macros ignore overlapping presses. **Stop macros** cancels active and queued runs on this device. Middle-click the tray icon to stop them everywhere.

Keyboard and mouse assignments use Linux `/dev/uinput`. They pause when Plasma locks. If access is unavailable, the editor still saves your assignments.

**Macro → System → Launch shortcuts** adds a launch step. It runs once per activation. **Each pass** repeats it at most once a second. Later keys go to the focused window, which might still be the previous app. If you edit the target mid-run, press again to use the change. Backups keep the shortcut ID only.

**Macro → Text + emoji** adds a plain text block. Tab inserts a tab and each line break sends Enter. Keep passwords out of macros and backups. They store the text in readable form.

To play a text macro, activate its profile and device assignments, then choose **Assignments → Allow text** and approve keyboard access in Plasma. Focus the destination before pressing the assigned control. One device can type at a time. **Stop text** or locking the screen ends access. Text requires libei 1.6 or newer and a desktop that supports Unicode input through the Remote Desktop portal.

**Quit** releases lighting and restores mouse settings. On launch, Crosspoint resumes lighting and DPI for the active profile. **Use hardware** cancels automatic control across profiles for that device. Crosspoint leaves onboard profile memory alone.

### PRO X 2

Choose **Start 7.1 output** to test speaker positions in **Listen**. Tests use the selected headset and its active profile. For game audio, select **Crosspoint 7.1** for the game in Plasma’s volume mixer.

- With **Spatial** selected, open **Listen → Modes** to choose a room for surround and a separate stage for stereo. If both play through Crosspoint 7.1, the room applies to the mix.
- **Levels** adjusts individual channels. **EQ** offers eight presets and five adjustable bands. **My curves** saves a mix for reuse across profiles.
- **Onboard EQ** shows the headset’s current and saved curves. Amber profile gains differ from the saved curve. **Bypass** skips software processing and leaves the headset EQ in place.
- **Mixer** and **Mic** follow volume and mute changes in Plasma. **Sidetone** sets how much of your own voice you hear in the headset. Choose **Apply** to change the headset across profiles or **Refresh** to discard the edit.
- **Device** shows headset and receiver firmware. On supported headsets, choose **Mic noise reduction → On** or **Off**, then **Apply**. This changes the microphone across profiles. The software filters under **Mic** stay as configured.
- **Power** reads the headset battery and automatic shutdown delay. Choose how long the headset stays on without audio, or **Never**. **Apply** changes the headset across profiles.
- **Mic → Record** captures up to 30 seconds. Use **Play loop** to compare **Original** and **Processed**. These buttons and **Test level** affect only the preview. Leaving Mic, locking the screen or losing the headset connection clears the take.
- **Cleanup** shapes speech. **Effects** mixes two voices, chorus, flanger or phaser, ring modulation, delay and reverb. Enable the second voice to hear chorus. Each page saves its own presets. **Bypass** turns off processing for the preview and live input. Release it to resume editing effects.
- **Mic → Start voice input** creates **Crosspoint Voice**. Select it in the game or chat app. It follows the active profile even with Crosspoint in the tray. Reconnecting the same receiver restores the input and respects mute.
- **Stop voice input**, screen lock, suspend and quitting remove the virtual microphone. Apps may switch to another mic. After unlocking or waking, choose **Start voice input** again.
- If the receiver or a channel disconnects, Crosspoint keeps the game connected and pauses the affected audio. It resumes with the active profile once it verifies the receiver and all channels. Move the game back before stopping the output or quitting Crosspoint.

Headset audio uses PipeWire with the PulseAudio service, WirePlumber and the `pactl`, `pw-cli`, `pw-dump`, `pw-link` and `pw-cat` tools. Spatial playback uses OpenAL Soft. Voice input uses PipeWire’s filter chain and the bundled `crosspoint-voice.so`.

## Settings and startup

Open [Settings](docs/settings.png) with the gear or **Ctrl+,**. **Start at login** is off by default. Enable it to start in the system tray. **Close to tray** keeps game switching active while the editor is closed. Open Crosspoint again from the launcher or tray to return to the same session. **Ctrl+Q** quits.

Battery levels stay visible in the tray with notifications off. For the PRO X 2, the hours left are an estimate based on charge and [rated battery life](https://www.logitechg.com/en-us/shop/p/pro-x-2-wireless-headset.981-001268).

**Receiver only** means the adapter is connected but the headset hasn’t connected to it. If the light flashes blue, use the Bluetooth button on the left earcup to [switch to LIGHTSPEED](https://support.logi.com/hc/en-001/articles/13086122976151-How-do-I-switch-between-Bluetooth-and-LIGHTSPEED-connectivity-mode-on-the-PRO-X-2-headset) (cyan), then choose **Device → Refresh**. For a replacement adapter, follow [Logitech’s headset pairing instructions](https://support.logi.com/hc/en-us/articles/13086404966423-How-to-pair-your-PRO-X3-PRO-X2-PRO-X-headset-to-a-new-LIGHTSPEED-wireless-adapter).

Under [Settings → Notifications](docs/notifications.png), choose whether Plasma shows changes to mouse DPI and report rate, headset EQ or surround. Battery alerts at 30% and 15% require confirmed discharge from Linux or the headset receiver. Pausing desktop notifications keeps your choices.

If there’s no tray, Crosspoint opens a window and quits when you close it. Use `bin/crosspoint --tray` for a single background launch or `bin/crosspoint --settings` to open settings.

## CLI and MCP

Use `bin/crosspoint --cli` to inspect saved profiles without opening the editor. `list_devices` shows local names, saved keyboard permissions and power timers in minutes. Use the device ID for commands, even after renaming it.

Other Logitech peripherals can show their charge in the tray when Linux reports a battery percentage through HID++. These readings appear under `batteryOnly` and have no editable profile.

If a USB device has no serial number, keep Crosspoint running so it can match the cable connection to your saved profile. Wait for `identified` to become true before using that ID for edits.

```sh
bin/crosspoint --cli list_devices
bin/crosspoint --cli keyboard_status --device DEVICE_ID
bin/crosspoint --cli list_profiles
bin/crosspoint --cli led_sdk_status --profile GAME
bin/crosspoint --cli list_presets
bin/crosspoint --cli list_fields --profile Desktop
bin/crosspoint --cli list_fields --profile Desktop --panel voice
bin/crosspoint --cli list_fields --profile GAME --panel commands
bin/crosspoint --cli inspect_profile --profile Desktop --device DEVICE_ID --field typing --field k:W
```

`list_fields --profile GAME --panel commands` includes `commandLabels` for imported shortcuts and categories. Use the field IDs as returned when editing them.

`keyboard_status` shows remembered permissions in `savedAccess`. Check `live.effect` and `live.listening` to see whether the tray is listening for Echo or Ripple. If lighting pauses, `live.reason` can identify a missed read, a control or color timeout, or an unconfirmed release. The check never starts the tray.

`list_fields --profile Desktop --panel lighting` lists `waveDirection` choices under `waveDirections`. Set `reverse` for Color cycle.

Echo uses `restColor`, `echoColor` and `fade`. Typing Ripple uses `typingRippleRest`, `typingRipplePress` and `typingRippleFade`. Both durations are in milliseconds. `rippleColor` and `ripplePeriod` control the keyboard’s own background effect.

Omit `--field` to see saved overrides. Each field shows its value, source and where an edit would go. A hidden local value will return when you unlock its panel. Pass `--revision` with the previous result to detect changes.

Use `read_preset --kind builtInAnimations --name "Ocean Wave"` for a template or `--kind animations` for a saved sequence. Add `--field pattern --frames` to `inspect_profile` for a profile’s current animation.

`preview_preset` and `apply_preset` support `create`, `replace`, `duplicate`, `rename` and `delete`. Create and replace use the full `fields` object from `read_preset` as `--values`. Duplicate and rename take `--to`. Duplicating a `builtInAnimations` template saves an editable copy in `animations`. Preset edits leave profiles alone. Use `--values=-` or `--changes=-` to read large edits from stdin.

To enable Echo on Desktop, preview the destination first. A locked lighting panel may affect several games.

```sh
changes='[{"profile":"Desktop","op":"set","field":"typing","value":"echo"}]'
bin/crosspoint --cli preview_changes --device DEVICE_ID --changes "$changes"
bin/crosspoint --cli apply_changes --device DEVICE_ID --changes "$changes" --revision PREVIEW_REVISION
```

For synced effects, `lightingGroup` lists the linked devices. Preview results label additional devices in `writes` and `affected`. Use the editor to change the group, reset a linked field or switch to an effect with different controls.

Close the editor before saving. The tray can stay open. Review the changed fields and use the revision from the preview. Save the returned `undo` arguments to reverse the batch before making other edits. Setting a value back to its inherited value resumes inheritance. Use `keep` to pin the current value or `clear` to follow the parent. Both omit `value`. Use `clear_local` or `store_local` to edit a profile’s own override behind a lock.

### Mouse buttons and function keys

Use `--panel buttons` for a mouse or `--panel assignments` for a keyboard. For example, to put Play/Pause on F8 on Desktop, run

```sh
bin/crosspoint --cli list_bindings --panel assignments
changes='[{"profile":"Desktop","field":"assign:F8","op":"set","value":"media:play"}]'
bin/crosspoint --cli preview_bindings --panel assignments --device DEVICE_ID --changes "$changes"
bin/crosspoint --cli apply_bindings --panel assignments --device DEVICE_ID --changes "$changes" --revision PREVIEW_REVISION
```

Check `impact` before saving. One assignment can put Crosspoint in charge of all twelve function keys if you already enabled access. When moving G-Shift, clear the old selector in the same batch and check which other devices will respond. Use the editor for macros, scripts and shortcuts.

To assign Profile Cycle across a game and its variants, send one change with `"op":"cycle"` and omit `value`.

### Profiles and switching

To make a second profile for the same game, supply the source and the game it belongs to.

```sh
bin/crosspoint --cli preview_profile --op duplicate --profile Race --name Quiet --group Race
bin/crosspoint --cli apply_profile --op duplicate --profile Race --name Quiet --group Race --revision PREVIEW_REVISION
```

Use `create` without a source for a blank profile. For a new game, replace `--group` with `--ids '["123","org.example.game"]'` or omit both for manual selection. Duplicates keep explicit overrides and share macros within a game. Copies across games get independent macros. Use the editor to copy protected actions. To rename a profile, use `--op rename --profile Quiet --name Night`. The returned `undo` works with `apply_profile` while the saved state is unchanged.

To change which apps activate an existing game, supply its complete list of IDs. All variants share the list.

```sh
bin/crosspoint --cli preview_matches --profile Race --ids '["123","org.example.launcher"]'
bin/crosspoint --cli apply_matches --profile Race --ids '["123","org.example.launcher"]' --revision PREVIEW_REVISION
```

Use `--state paused` or `--state enabled` to suspend or resume matching without changing the IDs. Use `--ids '[]'` for manual selection. Pins still take precedence. If a save reports an owner conflict, reopen the editor to pick up the saved rules.

Use `list_backups --profile Race` to find a backup’s ID and version. Omit the profile to include backups from deleted profiles.

```sh
bin/crosspoint --cli preview_backup --op restore --profile Race --backup ID --version VERSION
bin/crosspoint --cli apply_backup --op restore --profile Race --backup ID --version VERSION --revision PREVIEW_REVISION
```

`restore` saves a recovery copy first. Use `undoTool` with the returned `undo` arguments to restore the previous settings and macro links. Use `--op create --profile Race` to save a backup, `--op copy --name Practice` to recover one under a new name, or `--op delete` to remove a backup permanently. Copy and delete also need the backup ID and version.

To resume automatic switching and select a saved variant when its game has focus, use the profile name from `list_profiles`.

```sh
changes='[{"op":"unpin"},{"op":"use","profile":"Quiet"}]'
bin/crosspoint --cli preview_routing --changes "$changes"
bin/crosspoint --cli apply_routing --changes "$changes" --revision PREVIEW_REVISION
```

`pin` holds a profile across games. `default` changes a game’s fallback and keeps its current selection. Disabling a selected variant with `disable` restores the fallback and clears any pin on that variant. Use `enable` to make it selectable again.

To share a panel, use `lock` with `profile`, `device` and a panel from `list_devices` → `lockablePanels`. Use `unlock` with just `device` and `panel` to restore local values. Change owners by unlocking and locking in one batch. Assignments and mouse button locks require the editor.

Keyboard power applies across profiles. `power_status` shows the saved plan and what the tray is currently monitoring. This example dims after two minutes and switches off after ten. Use `--replace --settings '{}'` to reset both timers and low-battery behavior.

```sh
bin/crosspoint --cli power_status --device DEVICE_ID
plan='{"idle":2,"dark":10,"effect":"dim","level":25}'
bin/crosspoint --cli preview_power --device DEVICE_ID --settings "$plan"
bin/crosspoint --cli apply_power --device DEVICE_ID --settings "$plan" --revision PREVIEW_REVISION
```

Start `bin/crosspoint-mcp` over stdio for inspection and previews. Add `--allow-edits` to save changes and manage profiles and backups. Use `query` with `list_profiles`, `list_backups` or `list_fields` to narrow the list. Repeat a paged request with its `cursor`. CLI output stays JSON. For typed MCP replies, pass `output: "json"`. Only `list_devices` scans hardware. Switching profiles can activate existing bindings and approved scripts on devices already under control. Access permissions stay unchanged.

## Local files

Back up `~/.config/crosspoint/` as a unit. It holds matching rules, panel locks, per-profile lighting and DPI requests, keyboard and playback access, power choices, guide progress and saved swatches in `profiles.json`, individual overrides under `profiles/`, hashed device associations in `connections.json`, selected game command sets under `commands/`, reusable key sets in `designs.json`, Game Mode presets in `game-mode.json`, animations in `animations.json`, shared Lua sources under `scripts/` with links and per-device approvals in `profiles.json`, shared macros under `macros/`, macro templates in `macros.json`, launch shortcuts in `shortcuts.json`, DPI sets in `sensitivity.json`, EQ curves in `equalizers.json`, voice presets in `voices.json` and `voice-effects.json` and window settings in `crosspoint.conf`. **Start at login** adds `~/.config/autostart/crosspoint.desktop` and `crosspoint.desktop.sh` beside it. The script waits up to 90 seconds for the drive containing Crosspoint. Qt caches live under `~/.cache/crosspoint/crosspoint/`. The [XDG overrides](../../README.md#local-files) apply.
