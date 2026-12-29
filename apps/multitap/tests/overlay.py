"""Exercise both launch orders with a private Steam adapter and no real games."""
from contextlib import contextmanager
import json
import os
from pathlib import Path
import subprocess
import sys
import time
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

    def send(self, action="panel", game="43", **fields):
        print(json.dumps({"action": action, "game": game, **fields}), file=self.helper.stdin, flush=True)

    def wait(self, key="players"):
        for line in self.helper.stdout:
            frame = json.loads(line)
            if "diagnostic" in frame:
                self.events.append(frame["diagnostic"])
            if key in frame:
                return frame
        raise AssertionError("Unexpected helper exit")


@contextmanager
def session(start="", missing="", *, automatic=False):
    env = {**os.environ, "MULTITAP_TEST_START": start, "MULTITAP_TEST_MISSING": missing,
           "MULTITAP_DIAGNOSTICS": "1"}
    with TemporaryDirectory() as folder, subprocess.Popen(
            [sys.argv[1], *(["--auto-group"] if automatic else [])], cwd=folder, env=dict(env, XDG_RUNTIME_DIR=folder), stdin=subprocess.PIPE,
            stdout=subprocess.PIPE, text=True) as helper:
        yield Session(folder, helper)
        helper.stdin.close()
        assert helper.wait(3) == 0


# Steam can already be hosting when the app starts, or join from the overlay
# while Multitap has its own pending invitation. No privilege reset or teardown.
with session("native") as s:
    player, = s.wait()["players"]
    assert player["external"] and not player["pending"] and player["unknown"] == 7
    s.send("link")
    while not s.wait()["link"]:
        pass
    s.send("end")
    ended = s.wait()
    assert not ended["reserved"] and ended["players"][0]["token"] == player["token"]
    assert "game-group-requested" not in s.events

with session("existing") as s:
    assert not s.wait()["players"]
    s.stage("native-join")
    player, = s.wait()["players"]
    assert player["external"] and player["name"] == "Pip" and player["mask"] == 1 and not player["unknown"]
    s.stage("stop")
    assert not s.wait()["players"]
    s.wait("heartbeat")
    s.send("order")
    assert not s.wait()["players"]  # Steam still returns the stopped session.

with session("existing") as s:
    assert not s.wait()["players"]
    s.stage("native-early")
    assert s.wait("diagnostic")["diagnostic"] == "join-notified"
    s.stage("native-late")
    player, = s.wait()["players"]
    assert player["external"] and player["unknown"] == 7
    s.send("input", target=player["token"], device=0, enabled=True)
    assert s.wait()["players"][0]["awaiting"] == 1
    assert s.wait()["players"][0]["mask"] == 1

with session("existing") as s:
    assert s.wait()["canOrder"] and not s.events
    s.send("order")
    view = s.wait()["steamOrder"]
    assert view["connected"] == 3 and view["visible"] == 2 and view["movable"]
    assert "123456789" not in str(view)
    s.send("swap", token=view["token"], **{"from": 0, "to": 1})
    moved = s.wait()["steamOrder"]
    assert [r["number"] for r in moved["rows"]] == [2, 1, 0, 0, 3]
    assert moved["rows"][-1]["unassigned"] and moved["rows"][-1]["type"] == 34
    assert "confirmed" in moved["message"]
    assert (moved["undoFrom"], moved["undoTo"]) == (1, 0)
    s.send("swap", token=moved["token"], **{"from": moved["undoFrom"], "to": moved["undoTo"]})
    restored = s.wait()["steamOrder"]
    assert restored["rows"] == view["rows"] and "undoFrom" not in restored
    s.send("swap", token=restored["token"], **{"from": 1, "to": 0})
    assert s.wait()["steamOrder"]["rows"] == moved["rows"]
    s.send("swap", token=view["token"], **{"from": 0, "to": 1})
    stale = s.wait()["steamOrder"]
    assert "changed" in stale["message"] and stale["rows"] == moved["rows"]
    s.send("swap", token=stale["token"], **{"from": 0, "to": 4})
    stale = s.wait()["steamOrder"]
    assert "different slot" in stale["message"] and stale["rows"] == moved["rows"]
    s.send("swap", token=stale["token"], **{"from": 1, "to": 3})
    moved = s.wait()["steamOrder"]
    assert [r["number"] for r in moved["rows"]] == [2, 0, 0, 1, 3]
    s.stage("reconnect")
    s.send("swap", token=moved["token"], **{"from": 0, "to": 1})
    swapped = s.wait()["steamOrder"]
    assert "changed" in swapped["message"] and "undoFrom" not in swapped
    assert not s.events

# Moving out of the last visible slot must not let the unassigned pad
# below the list take the place of the undo destination.
with session("existing") as s:
    s.wait()
    s.stage("sparse-order")
    s.send("order")
    before = s.wait()["steamOrder"]
    assert [r["number"] for r in before["rows"]] == [0, 2, 0, 0, 0, 1, 3]
    s.send("swap", token=before["token"], **{"from": 5, "to": 0})
    moved = s.wait()["steamOrder"]
    assert (moved["undoFrom"], moved["undoTo"]) == (0, 5)
    assert moved["rows"][5]["number"] == 0 and moved["rows"][6]["unassigned"]
    s.send("swap", token=moved["token"], **{"from": moved["undoFrom"], "to": moved["undoTo"]})
    restored = s.wait()["steamOrder"]
    assert restored["rows"] == before["rows"] and "undoFrom" not in restored

# Steam can expose a working local pad with no gamepad index. After a
# layout change the same pad becomes assignable. Never reuse the old row
# as a slot, even when its row number and controller number coincide.
with session("existing") as s:
    s.wait()
    s.stage("native-only")
    s.send("order")
    before = s.wait()["steamOrder"]
    assert before["visible"] == 0 and before["connected"] == 1
    assert before["rows"] == [{"number": 1, "type": 34, "unassigned": True}]
    s.stage("mixed-layout")
    s.send("order")
    after = s.wait()["steamOrder"]
    assert after["visible"] == 1 and after["rows"][0] == {"number": 1, "type": 34}
    s.stage("second-pad")
    s.send("swap", token=before["token"], **{"from": 0, "to": 1})
    pair = s.wait()["steamOrder"]
    assert "changed" in pair["message"] and pair["visible"] == 2
    s.send("swap", token=pair["token"], **{"from": 1, "to": 0})
    first = s.wait()["steamOrder"]
    assert [r["number"] for r in first["rows"]] == [2, 1, 0, 0]
    assert not s.events

for stage, result in (("read-only", "cannot"), ("unconfirmed", "hasn’t confirmed")):
    with session("existing") as s:
        s.wait()
        s.stage(stage)
        s.send("order")
        view = s.wait()["steamOrder"]
        assert view["movable"] == (stage != "read-only")
        s.send("swap", token=view["token"], **{"from": 0, "to": 1})
        after = s.wait()["steamOrder"]
        assert result in after["message"] and after["rows"] == view["rows"]

with session() as s:
    assert s.wait()["steamPanel"] and not s.events
    s.wait("heartbeat")
    assert not s.events
    s.send(game="42")
    assert s.wait()["message"] and not s.events
    s.send()
    assert "Auto-create group" in s.wait()["message"]
    assert s.events == ["game-group-requested", "panel-requested"]
    s.send("link")
    assert s.wait()["reserved"] and s.events[-1] == "group-reused"

with session("exit-game") as s:
    assert not s.wait()["steamPanel"]
    s.stage("launch")
    assert s.wait()["steamPanel"] and not s.events
    s.send("auto-group", enabled=True)
    s.wait("heartbeat")
    assert not s.events  # Saving a preference must not change the current session.
    s.stage("exit-game")
    assert not s.wait()["steamPanel"]
    s.stage("launch")
    assert s.wait()["steamPanel"] and s.events == ["game-group-requested"]
    s.send("auto-group", enabled=False)
    s.send()
    assert s.wait("diagnostic")["diagnostic"] == "panel-requested"
    s.stage("exit-game")
    assert not s.wait()["steamPanel"]
    s.stage("launch")
    assert s.wait()["steamPanel"] and s.events.count("game-group-requested") == 1
    s.send("link")
    assert s.wait()["reserved"] and s.events.count("game-group-requested") == 2

with session("exit-game", automatic=True) as s:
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

with session(automatic=True) as s:
    assert s.wait()["steamPanel"] and s.events == ["game-group-requested"]
    s.send()
    assert "restart" in s.wait()["message"] and s.events[-1] == "panel-requested"

for automatic, missing in ((False, ""), (True, ""), (True, "create")):
    with session("existing", missing, automatic=automatic) as s:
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

with session(missing="overlay", automatic=True) as s:
    assert not s.wait()["steamPanel"] and s.events == ["game-group-requested"]
    s.send()
    assert s.wait()["message"] and "panel-requested" not in s.events
    s.send("link")
    assert s.wait()["reserved"] and s.events[-1] == "group-reused"

for start, missing in (("desktop", ""), ("", "sessions")):
    with session(start, missing, automatic=True) as s:
        assert not s.wait()["steamPanel"] and not s.events
        s.send()
        assert s.wait()["message"] and not s.events


# A normal launch has no adapter and no named actions. The timed reader
# counts only permitted native events and reports actual emulated slots.
with session("existing") as s:
    s.wait()
    for marker in ("existing", "window", "host-tap", "guest-tap"):
        (s.folder / marker).touch()
    s.send("test-pads", enabled=True)

    def reading(predicate):
        while True:
            state = s.wait()["gamepad"]
            assert not state.get("issue") and not state["selected"] and "live" not in state
            if predicate(state):
                return state

    state = reading(lambda p: p.get("check", {}).get("detected") == 1)
    assert state["check"]["sampled"] == 1 and state["check"]["peak"] == 1
    assert [row["gamepadSlot"] for row in state["order"]] == [0, 1, -1]
    assert state["order"][0]["solo"] and not state["order"][1]["permitted"]
    s.stage("native-join")
    state = reading(lambda p: p.get("check", {}).get("peak") == 2)
    assert state["order"][1]["withHost"] and state["order"][1]["player"] == 1
    assert not state["order"][2]["sampled"] and not state["active"]
    assert not (s.folder / "virtual").exists() and not (s.folder / "events").exists()
    s.send("test-pads", enabled=False)
    assert not reading(lambda p: not p["testing"])["order"]

# Native game actions use the original first controller even with no Steam
# slot. Only a permitted guest may replace its input, and only on request.
with session("existing") as s:
    assert not s.wait()["players"]
    s.stage("native-join")
    assert s.wait()["players"][0]["mask"] == 1
    fixture = Path(sys.argv[1]).with_name("test-multitap-pads")
    with subprocess.Popen([fixture, "--fixture", str(s.helper.pid)], stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, text=True) as game:
        def poll(command="p"):
            print(command, file=game.stdin, flush=True)
            return game.stdout.readline().strip()

        def expect(value):
            for _ in range(30):
                if poll() == value:
                    return
                time.sleep(.04)
            raise AssertionError(value)

        try:
            assert poll() == "host"
            time.sleep(.3)
            assert poll() == "host"
            state = s.wait()["gamepad"]
            assert state["canHandoff"] and not state["selected"]
            host, guest = state["order"]
            assert host["local"] and guest["permitted"] and guest["player"] == 1
            def give():
                s.send("handoff", slot=2, generation=guest["generation"], primary=host["generation"],
                       instance=state["instance"])

            give()
            expect("guest")
            s.send("handoff", slot=0, instance=state["instance"])
            expect("host")
            give()
            expect("guest")
            s.send("share", enabled=True)
            expect("both")
            # A previous shared read and simultaneous presses of the same
            # button do not prove that a peer changed this game's result.
            assert poll("m") == "host"
            s.send("test-pads", enabled=True)
            def check_read(applied):
                # Keep the fixture polling through several helper updates.
                for _ in range(9):
                    poll()
                    time.sleep(.08)
                for _ in range(25):
                    pads = s.wait()["gamepad"]
                    check = pads.get("check", {})
                    if check.get("peak") == 2 and check.get("applied") is applied:
                        assert pads["order"][1]["returned"] is applied
                        return
                    if check.get("complete"):
                        break
                raise AssertionError(pads)

            check_read(False)
            assert poll("g") == "both"
            check_read(True)
            s.send("test-pads", enabled=False)
            s.send("share", enabled=False)
            expect("host")
            give()
            expect("guest")
            assert poll("r") == "host"
            # A stale request cannot hand control to the replacement.
            give()
            time.sleep(.3)
            assert poll() == "host"
            # End the producing process with sharing still selected and no
            # Steam game ID transition. A replacement must start in Separate.
            s.send("share", enabled=True, request="armed")
            assert not s.wait("reply")["error"]
            s.send("order")
            assert s.wait()["gamepad"]["selected"]
        finally:
            game.stdin.close()
            assert game.wait(3) == 0
    while True:
        current = s.wait()
        if not current["gamepad"].get("detected"):
            break
    assert current["game"] == "43" and current["players"][0]["mask"] == 1
    assert not current["gamepad"]["selected"] and not current["gamepad"]["order"]
    with subprocess.Popen([fixture, "--fixture", str(s.helper.pid)], stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, text=True) as game:
        try:
            assert poll() == "host"
            time.sleep(.3)
            assert poll() == "host"
            while True:
                replacement = s.wait()["gamepad"]
                if replacement.get("detected"):
                    break
            assert not replacement["selected"] and replacement["canHandoff"]
            assert replacement["instance"] != state["instance"]
            # A release from a key pressed before restart cannot choose
            # the same controller numbers in a different game process.
            s.send("handoff", slot=2, generation=guest["generation"], primary=host["generation"],
                   instance=state["instance"], request="stale")
            assert s.wait("reply")["error"]
            assert poll() == "host"
            state = replacement
            give()
            expect("guest")
        finally:
            game.stdin.close()
            assert game.wait(3) == 0
