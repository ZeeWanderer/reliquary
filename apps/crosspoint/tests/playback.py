"""Run a private session with two null sinks and no hardware monitors."""

from array import array
from contextlib import ExitStack
import ctypes.util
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


def run(*args):
    return subprocess.check_output(args, timeout=3, text=True).strip()


def eventually(check, timeout=3):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if value := check():
            return value
        time.sleep(.05)
    raise AssertionError("Timed out waiting for " + check.__name__)


def sinks():
    return {item["name"]: item for item in json.loads(run("pactl", "-f", "json", "list", "sinks"))}


def duplicate_address(name):
    module = run("pactl", "load-module", "module-null-sink", "sink_name=" + name, "channels=1", "channel_map=mono")

    def ambiguous():
        nodes = json.loads(run("pw-dump", "-N"))
        return sum(node["info"]["props"].get("node.name") == name for node in nodes
                   if node["type"] == "PipeWire:Interface:Node") == 2

    eventually(ambiguous)
    return module


def channel_pairs(source, target):
    snapshot = json.loads(run("pw-dump", "-N"))
    nodes = {o["id"]: o["info"]["props"].get("node.name") for o in snapshot
             if o["type"] == "PipeWire:Interface:Node"}
    ports = {o["id"]: o["info"]["props"].get("audio.channel") for o in snapshot
             if o["type"] == "PipeWire:Interface:Port"}
    pairs = []
    for obj in snapshot:
        if obj["type"] != "PipeWire:Interface:Link":
            continue
        link = obj["info"]
        if nodes[link["output-node-id"]] == source and nodes[link["input-node-id"]] == target:
            pairs.append((ports[link["output-port-id"]], ports[link["input-port-id"]]))
    return sorted(pairs)


def kill(process):
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=2)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()


def test(tmp, binary):
    if (str(tmp) != os.getenv("CROSSPOINT_PRIVATE_PLAYBACK") or str(tmp) != os.getenv("PIPEWIRE_RUNTIME_DIR")
            or os.getenv("PULSE_SERVER") != "unix:" + str(tmp) + "/pulse/native"):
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
        for name in ("test_default", "test_headphones"):
            module = run("pactl", "load-module", "module-null-sink", "sink_name=" + name, "channels=2")
        run("pactl", "set-default-sink", "test_default")
        eventually(lambda: "test_headphones" in sinks())
        assert policy.poll() is None and server.poll() is None
        receiver = sinks()["test_headphones"]["properties"]["object.serial"]
        os.environ["CROSSPOINT_TEST_RECEIVER"] = str(receiver)
        fixture = start(binary, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True,
                        env=dict(os.environ, PATH=str(tmp) + os.pathsep + os.environ["PATH"]))

        def receive():
            assert select.select([fixture.stdout], [], [], 5)[0], "No playback report"
            line = fixture.stdout.readline()
            assert line, "Playback fixture exited"
            return json.loads(line)

        def post(*, expect_error=False, **data):
            fixture.stdin.write(json.dumps(data) + "\n")
            fixture.stdin.flush()
            state = receive()
            assert bool(state.get("error")) == expect_error, state
            assert run("pactl", "get-default-sink") == "test_default"
            return state

        name = "crosspoint_" + "b" * 24
        for missing in (0, -1):
            assert "unavailable" in post(testTone=missing, expect_error=True)["status"]
        partial = tmp / "partial-filters"
        partial.touch()
        failed = post(expect_error=True, values={"spatial": True})
        assert not failed["enabled"] and "incomplete filters" in failed["status"] and name not in sinks(), failed
        assert post(stop=True)["stopped"]
        partial.unlink()
        first = post(values={"spatial": True})
        assert first["enabled"] and not first["bypass"]
        # Loopback can initialize a second device monitor until process
        # exit. The resident should never own it, even during playback.
        mappings = Path("/proc", str(fixture.pid), "maps").read_text()
        assert "/libopenal.so" not in mappings
        assert first["surroundActive"] is True and first["equalizerName"] == "Flat", first
        assert first["listeningStages"] == ["spatial"] and "listeningMode" not in first, first
        entry = sinks()[name]
        assert int(entry["properties"]["object.serial"]) == first["serial"]
        assert entry["channel_map"].split(",") == [
            "front-left", "front-right", "front-center", "lfe",
            "rear-left", "rear-right", "side-left", "side-right"
        ], entry["channel_map"]
        assert "test_headphones:playback_FL" in run("pw-link", "-l")
        assert "test_default:playback" not in run("pw-link", "-l")

        def measure(eq=False, silent=False, target="test_headphones"):
            # A separate impulse in every slot. Monitor the physical stand-in,
            # including the linked stereo return, rather than the virtual input.
            distance = 3200
            signal = array("f", [0.]) * (8 * 10 * distance)
            for i in range(8):
                signal[8 * (i + 1) * distance + i] = .25
            with tempfile.TemporaryFile() as capture:
                args = ["--raw", "--rate", "48000", "--format", "f32", "--latency", "256"]
                record = start("pw-cat", "-r", *args, "--target", str(target), "--channels", "2",
                               "-P", "{stream.capture.sink=true}", "-", stdout=capture)
                eventually(lambda: capture.tell() > 4096)
                subprocess.run(["pw-cat", "-p", *args, "--target", str(first["serial"]), "--channels", "8",
                                "-P", "{node.dont-fallback=true node.dont-reconnect=true stream.dont-remix=true}",
                                "--channel-map", "FL,FR,FC,LFE,RL,RR,SL,SR", "-"],
                               input=signal.tobytes(), check=True, timeout=3)
                time.sleep(.1)
                kill(record)
                capture.seek(0)
                data = array("f")
                data.frombytes(capture.read())
            first_hit = next((i // 2 for i, v in enumerate(data) if abs(v) > .001), None)
            if silent:
                assert len(data) > 32000 and first_hit is None, "Partial link leaked game audio"
                return
            assert first_hit is not None, "No audio delivered to receiver"
            results = []
            for i in range(8):
                a = first_hit + distance * i - 80
                samples = data[a * 2:(a + 1200) * 2]
                assert len(samples) == 2400
                if eq and i == 0:
                    # A gain-only change would also reduce total energy.
                    # Check the transfer function at and outside the band.
                    def response(hz):
                        angle = 2 * math.pi * hz / 48000
                        return abs(sum(v * complex(math.cos(angle*t), math.sin(angle*t))
                                       for t, v in enumerate(samples[::2])))
                    assert 1.93 < response(750) / response(9000) < 2.05
                results.append([math.sqrt(sum(v*v for v in samples[ear::2])) for ear in [0, 1]])
            print("Impulse energy L/R", [[round(v, 4) for v in pair] for pair in results], flush=True)
            return results

        def stage(channels=2):
            # Use the same left-only signal for every layout. Let the
            # session manager remix the player to the sink as usual.
            signal = array("f", [0.]) * (channels * 21000)
            signal[channels * 15000] = .25
            with tempfile.TemporaryFile() as capture:
                args = ["--raw", "--rate", "48000", "--format", "f32", "--latency", "256"]
                record = start("pw-cat", "-r", *args, "--target", "test_headphones", "--channels", "2",
                               "-P", "{stream.capture.sink=true}", "-", stdout=capture)
                eventually(lambda: capture.tell() > 4096)
                layout = "FL,FR,FC,LFE,RL,RR,SL,SR".split(",")[:channels]
                subprocess.run(["pw-cat", "-p", *args, "--target", name, "--channels", str(channels),
                                "--channel-map", ",".join(layout), "-"], input=signal.tobytes(), check=True, timeout=3)
                time.sleep(.05)
                kill(record)
                capture.seek(0)
                data = array("f")
                data.frombytes(capture.read())
            hit = next((i // 2 for i, v in enumerate(data) if abs(v) > .001), None)
            assert hit is not None, "No stage signal"

            def energy(start, ear):
                return math.sqrt(sum(v*v for v in data[2*(hit+start)+ear:2*(hit+start+220):2]))
            result = [energy(0, 0), energy(0, 1)] + [energy(d, 1) for d in (288, 624, 1584)]
            print("Stage", channels, [round(x, 5) for x in result], flush=True)
            return result

        def latency():
            # Split one pulse at its source. Route the left channel through
            # the graph and link the original directly to the right ear.
            pulse = array("f", [0.]) * (48000 * 8)
            pulse[32000 * 8] = .25
            with tempfile.TemporaryFile() as capture, tempfile.TemporaryFile() as source:
                source.write(pulse.tobytes())
                source.seek(0)
                args = ["--raw", "--rate", "48000", "--format", "f32", "--latency", "256"]
                record = start("pw-cat", "-r", *args, "--target", "test_headphones", "--channels", "2",
                               "-P", "{stream.capture.sink=true}", "-", stdout=capture)
                eventually(lambda: capture.tell() > 4096)
                player = start("pw-cat", "-p", *args, "--target", name, "--channels", "8",
                               "--channel-map", "FL,FR,FC,LFE,RL,RR,SL,SR",
                               "-P", "{node.name=crosspoint_probe}", "-", stdin=source)
                eventually(lambda: "crosspoint_probe:output_FL" in run("pw-link", "-o"))
                run("pw-link", "crosspoint_probe:output_FL", "test_headphones:playback_FR")
                assert player.wait(timeout=3) == 0
                time.sleep(.05)
                kill(record)
                capture.seek(0)
                data = array("f")
                data.frombytes(capture.read())
            def peak(ear):
                samples = data[ear::2]
                index = max(range(len(samples)), key=lambda i: abs(samples[i]))
                assert abs(samples[index]) > .02
                return index
            frames = peak(0) - peak(1)
            print("Spatial peak vs direct at 48 kHz:", frames, "frames", flush=True)
            assert -512 <= frames <= 1024, frames

        other = run("pactl", "load-module", "module-null-sink", "sink_name=unrelated", "channels=2")
        run("pactl", "unload-module", other)
        latency()
        spatial = measure()
        assert all(max(pair) > .001 for pair in spatial)
        for left, right in [(0, 1), (4, 5), (6, 7)]:
            assert spatial[left][0] > spatial[left][1] > 0
            assert spatial[right][1] > spatial[right][0] > 0
        assert abs(spatial[2][0] - spatial[2][1]) < .005
        # Discriminate each stage at the receiving end. A silent game is
        # still multichannel even when music is the only audible input.
        front = stage()
        assert front[0] > front[1] > .001 and max(front[2:]) < .0001
        assert "front" in post(observed=True)["modes"]
        assert post(values={"stereoStage": "wide"})["serial"] == first["serial"]
        wide = stage()
        assert wide[0] > wide[1] > .001 and abs(wide[1] - front[1]) > .002
        assert "wide" in post(observed=True)["modes"]
        assert post(values={"stereoStage": "traditional", "surroundRoom": "sports"})["surroundActive"]
        traditional = stage()
        assert traditional[2] > .001 and max(traditional[3:]) < .0001
        sports = stage(6)
        assert sports[4] > .001 and max(sports[2:4]) < .0001
        assert {"traditional", "sports"} <= set(post(observed=True)["modes"])
        assert post(values={"stereoStage": "off", "surroundRoom": "entertainment"})["surroundActive"]
        with tempfile.TemporaryFile() as game_silence:
            game_silence.truncate(48000 * 8 * 4 * 10)
            silent_game = start("pw-cat", "-p", "--raw", "--rate", "48000", "--format", "f32",
                                "--channels", "8", "--channel-map", "FL,FR,FC,LFE,RL,RR,SL,SR",
                                "--target", name, "-P", "{node.name=quiet_game}", "-", stdin=game_silence)
            eventually(lambda: name + ":playback_FL" in run("pw-link", "-l", "quiet_game:output_*"))
            mixed = stage()
            assert mixed[3] > .001 and max(mixed[2], mixed[4]) < .0001
            kill(silent_game)
        direct = stage()
        assert direct[0] > .01 and max(direct[1:]) < .0001
        assert {"entertainment", "off"} <= set(post(observed=True)["modes"])
        assert not post(bypass=True)["surroundActive"]
        assert max(stage(8)[1:]) < .0001
        # Run the editor's actual front-left test through the bypassed sink.
        # Both receivers here are private null sinks, with distinct serials.
        with tempfile.TemporaryFile() as headphones, tempfile.TemporaryFile() as default:
            monitors = [start("pw-cat", "-r", "--raw", "--rate", "48000", "--format", "f32",
                              "--channels", "2", "--target", target, "--latency", "256",
                              "-P", "{stream.capture.sink=true}", "-", stdout=handle)
                        for target, handle in (("test_headphones", headphones), ("test_default", default))]
            eventually(lambda: min(headphones.tell(), default.tell()) > 4096)
            starts = [handle.tell() for handle in (headphones, default)]
            post(testTone=first["serial"])
            eventually(lambda: min(headphones.tell() - starts[0], default.tell() - starts[1]) > 48000 * 8 * .75)
            for monitor in monitors:
                kill(monitor)
            for index, handle in enumerate((headphones, default)):
                handle.seek(starts[index])
                data = array("f")
                data.frombytes(handle.read())
                left, right = [max(map(abs, data[ear::2])) for ear in (0, 1)]
                assert right < .0001 and (left > .001 if index == 0 else left < .0001), (index, left, right)
        assert post(bypass=False, values={})["serial"] == first["serial"]
        adjusted = post(profile="Game", values={"trimRL": 25, "trimSR": 0})
        assert adjusted["serial"] == first["serial"]
        assert set(adjusted["listeningStages"]) == {"spatial", "trimRL", "trimSR"}, adjusted
        game = measure()
        assert abs(game[4][0] / spatial[4][0] - .25) < .02
        assert max(game[7]) < .0001
        assert post(profile="Desktop", share=True)["serial"] == first["serial"]
        shared = measure()
        assert abs(shared[4][0] / spatial[4][0] - .25) < .02 and max(shared[7]) < .0001
        assert post(profile="Desktop", share=False)["serial"] == first["serial"]
        restored = measure()
        assert abs(restored[4][0] / spatial[4][0] - 1) < .02 and max(restored[7]) > .001
        for state in (post(profile="Game", bypass=True), post(profile="Desktop"), post(profile="Game")):
            assert state["bypass"] and state["surroundActive"] is False and "equalizerName" not in state, state
            assert "listeningStages" not in state and "listeningMode" not in state
        stereo = measure()
        assert stereo[0][1] < .0001 and stereo[1][0] < .0001 and stereo[7][1] > .001
        for i in [0, 1, 2, 4, 5, 6, 7]:
            assert abs(math.hypot(*spatial[i]) / math.hypot(*stereo[i]) - 1) < .06
        state = post(profile="Game", bypass=False, values={"spatial": False, "eq750": 6})
        assert state["serial"] == first["serial"]
        assert state["surroundActive"] is False and state["equalizerName"] == "Custom", state
        assert state["listeningStages"] == ["eq750"], state
        equalized = measure(eq=True)
        assert .3 < equalized[0][0] / stereo[0][0] < .8
        # Simulate a successful command whose requested changes never
        # reached the filter. No preset or surround alert is valid yet.
        shim = tmp / "pw-cli"
        shim.write_text("#!/bin/sh\nexit 0\n")
        shim.chmod(0o700)
        fps = {"eq80": 2, "eq240": 2, "eq2200": 4, "eq6600": 1}
        failed = post(profile="Game", values=fps, expect_error=True)
        assert failed["enabled"] and "not confirmed" in failed["status"], failed
        assert "surroundActive" not in failed and "equalizerName" not in failed
        assert "listeningStages" not in failed and "listeningMode" not in failed
        shim.unlink()
        state = post(profile="Game")
        assert state["serial"] == first["serial"] and state["surroundActive"] is True
        assert state["equalizerName"] == "FPS", state
        restored = post(profile="Desktop")
        assert restored["serial"] == first["serial"] and restored["equalizerName"] == "Flat"

        # Stop must release the resident immediately even when a profile
        # change is waiting for PipeWire. Restart under the same sink name.
        marker = tmp / "stalled-pid"
        shim.write_text('#!/bin/sh\necho "$$" > "$HOME/stalled-pid"\nexec sleep 20\n')
        shim.chmod(0o700)
        fixture.stdin.write('{"profile":"Game"}\n')
        fixture.stdin.flush()
        pid = eventually(lambda: marker.read_text().strip() if marker.exists() else "")
        fixture.stdin.write('{"stop":true}\n')
        fixture.stdin.flush()
        assert select.select([fixture.stdout], [], [], .7)[0], "A stalled helper blocked Stop"
        assert receive() == {"stopped": True}
        shim.unlink()
        restarted = post(profile="Desktop")
        assert restarted["serial"] != first["serial"] and restarted["equalizerName"] == "Flat", restarted
        eventually(lambda: not Path("/proc", pid).exists() and name in (current := sinks()) and
                   int(current[name]["properties"]["object.serial"]) == restarted["serial"])
        assert post(profile="Game")["serial"] == restarted["serial"]
        # Keep a real game stream open. It has no fallback restrictions of
        # its own, so losing the virtual sink would move it to test_default.
        silence = stack.enter_context(tempfile.TemporaryFile())
        silence.truncate(48000 * 8 * 4 * 30)
        player = start("pw-cat", "-p", "--raw", "--rate", "48000", "--format", "f32",
                       "--channels", "8", "--channel-map", "FL,FR,FC,LFE,RL,RR,SL,SR",
                       "--target", name, "-P", "{node.name=game}", "-", stdin=silence)

        def game_links():
            return run("pw-link", "-l", "game:output_*")

        eventually(lambda: name + ":playback_FL" in game_links())
        # The receiver can stay present while a single channel disappears.
        # Block automatic repair long enough to measure the surviving ear.
        stream = name + ".output"
        first = restarted
        linker = tmp / "pw-link"
        linker.write_text("#!/bin/sh\nexit 1\n")
        linker.chmod(0o700)
        run("pw-link", "-d", stream + ":output_FR", "test_headphones:playback_FR")
        lost = receive()
        assert lost["enabled"] and lost["error"] and not lost["serial"], lost
        assert channel_pairs(stream, "test_headphones") == [("FL", "FL")]
        assert name + ":playback_FL" in game_links()
        assert receive()["error"]
        measure(silent=True)
        linker.unlink()
        # No sink arrival. A late link alone must wake the waiting route.
        run("pw-link", "-P", "-w", stream + ":output_FR", "test_headphones:playback_FR")
        resumed = receive()
        assert not resumed["error"] and resumed["serial"] == first["serial"] and resumed["equalizerName"] == "FPS"
        assert channel_pairs(stream, "test_headphones") == [("FL", "FL"), ("FR", "FR")]
        assert all(min(pair) > .001 for pair in measure())
        # A duplicate name can outlive the settling period. Its removal
        # alone must wake repair, without another device arrival.
        duplicate = duplicate_address("test_headphones")
        run("pw-link", "-d", stream + ":output_FR", "test_headphones:playback_FR")
        assert receive()["error"]
        assert receive()["error"]
        assert channel_pairs(stream, "test_headphones") == [("FL", "FL")]
        measure(silent=True, target=receiver)
        run("pactl", "unload-module", duplicate)
        resumed = receive()
        assert not resumed["error"] and resumed["serial"] == first["serial"] and resumed["equalizerName"] == "FPS"
        assert channel_pairs(stream, "test_headphones") == [("FL", "FL"), ("FR", "FR")]
        assert all(min(pair) > .001 for pair in measure(target=receiver))
        # Neither endpoint disappears when a patch bay also sends the
        # right signal to the left ear. Only the offending link is removed.
        run("pw-link", "-P", "-w", stream + ":output_FR", "test_headphones:playback_FL")
        assert receive()["error"]
        conflict = receive()
        assert conflict["error"] and not conflict["serial"], conflict
        assert channel_pairs(stream, "test_headphones") == [("FL", "FL"), ("FR", "FL"), ("FR", "FR")]
        measure(silent=True)
        run("pw-link", "-d", stream + ":output_FR", "test_headphones:playback_FL")
        resumed = receive()
        assert not resumed["error"] and resumed["serial"] == first["serial"] and resumed["equalizerName"] == "FPS"
        assert channel_pairs(stream, "test_headphones") == [("FL", "FL"), ("FR", "FR")]
        assert all(min(pair) > .001 for pair in measure())
        assert player.poll() is None and name + ":playback_FL" in game_links()
        assert "test_default:playback" not in run("pw-link", "-l")
        run("pactl", "unload-module", module)
        lost = receive()
        assert lost["error"] and lost["serial"] == 0 and "lost" in lost["status"], lost
        post(testTone=lost["serial"], expect_error=True)
        assert "surroundActive" not in lost and "equalizerName" not in lost
        assert name in sinks() and "test_default:playback" not in run("pw-link", "-l")
        assert name + ":playback_FL" in game_links()
        # Even an identical sink name cannot replace the selected receiver.
        module = run("pactl", "load-module", "module-null-sink", "sink_name=test_headphones", "channels=2")
        eventually(lambda: "test_headphones" in sinks())
        assert not select.select([fixture.stdout], [], [], 1.9)[0]
        assert "test_headphones:playback" not in run("pw-link", "-l")
        run("pactl", "unload-module", module)
        fixture.stdin.write('{"profile":"Desktop"}\n')
        fixture.stdin.flush()

        def replug():
            replacement = run("pactl", "load-module", "module-null-sink", "sink_name=test_headphones", "channels=2")
            current = eventually(lambda: sinks().get("test_headphones"))
            serial = current["properties"]["object.serial"]
            assert serial != receiver
            (tmp / "receiver").write_text(str(serial))
            return replacement

        # Delay the right channel. No game audio may pass through the left
        # until the other ear and the returned receiver are both verified.
        linker.write_text('#!/bin/sh\ncase "$*" in *playback_FR*) exit 1;; esac\n'
                          'exec "' + shutil.which("pw-link") + '" "$@"\n')
        linker.chmod(0o700)
        module = replug()
        eventually(lambda: "test_headphones:playback_FL" in run("pw-link", "-l"))
        partial = receive()
        assert partial["error"] and not partial["serial"], partial
        measure(silent=True)
        linker.unlink()
        # Another arrival wakes the subscriber even after settling has ended.
        unrelated = run("pactl", "load-module", "module-null-sink", "sink_name=other", "channels=2")
        resumed = receive()
        assert resumed["serial"] == restarted["serial"] and resumed["equalizerName"] == "Flat", resumed
        assert resumed["surroundActive"] and not resumed["error"]
        assert "test_default:playback" not in run("pw-link", "-l")
        assert "other:playback" not in run("pw-link", "-l")
        assert all(max(ear) > .001 for ear in measure())
        run("pactl", "unload-module", unrelated)
        run("pactl", "unload-module", module)
        assert receive()["serial"] == 0
        fixture.stdin.write('{"profile":"Game","bypass":true}\n')
        fixture.stdin.flush()
        module = replug()
        resumed = receive()
        assert resumed["serial"] == restarted["serial"] and resumed["bypass"], resumed
        assert "equalizerName" not in resumed and not resumed["surroundActive"]
        assert player.poll() is None and name + ":playback_FL" in game_links()
        assert "test_default:playback" not in run("pw-link", "-l")
        kill(player)
        run("pactl", "unload-module", module)
        assert receive()["serial"] == 0
        assert post(stop=True)["stopped"]
        eventually(lambda: name not in sinks())
        module = replug()
        assert not select.select([fixture.stdout], [], [], .5)[0]
        assert name not in sinks() and "test_headphones:playback" not in run("pw-link", "-l")
        # Stop while a returning sink is still being linked. The helper
        # must die without delivering a late success to the session.
        assert post(profile="Desktop")["serial"] > 0
        run("pactl", "unload-module", module)
        assert receive()["serial"] == 0
        marker.unlink()
        linker.write_text('#!/bin/sh\necho "$$" > "$HOME/stalled-pid"\nexec sleep 20\n')
        linker.chmod(0o700)
        replug()
        pid = eventually(lambda: marker.read_text().strip() if marker.exists() else "")
        fixture.stdin.write('{"stop":true}\n')
        fixture.stdin.flush()
        assert select.select([fixture.stdout], [], [], .7)[0], "Reconnect blocked Stop"
        assert receive() == {"stopped": True}
        eventually(lambda: not Path("/proc", pid).exists() and name not in sinks())
        fixture.stdin.close()
        assert fixture.wait(timeout=2) == 0


if __name__ == "__main__":
    if len(sys.argv) == 2:
        if not all(shutil.which(tool) for tool in (
            "pipewire", "pipewire-pulse", "wireplumber", "pactl", "dbus-run-session",
            "pw-cat", "pw-dump", "pw-link", "pw-cli", "sleep"
        )) or not ctypes.util.find_library("openal"):
            sys.exit(77)
        # A short private socket path works with long checkout paths too.
        with tempfile.TemporaryDirectory(dir=Path.cwd()) as folder:
            tmp = Path(folder)
            if len(os.fsencode(tmp)) > 87:
                sys.exit(77)
            path = tmp / ".config/pipewire/pipewire.conf.d"
            path.mkdir(parents=True)
            (path / "10-clock.conf").write_text("context.properties = { default.clock.quantum = 256 }\n")
            env = {k: v for k, v in os.environ.items() if not k.startswith((
                "PIPEWIRE_", "PULSE_", "WIREPLUMBER_", "XDG_", "DBUS_", "DISPLAY", "WAYLAND_DISPLAY"))}
            env.update(HOME=folder, TMPDIR=folder, XDG_RUNTIME_DIR=folder, PIPEWIRE_RUNTIME_DIR=folder,
                       PULSE_SERVER="unix:" + folder + "/pulse/native", PIPEWIRE_REMOTE="pipewire-0",
                       GIO_USE_VFS="local", CROSSPOINT_PRIVATE_PLAYBACK=folder)
            sys.exit(subprocess.call(["dbus-run-session", "--", sys.executable, __file__, sys.argv[1], folder], env=env))
    test(Path(sys.argv[2]), sys.argv[1])
