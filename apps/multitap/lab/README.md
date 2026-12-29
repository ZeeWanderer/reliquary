# Remote Play input lab

This small Linux game compares Steam's normal merged mouse and keyboard with
[Remote Play Together Direct Input](https://partner.steamgames.com/doc/api/ISteamRemotePlay#BEnableRemotePlayTogetherDirectInput).
The game itself receives the events. This cannot change how another game handles input.

From the repository root, run the offline checks and launch the simulation.

```sh
make test multitap
build/local/bin/test-multitap-direct --demo
```

**Tab** selects a guest while merged. **Enter** starts a 20-second trial.
The first simulated guest traces an ellipse with absolute positions. The second
uses relative motion. A filled dot shows a left click and an outer ring shows Space.

## Live comparison

1. Use your own [Steamworks test app](https://partner.steamgames.com/doc/sdk/api)
   with Remote Play Together enabled. Launch the test binary through that app's
   Linux launch configuration with arguments `--live /absolute/path/to/libsteam_api.so`.
   Supply the Linux Steamworks SDK 1.65 library or a compatible version exporting
   `SteamRemotePlay_v004`. The lab ships no Steam binaries and sets no app ID.
2. Invite a consenting tester through Steam. Allow their mouse and keyboard in
   the overlay, then close it. Keep the host mouse still. Press **B** for a
   20-second merged baseline. Ask the tester to trace
   the ring and click or tap Space at each dot.
3. Select the guest and press **Enter**. Repeat the exercise and compare motion
   on both screens. Each mode retains the largest interval between motion events
   delivered to the game. Keep moving continuously. Pauses, Qt event compression,
   timer delays and Steam batching all affect these gaps. Events in one Steam poll
   share a timestamp. The display cannot measure network latency.

Direct Input takes over **all** guests' mouse and keyboard delivery. Only the
chosen guest drives the exercise. **M** and **K** filter that guest's events
locally. Steam owns the actual permissions. Moving the host mouse gives the host
one second of exclusive control after the last movement.

**Esc**, timeout, focus loss, opening the overlay, a guest joining or leaving,
and normal shutdown restore merged delivery. Press **Enter** to retry. The lab
doesn't send desktop input, collect text or record a key history.

The Linux v004 layout follows the SDK's `isteamremoteplay.h`. Each 64-byte input
starts with a session ID and type, followed by the payload at byte 8. The lab
uses motion (1), mouse down/up (2/3, left button 1) and key down/up (5/6,
USB Space scancode 44). Other keys and wheel events are discarded. The API
doesn't report individual permission switches to the receiver. Use **M** and
**K** to exercise revocation locally.
