"""Check microphone recording and replay on a private, hardware-free PipeWire graph."""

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

from playback import eventually, kill, run


def nodes(kind):
    return json.loads(run("pactl", "-f", "json", "list", kind))


def receiver(tmp, kind, *, ambiguous=False):
    # Only replace the hardware identity. Keep the real graph's object serial,
    # mute state and channel map. A second "receiver" shares a path prefix.
    devices = nodes(kind)
    serial = None
    for node in devices:
        if node["name"] not in ("alsa_input.receiver", "alsa_output.receiver",
                                 "alsa_input.other", "alsa_output.other"):
            continue
        props = node["properties"]
        selected = node["name"].endswith(".receiver")
        path = "usb1" if selected or ambiguous else "usb10"
        props.update({"device.class": "sound", "device.vendor.id": "0x046d",
                      "device.product.id": "0x0af7", "node.virtual": "false",
                      "sysfs.path": f"/devices/test/{path}/sound/card0"})
        if selected:
            serial = props["object.serial"]
    assert serial
    (tmp / ("pactl." + kind)).write_text(json.dumps(devices) + "\n")
    return serial


def check_stream(kind, serial):
    stream, = [s for s in nodes(kind) if s["properties"].get("target.object") == serial]
    props = stream["properties"]
    assert all(props[k] == "true" for k in ("node.dont-move", "node.dont-fallback", "node.dont-reconnect"))
    assert stream["sample_specification"].endswith("1ch 48000Hz")
    assert stream["sample_specification"].startswith("float32")


def test(tmp, binary):
    if str(tmp) != os.getenv("CROSSPOINT_PRIVATE_MIC") or str(tmp) != os.getenv("PIPEWIRE_RUNTIME_DIR"):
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

        def load(kind, *args):
            return run("pactl", "load-module", "module-" + kind, *args)

        load("null-sink", "sink_name=signal", "channels=1", "channel_map=mono")
        mic = load("remap-source", "master=signal.monitor", "source_name=alsa_input.receiver",
                   "channels=1", "channel_map=mono", "master_channel_map=mono")
        phones = load("null-sink", "sink_name=alsa_output.receiver", "channels=2")
        load("null-sink", "sink_name=alsa_output.other", "channels=2")
        load("remap-source", "master=alsa_output.other.monitor", "source_name=alsa_input.other")
        run("pactl", "set-default-sink", "alsa_output.other")
        run("pactl", "set-default-source", "alsa_input.other")
        eventually(lambda: run("pactl", "get-default-source") == "alsa_input.other")
        assert policy.poll() is None and server.poll() is None

        # Give only the fixture snapshots from the private server. Leaving a
        # snapshot in place during unplug also tests the resolve-to-open race.
        shim = tmp / "pactl"
        shim.write_text("""#!/bin/sh
[ "$1" = "--format=json" ] && [ "$2" = "list" ] || exit 1
case "$3" in sources|sinks) ;; *) exit 1 ;; esac
IFS= read -r data < "$0.$3" || exit 1
printf '%s\\n' "$data"
""")
        shim.chmod(0o700)
        sink = receiver(tmp, "sinks")
        source = receiver(tmp, "sources")
        fixture = start(binary, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True,
                        env=dict(os.environ, PATH=str(tmp) + os.pathsep + os.environ["PATH"]))

        def post(command="state"):
            fixture.stdin.write(command + "\n")
            fixture.stdin.flush()
            assert select.select([fixture.stdout], [], [], 3)[0], "No microphone response"
            line = fixture.stdout.readline()
            assert line, f"Microphone fixture exited: {fixture.poll()}"
            return json.loads(line)

        def completion(count, *, failed):
            state = eventually(lambda: s if (s := post())["finished"] >= count else None, timeout=5)
            assert state["finished"] == count and bool(state["error"]) == failed, state
            return state

        def idle():
            # The remap modules retain their own input links.
            return not nodes("sink-inputs") and all(
                s["properties"].get("target.object") in ("signal", "alsa_output.other")
                for s in nodes("source-outputs"))

        cancelled = post("cancel")
        time.sleep(.2)
        assert cancelled["finished"] == cancelled["frames"] == 0
        assert post() == cancelled and idle()

        run("pactl", "set-source-mute", "alsa_input.receiver", "1")
        receiver(tmp, "sources")
        post("record")
        assert completion(1, failed=True)["frames"] == 0 and idle()
        run("pactl", "set-source-mute", "alsa_input.receiver", "0")
        receiver(tmp, "sources", ambiguous=True)
        post("record")
        assert completion(2, failed=True)["frames"] == 0 and idle()

        receiver(tmp, "sources")
        post("record")
        eventually(lambda: post()["frames"] >= 2048)
        check_stream("source-outputs", source)
        raw = ["--raw", "--rate", "48000", "--format", "f32", "--latency", "256"]
        tone = array("f", (.25 * math.sin(math.tau * 600 * i / 48000) for i in range(24000)))
        subprocess.run(["pw-cat", "-p", *raw, "--channels", "1", "--target", "signal", "-"],
                       input=tone.tobytes(), check=True, timeout=4)
        eventually(lambda: post()["frames"] >= 24000)
        recorded = post("stop")
        assert recorded["finished"] == 2 and abs(recorded["peak"] - .25) < .001, recorded
        eventually(idle)
        assert post() == recorded

        # Listen at both synthetic sinks. The selected receiver must reproduce
        # the take at equal level on both ears. The desktop default stays silent.
        outputs = []
        for target in ("alsa_output.receiver", "alsa_output.other"):
            data = stack.enter_context(tempfile.TemporaryFile())
            monitor = start("pw-cat", "-r", *raw, "--channels", "2", "--target", target,
                            "-P", "{stream.capture.sink=true}", "-", stdout=data)
            eventually(lambda: data.tell() > 4096)
            outputs.append((monitor, data))
        post("chunks")
        eventually(lambda: nodes("sink-inputs"))
        check_stream("sink-inputs", sink)
        completion(3, failed=False)
        time.sleep(.12)
        for (monitor, data), expected in zip(outputs, (.25, 0)):
            kill(monitor)
            data.seek(0)
            samples = array("f")
            samples.frombytes(data.read())
            assert len(samples) >= 2 * 24000
            for ear in (0, 1):
                channel = samples[ear::2]
                peak = max(map(abs, channel))
                assert abs(peak - expected) < .001, (peak, expected)
                if expected:
                    assert sum(v * v for v in channel) > 500, "Truncated test tone"
        eventually(idle)

        post("play")
        eventually(lambda: nodes("sink-inputs"))
        run("pactl", "unload-module", phones)
        completion(4, failed=True)
        eventually(idle)
        post("record")
        eventually(lambda: post()["frames"] > 0)
        run("pactl", "unload-module", mic)
        completion(5, failed=True)
        eventually(idle)
        post("record")
        assert completion(6, failed=True)["frames"] == 0
        eventually(idle)
        assert run("pactl", "get-default-sink") == "alsa_output.other"
        assert run("pactl", "get-default-source") == "alsa_input.other"
        fixture.stdin.close()
        assert fixture.wait(timeout=2) == 0


if __name__ == "__main__":
    if len(sys.argv) == 2:
        if not all(shutil.which(tool) for tool in (
            "pipewire", "pipewire-pulse", "wireplumber", "pactl", "dbus-run-session", "pw-cat", "pw-dump"
        )):
            sys.exit(77)
        with tempfile.TemporaryDirectory(dir=Path.cwd()) as folder:
            if len(os.fsencode(folder)) > 87:
                sys.exit(77)
            env = {k: v for k, v in os.environ.items() if not k.startswith((
                "PIPEWIRE_", "PULSE_", "WIREPLUMBER_", "XDG_", "DBUS_", "DISPLAY", "WAYLAND_DISPLAY"))}
            env.update(HOME=folder, TMPDIR=folder, XDG_RUNTIME_DIR=folder, PIPEWIRE_RUNTIME_DIR=folder,
                       PULSE_SERVER="unix:" + folder + "/pulse/native", PIPEWIRE_REMOTE="pipewire-0",
                       GIO_USE_VFS="local", CROSSPOINT_PRIVATE_MIC=folder)
            sys.exit(subprocess.call(["dbus-run-session", "--", sys.executable, "-B",
                                      __file__, sys.argv[1], folder], env=env))
    test(Path(sys.argv[2]), sys.argv[1])
