"""Exercise both launch orders with a private Steam adapter and no real games."""
from contextlib import contextmanager
import json
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory


class Session:
    def __init__(self, folder, helper):
        self.folder = Path(folder)
        self.helper = helper
        self.events = []

    def stage(self, state):
        pending = self.folder / "next"
        pending.write_text(state)
        pending.replace(self.folder / "scenario")

    def send(self, action="panel", game="43"):
        print(json.dumps({"action": action, "game": game}), file=self.helper.stdin, flush=True)

    def wait(self, key="players"):
        for line in self.helper.stdout:
            frame = json.loads(line)
            if "diagnostic" in frame:
                self.events.append(frame["diagnostic"])
            if key in frame:
                return frame
        raise AssertionError("Unexpected helper exit")


@contextmanager
def session(start="", missing=""):
    env = {**os.environ, "MULTITAP_TEST_START": start, "MULTITAP_TEST_MISSING": missing,
           "MULTITAP_DIAGNOSTICS": "1"}
    with TemporaryDirectory() as folder, subprocess.Popen(
            [sys.argv[1]], cwd=folder, env=env, stdin=subprocess.PIPE,
            stdout=subprocess.PIPE, text=True) as helper:
        yield Session(folder, helper)
        helper.stdin.close()
        assert helper.wait(3) == 0


with session("exit-game") as s:
    assert not s.wait()["steamPanel"] and not s.events
    s.stage("launch")
    game = s.wait()
    assert game["steamPanel"] and not game["players"] and not game["reserved"]
    assert s.events == ["game-group-requested"]
    s.wait("heartbeat")
    assert s.events == ["game-group-requested"]
    s.send(game="42")
    assert s.wait()["message"] and "panel-requested" not in s.events
    s.send()
    assert s.wait("diagnostic")["diagnostic"] == "panel-requested"
    assert s.events == ["game-group-requested", "panel-requested"]
    s.stage("exit-game")
    assert not s.wait()["steamPanel"]
    s.send()
    assert s.wait()["message"] and s.events.count("panel-requested") == 1
    s.stage("launch")
    assert s.wait()["steamPanel"] and s.events.count("game-group-requested") == 2
    s.stage("offline")
    disconnected = s.wait()
    assert not disconnected["connected"] and not disconnected["steamPanel"]

with session() as s:
    assert s.wait()["steamPanel"] and s.events == ["game-group-requested"]
    s.send()
    assert "restart" in s.wait()["message"] and s.events[-1] == "panel-requested"

for missing in ("", "create"):
    with session("existing", missing) as s:
        assert s.wait()["steamPanel"]
        s.send()
        assert s.wait("diagnostic")["diagnostic"] == "panel-requested"
        assert "game-group-requested" not in s.events and s.events.count("panel-requested") == 1

with session(missing="create") as s:
    assert s.wait()["steamPanel"] and not s.events
    s.send()
    assert "in Steam first" in s.wait()["message"] and not s.events

with session("delayed") as s:
    assert s.wait()["steamPanel"]
    s.send()
    assert "preparing" in s.wait()["message"]
    s.send("link")
    assert s.wait()["reserved"]
    s.send()
    assert "preparing" in s.wait()["message"]
    s.send("end")
    assert not s.wait()["reserved"]
    s.send("link")
    assert s.wait()["reserved"]
    s.stage("published")
    while not s.wait()["link"]:
        pass
    assert s.events.count("game-group-requested") == 1 and "overlay-requested" not in s.events

with session(missing="overlay") as s:
    assert not s.wait()["steamPanel"] and s.events == ["game-group-requested"]
    s.send()
    assert s.wait()["message"] and "panel-requested" not in s.events
    s.send("link")
    assert s.wait()["reserved"] and s.events[-1] == "group-reused"

for start, missing in (("desktop", ""), ("", "sessions")):
    with session(start, missing) as s:
        assert not s.wait()["steamPanel"] and not s.events
        s.send()
        assert s.wait()["message"] and not s.events
