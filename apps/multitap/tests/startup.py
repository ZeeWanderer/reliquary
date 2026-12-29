"""Check startup unwind through the real helper with a disposable observer."""
import json
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory


failures = {
    "rejected": "couldn’t start",
    "missing": "couldn’t start",
    "handshake": "failed after startup",
    "exited": "exited before it was ready",
    "timeout": "timed out",
}


def exercise(binary, scenario):
    with TemporaryDirectory() as folder:
        root = Path(folder)
        (root / "scenario").write_text("wolf")
        (root / "window").touch()
        events = root / "trial-events"
        env = dict(os.environ, MULTITAP_TEST_START="wolf", MULTITAP_TEST_STARTUP=scenario,
                   XDG_RUNTIME_DIR=folder, HOME=folder)
        with subprocess.Popen([binary], cwd=root, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                              text=True, env=env) as helper:
            def send(enabled):
                request = dict(action="share", game="3884860", enabled=enabled, attach=enabled)
                print(json.dumps(request), file=helper.stdin, flush=True)

            def wait(predicate):
                for line in helper.stdout:
                    frame = json.loads(line)
                    if "players" in frame and predicate(frame["gamepad"]):
                        return frame["gamepad"]
                raise AssertionError((scenario, "helper exited"))

            try:
                wait(lambda p: p.get("canLive"))
                send(True)
                if scenario in ("cancel", "eof", "ready"):
                    phase = "ready" if scenario == "ready" else "starting"
                    wait(lambda p: p.get("live") == phase and p.get("available"))
                    assert events.read_text() == "launched\n", scenario
                    if scenario != "eof":
                        send(False)
                if scenario != "eof":
                    state = wait(lambda p: not p.get("enabled") and p.get("canLive"))
                    assert "firstPad" not in state and not state["order"], (scenario, state)
                    if scenario in failures:
                        assert failures[scenario] in state.get("issue", ""), (scenario, state)
                    else:
                        assert not state.get("issue"), (scenario, state)
            finally:
                helper.stdin.close()
                assert helper.wait(4) == 0
        actual = events.read_text().splitlines() if events.exists() else []
        expected = [] if scenario in ("rejected", "missing") else ["launched", "cleaned"]
        if expected and scenario != "ready":
            expected.append("recovery")
        assert actual == expected, (scenario, actual)
        assert not (root / "virtual").exists()


binary = Path(sys.argv[1]).resolve()
assert binary.name == "test-multitap-host"
for scenario in (*failures, "term", "cancel", "eof", "ready"):
    exercise(binary, scenario)
