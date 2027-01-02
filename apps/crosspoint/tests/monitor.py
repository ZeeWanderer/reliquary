"""Exercise the desktop playback monitor against a private, hardware-free graph."""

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

from playback import eventually, kill, run, sinks


def streams():
    return json.loads(run("pactl", "-f", "json", "list", "source-outputs"))


def linked(name):
    links = run("pw-link", "-l")
    return all(f"crosspoint_visualizer:input_{ear}\n  |<- {name}:monitor_{ear}" in links
               for ear in ("FL", "FR"))


def play(name, left, right, frequencies=(440, 880)):
    # Separate frequencies and levels make a channel swap or mono mix visible.
    data = array("f")
    for i in range(24000):
        phase = i * math.tau / 48000
        data.extend((left * math.sin(frequencies[0] * phase), right * math.sin(frequencies[1] * phase)))
    subprocess.run(["pw-cat", "-p", "--raw", "--rate", "48000", "--format", "f32",
                    "--channels", "2", "--latency", "1024", "--target", name,
                    "-P", "{node.dont-fallback=true node.dont-reconnect=true}", "-"],
                   input=data.tobytes(), check=True, timeout=4)


def test(tmp, binary):
    if str(tmp) != os.getenv("CROSSPOINT_PRIVATE_MONITOR") or str(tmp) != os.getenv("PIPEWIRE_RUNTIME_DIR"):
        raise RuntimeError("Run only in an isolated audio session")
    with ExitStack() as stack:
        def start(*args, **kwargs):
            process = subprocess.Popen(args, **kwargs)
            stack.callback(kill, process)
            return process

        server = start("pipewire")
        eventually(lambda: (tmp / "pipewire-0").is_socket())
        policy = start("wireplumber", "-p", "policy")
        start("pipewire-pulse")
        eventually(lambda: (tmp / "pulse/native").is_socket())
        for name in ("speakers", "headphones"):
            module = run("pactl", "load-module", "module-null-sink", "sink_name=" + name, "channels=2")
        run("pactl", "set-default-sink", "speakers")
        eventually(lambda: "headphones" in sinks())
        assert policy.poll() is None and server.poll() is None
        fixture = start(binary, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)

        def post(command="state"):
            fixture.stdin.write(command + "\n")
            fixture.stdin.flush()
            assert select.select([fixture.stdout], [], [], 3)[0], "No monitor response"
            return json.loads(fixture.stdout.readline())

        def children():
            return Path(f"/proc/{fixture.pid}/task/{fixture.pid}/children").read_text().split()

        assert not post()["enabled"] and not children() and not streams()
        assert post("start")["enabled"]
        eventually(lambda: linked("speakers"))
        idle = post("start")
        assert not idle["streaming"] and idle["status"] == "Waiting for playback", idle
        record, = eventually(streams)
        props = record["properties"]
        assert record["channel_map"] == "front-left,front-right"
        order = "le" if sys.byteorder == "little" else "be"
        assert record["sample_specification"] == f"float32{order} 2ch 48000Hz"
        assert all(props[p] == "true" for p in (
            "stream.capture.sink", "node.dont-fallback", "node.dont-reconnect", "node.passive"))
        assert props["target.object"] == sinks()["speakers"]["properties"]["object.serial"]
        # A passive monitor alone must leave the default device asleep.
        time.sleep(.25)
        assert sinks()["speakers"]["state"] != "RUNNING"
        assert post()["frames"] == 0
        play("headphones", .9, .9)
        assert post()["frames"] == 0 and post()["starts"] == 0
        play("speakers", .25, .5)
        time.sleep(.15)
        state = post()
        assert state["frames"] >= 20000 and state["left"] == .25 and state["right"] == .5, state
        assert state["columns"][2] >= 8 and state["columns"][3] >= 8, state
        assert state["starts"] >= 1
        time.sleep(.2)
        eventually(lambda: not post()["streaming"] and post()["status"] == "Waiting for playback")
        assert post()["frames"] == state["frames"]
        assert sinks()["speakers"]["state"] != "RUNNING"
        play("speakers", 0, 0)
        eventually(lambda: post()["starts"] > state["starts"])
        eventually(lambda: post()["lit"] == 0)

        switched = post("output")
        assert switched == {"error": ""}, switched
        assert run("pactl", "get-default-sink") == "headphones"
        eventually(lambda: linked("headphones"))
        assert not linked("speakers") and post("reset")["resets"] > state["resets"]
        play("headphones", .5, .125, (2200, 3300))
        time.sleep(.15)
        state = post()
        assert state["frames"] >= 20000 and state["left"] == .5 and state["right"] == .125, state
        assert state["columns"][6] >= 8 and state["columns"][8] >= 10, state
        run("pactl", "unload-module", module)
        eventually(lambda: linked("speakers"), timeout=6)
        assert post()["resets"] > state["resets"] and post()["lit"] == 0

        # Metadata can disappear without unplugging the output itself.
        run("pw-metadata", "-d", "0", "default.audio.sink")
        eventually(lambda: not streams())
        assert "speakers" in sinks() and post()["enabled"]
        run("pw-metadata", "0", "default.audio.sink", '{"name":"speakers"}', "Spa:String:JSON")
        eventually(lambda: linked("speakers"))

        # A non-sink advertised in the default metadata must never be opened.
        errors = post()["failures"]
        run("pw-metadata", "0", "default.audio.sink", '{"name":"Dummy-Driver"}', "Spa:String:JSON")
        eventually(lambda: post()["failures"] > errors)
        assert not streams()
        time.sleep(.25)
        assert not children() and post()["failures"] == errors + 1
        run("pw-metadata", "0", "default.audio.sink", '{"name":"speakers"}', "Spa:String:JSON")
        eventually(lambda: linked("speakers"), timeout=6)
        assert not post("stop")["enabled"]
        assert not post()["streaming"]
        eventually(lambda: not streams() and not children())
        # Two synthetic sources share one speaker monitor. Cycle only
        # between the sources and keep the default output unchanged.
        assert "Only one" in post("output")["error"]
        sources = [run("pactl", "load-module", "module-remap-source", "master=speakers.monitor",
                       "source_name=" + name) for name in ("mic1", "mic2")]
        run("pactl", "set-default-source", "mic1")
        eventually(lambda: run("pactl", "get-default-source") == "mic1")
        for expected in ("mic2", "mic1"):
            switched = post("input")
            assert switched == {"error": ""}, (expected, switched, run("pactl", "get-default-source"))
            assert run("pactl", "get-default-source") == expected
            assert run("pactl", "get-default-sink") == "speakers"
        assert not children()
        for source in sources:
            run("pactl", "unload-module", source)
        eventually(lambda: not streams())
        assert not post("stop")["enabled"]
        assert post("start")["enabled"]
        eventually(lambda: linked("speakers"))
        fixture.stdin.close()
        assert fixture.wait(timeout=3) == 0
        eventually(lambda: not streams())


if __name__ == "__main__":
    if len(sys.argv) == 2:
        if not all(shutil.which(tool) for tool in (
            "pipewire", "pipewire-pulse", "wireplumber", "pactl", "dbus-run-session",
            "pw-cat", "pw-dump", "pw-link", "pw-metadata"
        )):
            sys.exit(77)
        with tempfile.TemporaryDirectory(dir=Path.cwd()) as folder:
            if len(os.fsencode(folder)) > 87:
                sys.exit(77)
            env = {k: v for k, v in os.environ.items() if not k.startswith((
                "PIPEWIRE_", "PULSE_", "WIREPLUMBER_", "XDG_", "DBUS_", "DISPLAY", "WAYLAND_DISPLAY"))}
            env.update(HOME=folder, TMPDIR=folder, XDG_RUNTIME_DIR=folder, PIPEWIRE_RUNTIME_DIR=folder,
                       PULSE_SERVER="unix:" + folder + "/pulse/native", PIPEWIRE_REMOTE="pipewire-0",
                       GIO_USE_VFS="local", CROSSPOINT_PRIVATE_MONITOR=folder)
            sys.exit(subprocess.call(["dbus-run-session", "--", sys.executable, "-B",
                                      __file__, sys.argv[1], folder], env=env))
    test(Path(sys.argv[2]), sys.argv[1])
