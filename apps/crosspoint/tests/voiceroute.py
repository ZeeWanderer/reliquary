"""Exercise the game microphone on a private PipeWire graph with no hardware monitors."""

from array import array
from contextlib import ExitStack
import json
import math
import os
from pathlib import Path
import select
import shutil
import subprocess
import sys
import tempfile
import time

from micstream import nodes
from playback import channel_pairs, duplicate_address, eventually, kill, run


def sources():
    return {s["name"]: s for s in nodes("sources")}


def graph():
    data = json.loads(run("pw-dump"))
    devices = {n["id"]: n["info"] for n in data if n["type"] == "PipeWire:Interface:Node"}
    names = {i: node["props"]["node.name"] for i, node in devices.items()}
    states = {names[i]: node["state"] for i, node in devices.items()}
    links = {(names[link["info"]["output-node-id"]], names[link["info"]["input-node-id"]])
             for link in data if link["type"] == "PipeWire:Interface:Link"}
    return states, links


def test(tmp, binary, plugin):
    if str(tmp) != os.getenv("CROSSPOINT_PRIVATE_VOICE") or str(tmp) != os.getenv("PIPEWIRE_RUNTIME_DIR"):
        raise RuntimeError("Run only in a private audio session")
    with ExitStack() as stack:
        def start(*args, **kwargs):
            proc = subprocess.Popen(args, **kwargs)
            stack.callback(kill, proc)
            return proc

        server = start("pipewire")
        eventually(lambda: (tmp / "pipewire-0").is_socket())
        policy = start("wireplumber", "-p", "policy")
        start("pipewire-pulse")
        eventually(lambda: (tmp / "pulse/native").is_socket())

        def microphone(sink, source, create=True, stereo=False):
            positions = "front-left,front-right" if stereo else "mono"
            layout = ["channels=2" if stereo else "channels=1", "channel_map=" + positions]
            if create:
                run("pactl", "load-module", "module-null-sink", "sink_name=" + sink, *layout)
            return run("pactl", "load-module", "module-remap-source", "master=" + sink + ".monitor",
                       "source_name=" + source, *layout, "master_channel_map=" + positions)

        mic = microphone("signal", "alsa_input.receiver")
        microphone("other", "alsa_input.other")
        run("pactl", "set-default-sink", "other")
        run("pactl", "set-default-source", "alsa_input.other")
        eventually(lambda: run("pactl", "get-default-source") == "alsa_input.other")
        assert server.poll() is None and policy.poll() is None

        def new_fixture():
            receiver = sources()["alsa_input.receiver"]["properties"]["object.serial"]
            env = dict(os.environ, CROSSPOINT_TEST_RECEIVER=str(receiver),
                       PATH=str(tmp) + os.pathsep + os.environ["PATH"])
            return start(binary, plugin, stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0, env=env)

        fixture = new_fixture()
        name = "crosspoint_voice_" + "c" * 24
        capture = name + ".input"

        def receive():
            assert select.select([fixture.stdout], [], [], 5)[0], "No microphone report"
            line = fixture.stdout.readline()
            assert line, f"Voice route fixture exited: {fixture.poll()}"
            assert run("pactl", "get-default-source") == "alsa_input.other"
            assert run("pactl", "get-default-sink") == "other"
            return json.loads(line)

        def post(**data):
            fixture.stdin.write((json.dumps(data) + "\n").encode())
            state = receive()
            if "stop" not in data and "activity" not in data:
                assert state["status"].startswith(data.get("profile", "Desktop")), state
            return state

        first = post(level=100)
        assert first["enabled"] and not first["error"] and not first["inUse"], first
        assert first["voiceStages"] == []
        serial = first["serial"]
        assert serial > 0
        endpoint = eventually(lambda: sources().get(name))
        assert int(endpoint["properties"]["object.serial"]) == serial
        assert endpoint["channel_map"] == "mono" and endpoint["sample_specification"].endswith("1ch 48000Hz")

        def idle():
            states, _ = graph()
            return all(states.get(n) in ("idle", "suspended") for n in (name, capture, "alsa_input.receiver"))

        eventually(idle)
        raw = ["--raw", "--rate", "48000", "--format", "f32", "--latency", "256",
               "--channels", "1", "--channel-map", "MONO"]

        def tone(target, amplitude):
            data = stack.enter_context(tempfile.TemporaryFile())
            cycle = array("f", (amplitude * math.sin(math.tau * i / 80) for i in range(80)))
            data.write(cycle.tobytes() * (600 * 30))
            data.seek(0)
            return start("pw-cat", "-p", *raw, "--target", target, "-", stdin=data)

        def check(state, listening):
            assert state["enabled"] and not state["error"] and state["serial"] == serial, state
            assert state["inUse"] == listening, state

        def listen():
            data = stack.enter_context(tempfile.TemporaryFile())
            guest = start("pw-cat", "-r", *raw, "--target", str(serial), "-P", "{node.name=game}",
                          "-", stdout=data)
            check(receive(), True)
            return guest, data

        def measure(data, level, amplitude=.25, attached=False):
            # Inspect fresh samples without moving the writer's file offset.
            # Retain the same open game stream while changing DSP controls.
            start = data.tell()
            started = time.monotonic()
            end = eventually(lambda: pos if (pos := data.tell()) >= start + 4 * 24000 else None)
            elapsed = time.monotonic() - started
            samples = array("f")
            samples.frombytes(os.pread(data.fileno(), 4 * 4800, end - 4 * 4800))
            mean = sum(samples) / len(samples)
            peak = max(map(abs, samples))
            expected = amplitude * ((.95 * level + 5) / 100) ** 3 if level is not None else 0
            rms = math.sqrt(sum(v * v for v in samples) / len(samples))
            target = expected / math.sqrt(2)
            if not (abs(mean) < .001 and abs(peak - expected) < .001 and abs(rms - target) < .003):
                # A dropped graph quantum and an incorrect gain can both lower
                # RMS. Report gaps in the synthetic tone without retrying it.
                zeros = longest = 0
                for value in samples:
                    zeros = zeros + 1 if abs(value) < 1e-6 else 0
                    longest = max(longest, zeros)
                raise AssertionError(dict(mean=mean, peak=peak, expected_peak=expected,
                                          rms=rms, expected_rms=target, longest_silent_frames=longest,
                                          frames=(end - start) // 4, elapsed=elapsed, graph=graph()))
            _, links = graph()
            # No self-loop, speaker monitoring or fallback to the default mic.
            actual = {edge for edge in links if name in edge or capture in edge or "game" in edge}
            wanted = {(name, "game")}
            if level is not None or attached:
                wanted.add(("alsa_input.receiver", capture))
            assert actual == wanted, actual

        player = tone("signal", .25)
        guest, data = listen()
        measure(data, 100)
        assert post(activity=True)["voiceStages"] == []
        processed = post(level=75)
        check(processed, True)
        assert processed["voiceStages"] == ["voiceOutput"], processed
        measure(data, 75)
        check(post(profile="Game", level=50), True)
        measure(data, 50)
        for target in ("alsa_input.receiver", name):
            run("pactl", "set-source-mute", target, "1")
            measure(data, 50, 0)
            assert post(activity=True)["voiceStages"] == []
            run("pactl", "set-source-mute", target, "0")
            measure(data, 50)
            assert post(activity=True)["voiceStages"] == ["voiceOutput"]

        # A second listener leaves the active stream and its gain intact.
        extra = start("pw-cat", "-r", *raw, "--target", str(serial), "-P", "{node.name=chat}",
                      "-", stdout=subprocess.DEVNULL)
        eventually(lambda: (name, "chat") in graph()[1])
        kill(extra)
        eventually(lambda: (name, "chat") not in graph()[1])
        measure(data, 50)
        # Keep the game listening with a full delay line. A second client
        # must start silent, including the very first graph quantum. A
        # steady-state measurement alone would miss an old block at attach.
        delayed = post(profile="Game", delay=800)
        check(delayed, True)
        assert delayed["voiceStages"] == ["voiceFxDelay"], delayed
        for target in (str(serial), name, "0"):
            before = data.tell()
            eventually(lambda: data.tell() >= before + 4 * 48000)
            playing = array("f", os.pread(data.fileno(), 4 * 4800, before + 4 * 43200))
            assert max(map(abs, playing)) > .15, "Delay line never filled"
            with tempfile.TemporaryFile() as recording:
                extra = start("pw-cat", "-r", *raw, "--target", target, "-P", "{node.name=chat}",
                              "-", stdout=recording)
                if target == "0":
                    # An unconnected patch-bay client has no target.object.
                    def port(direction, node):
                        return next((p for p in run("pw-link", direction).splitlines()
                                     if p.startswith(node + ":")), None)
                    incoming = eventually(lambda: port("-i", "chat"))
                    run("pw-link", port("-o", name), incoming)
                eventually(lambda: recording.tell() >= 4 * 52800)
                kill(extra)
                samples = array("f", os.pread(recording.fileno(), 4 * 52800, 0))
                assert max(map(abs, samples[:24000])) < .001, ("Previous listener's delayed audio", target)
                assert max(map(abs, samples[48000:])) > .15, ("Missing fresh audio", target)
            eventually(lambda: (name, "chat") not in graph()[1])
        check(post(profile="Game", level=50), True)
        check(post(profile="Desktop"), True)
        measure(data, 75)
        check(post(share=True), True)
        measure(data, 50)
        check(post(share=False), True)
        measure(data, 75)
        bypass = post(profile="Game", all=True)
        check(bypass, True)
        assert bypass["voiceStages"] == ["voiceBypass"], bypass
        measure(data, 100)
        check(post(profile="Desktop"), True)
        measure(data, 75)
        # Delay a single control write across another profile switch. The
        # graph stays live and reports the newest verified profile only.
        shim = tmp / "pw-cli"
        waiting, release = tmp / "writing", tmp / "continue"
        shim.write_text('#!/bin/sh\ntouch "$HOME/writing"\n'
                        'while [ ! -f "$HOME/continue" ]; do sleep .01; done\n'
                        'exec "' + shutil.which("pw-cli") + '" "$@"\n')
        shim.chmod(0o700)
        fixture.stdin.write(b'{"profile": "Game"}\n')
        eventually(waiting.exists, timeout=1)
        fixture.stdin.write(b'{"profile": "Desktop"}\n')
        time.sleep(.2)  # The profile debounce is 60 ms.
        release.touch()
        final = receive()
        assert final["status"].startswith("Desktop"), final
        check(final, True)
        shim.unlink()
        measure(data, 75)
        kill(guest)
        kill(player)
        check(receive(), False)
        eventually(idle)

        # Reconnect and lose the selected device while another live input
        # is the desktop default. The game must keep receiving silent frames.
        player = tone("signal", .125)
        tone("other", .5)
        guest, data = listen()
        measure(data, 75, .125)
        # Check the first half second too. A stale block from the previous
        # listener would be twice as loud even if later measurements pass.
        onset = array("f")
        onset.frombytes(os.pread(data.fileno(), 4 * 24000, 0))
        assert max(map(abs, onset)) < .125 * .7625 ** 3 + .001
        run("pactl", "unload-module", mic)
        lost = receive()
        assert lost["enabled"] and lost["error"] and not lost["inUse"] and not lost["serial"], lost
        assert int(sources()[name]["properties"]["object.serial"]) == serial
        measure(data, None)
        # With one physical stand-in left, cycling must not make the
        # temporary, silent input the new desktop default.
        fixture.stdin.write(b'{"cycle": true}\n')
        assert "Only one audio input" in receive()["error"]
        # A same-name replacement cannot inherit access. Audio from the
        # other source is four times louder, making any fallback observable.
        wrong = microphone("other", "alsa_input.receiver", create=False)
        assert not select.select([fixture.stdout], [], [], 1.9)[0]
        measure(data, None)
        run("pactl", "unload-module", wrong)
        fixture.stdin.write(b'{"profile":"Game"}\n')

        def receiver_state():
            source = sources()["alsa_input.receiver"]
            return source["properties"]["object.serial"], source["mute"]

        def replug(stereo=False, muted=False):
            # A remap can be listed before its backing stream is connected.
            # Publish only the new source, with its initial mute in effect.
            eventually(lambda: "alsa_input.receiver" not in sources())
            sink = "stereo" if stereo else "signal"
            module = microphone(sink, "alsa_input.receiver", create=False, stereo=stereo)
            eventually(lambda: (sink, "input.alsa_input.receiver") in graph()[1])
            current = eventually(lambda: sources().get("alsa_input.receiver"))
            if muted:
                run("pactl", "set-source-mute", str(current["index"]), "1")
                expected = (current["properties"]["object.serial"], True)
                eventually(lambda: receiver_state() == expected)
            (tmp / "receiver").write_text(str(current["properties"]["object.serial"]))
            return module

        # Even with a game still listening, reconnect must respect a fresh
        # mute and the profile selected while the receiver was away.
        mic = replug(muted=True)
        muted = receiver_state()
        assert muted[1], muted
        restored = receive()
        check(restored, True)
        assert restored["status"].startswith("Game"), restored
        assert receiver_state() == muted, (muted, receiver_state())
        measure(data, None, attached=True)
        run("pactl", "set-source-mute", "alsa_input.receiver", "0")
        measure(data, 100, .125)
        run("pactl", "unload-module", mic)
        assert not receive()["inUse"]
        kill(guest)
        fixture.stdin.write(b'{"profile":"Desktop"}\n')
        mic = replug()
        check(receive(), False)
        # The remapped test source runs whenever its backing sink plays,
        # independently of clients. Release the tone before checking idle.
        kill(player)
        eventually(idle)
        player = tone("signal", .125)
        guest, data = listen()
        measure(data, 75, .125)
        run("pactl", "unload-module", mic)
        assert not receive()["inUse"]
        kill(guest)
        kill(player)
        assert post(stop=True)["stopped"]
        eventually(lambda: name not in sources() and capture not in graph()[0])
        fixture.stdin.close()
        assert fixture.wait(timeout=2) == 0

        # A stereo source exposes two physical ports to the mono filter.
        # Relink both channels on return with the same game listener.
        (tmp / "receiver").unlink()
        mic = microphone("stereo", "alsa_input.receiver", stereo=True)
        fixture = new_fixture()
        serial = post(level=100)["serial"]
        player = tone("stereo", .125)
        guest, data = listen()
        run("pactl", "unload-module", mic)
        assert receive()["error"]
        replug(stereo=True)
        check(receive(), True)
        stereo_pairs = [("FL", "FL"), ("FR", "FR")]
        assert channel_pairs("alsa_input.receiver", capture) == stereo_pairs
        measure(data, 100, .125)

        # Keep the same listener and USB source. Losing just the right side
        # must close the gate until both physical channels are linked again.
        linker = tmp / "pw-link"
        linker.write_text("#!/bin/sh\nexit 1\n")
        linker.chmod(0o700)
        run("pw-link", "-d", "alsa_input.receiver:capture_FR", capture + ":input_FR")
        lost = receive()
        assert lost["enabled"] and lost["error"] and not lost["inUse"] and not lost["serial"], lost
        assert channel_pairs("alsa_input.receiver", capture) == [("FL", "FL")]
        assert receive()["error"]
        measure(data, None, attached=True)
        linker.unlink()
        run("pw-link", "-P", "-w", "alsa_input.receiver:capture_FR", capture + ":input_FR")
        check(receive(), True)
        assert channel_pairs("alsa_input.receiver", capture) == stereo_pairs
        assert guest.poll() is None
        measure(data, 100, .125)

        # An output can shadow the capture stream's address even though
        # it could never be selected as the physical microphone.
        duplicate = duplicate_address(capture)
        run("pw-link", "-d", "alsa_input.receiver:capture_FR", capture + ":input_FR")
        assert receive()["error"]
        assert receive()["error"]
        assert channel_pairs("alsa_input.receiver", capture) == [("FL", "FL")]
        measure(data, None, attached=True)
        run("pactl", "unload-module", duplicate)
        check(receive(), True)
        assert guest.poll() is None
        assert channel_pairs("alsa_input.receiver", capture) == stereo_pairs
        measure(data, 100, .125)

        # Simulate a hung control update while a client listens. Screen lock
        # and Stop use the same destructor. Neither may wait for pw-cli's
        # 1.4 second deadline or leave the graph recording behind it.
        marker = tmp / "stalled-pid"
        shim = tmp / "pw-cli"
        shim.write_text('#!/bin/sh\necho "$$" > "$HOME/stalled-pid"\nexec sleep 20\n')
        shim.chmod(0o700)
        fixture.stdin.write(b'{"level": 50}\n')
        pid = eventually(lambda: marker.read_text().strip() if marker.exists() else "")
        # Stop must dispose of the graph even with an active listener.
        assert Path("/proc", pid).exists()
        fixture.stdin.write(b'{"stop": true}\n')
        assert select.select([fixture.stdout], [], [], .7)[0], "A stalled helper blocked Stop"
        assert receive() == {"stopped": True}
        eventually(lambda: name not in sources() and not Path("/proc", pid).exists(), timeout=.7)
        kill(guest)
        kill(player)
        fixture.stdin.close()
        assert fixture.wait(timeout=2) == 0


if __name__ == "__main__":
    if len(sys.argv) == 3:
        if not all(shutil.which(tool) for tool in (
            "pipewire", "pipewire-pulse", "wireplumber", "pactl", "dbus-run-session",
            "pw-cat", "pw-dump", "pw-cli", "pw-link", "sleep"
        )):
            sys.exit(77)
        with tempfile.TemporaryDirectory(dir=Path.cwd()) as folder:
            if len(os.fsencode(folder)) > 87:
                sys.exit(77)
            env = {k: v for k, v in os.environ.items() if not k.startswith((
                "PIPEWIRE_", "PULSE_", "WIREPLUMBER_", "XDG_", "DBUS_", "DISPLAY", "WAYLAND_DISPLAY"))}
            env.update(HOME=folder, TMPDIR=folder, XDG_RUNTIME_DIR=folder, PIPEWIRE_RUNTIME_DIR=folder,
                       PULSE_SERVER="unix:" + folder + "/pulse/native", PIPEWIRE_REMOTE="pipewire-0",
                       GIO_USE_VFS="local", CROSSPOINT_PRIVATE_VOICE=folder)
            sys.exit(subprocess.call(["dbus-run-session", "--", sys.executable, "-B",
                                      __file__, *sys.argv[1:], folder], env=env))
    test(Path(sys.argv[3]), sys.argv[1], sys.argv[2])
