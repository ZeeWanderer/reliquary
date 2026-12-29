"""Drive a private desktop bus and the real window, helper and demo roster."""
import concurrent.futures
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
from unittest.mock import patch

exe = Path(sys.argv[1]).resolve()
assert os.environ.get("DBUS_SESSION_BUS_ADDRESS")

def run(*args, good=True):
    result = subprocess.run([exe, *args], capture_output=True, text=True, timeout=14)
    assert result.returncode == (0 if good else 1), (args, result)
    data = json.loads(result.stdout)
    assert data["ok"] == good, data
    for private in ('"id"', '"name"', '"url"', '"link"', '"owner"', '"token"'):
        assert private not in result.stdout, result.stdout
    return data

def demo(*args, **kwargs):
    return run("--demo", *args, **kwargs)

def wait_exit():
    for _ in range(100):
        result = subprocess.run([exe, "--demo", "status"], capture_output=True, timeout=8)
        if result.returncode and b"not running" in result.stdout:
            return
        time.sleep(.03)
    raise AssertionError("Window still registered")

with tempfile.TemporaryDirectory() as root:
    os.environ.update(HOME=root, XDG_RUNTIME_DIR=root, XDG_CONFIG_HOME=root,
                      QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="software")
    with patch.dict(os.environ, PATH=root):
        assert run("launcher", "check", good=False)["status"] == "Bubblewrap"
        probe = Path(root, "bwrap")
        probe.write_text('#!/bin/sh\nfor last do :; done\ntest "$last" = /usr/bin/true\n')
        probe.chmod(0o700)
        assert run("launcher", "check") == {"ok": True, "status": "Ready"}
        assert run("launcher", "option")["option"].endswith('" %command%')
        failed = run("launcher", "check", root, good=False)
        assert failed["status"] == "Package" and "error" in failed and root not in str(failed)
        run("launcher", "option", root, good=False)
        run("--start", "launcher", "check", good=False)
        demo("launcher", "check", good=False)
    run("status", good=False)
    run("guest", "--start", good=False)
    run("--demo", "--start", "input", "a", "invalid", "on", good=False)
    run("--demo", "--start", "pad", "abc", "move", "on", good=False)
    run("status", good=False)
    with concurrent.futures.ThreadPoolExecutor(3) as pool:
        states = list(pool.map(lambda _: demo("status", "--start", "--guests", "0"), range(3)))
    assert len({s["pid"] for s in states}) == 1 and all(s["players"] == [] and s["connected"] for s in states)
    pid = states[0]["pid"]
    assert demo("show")["pid"] == pid
    subprocess.run([exe, "--demo"], timeout=8, check=True)
    assert demo("status")["pid"] == pid
    run("end", good=False)
    run("status", "--start", good=False)
    pending, = demo("invite", "1")["players"]
    assert pending["pending"]
    demo("input", pending["ref"], "gamepad", "on", good=False)
    demo("invite", "1", good=False)
    seat, = demo("join", pending["ref"])["players"]
    assert seat["ref"] != pending["ref"] and not seat["pending"] and seat["mask"] == 0
    demo("join", pending["ref"], good=False)
    demo("remove", pending["ref"], good=False)
    first, second = demo("guest")["players"]
    assert first == seat and second["ref"] != first["ref"] and not second["pending"]
    demo("quit", good=False)
    for device in ("gamepad", "keyboard", "mouse"):
        demo("input", first["ref"], device, "on")
    both = demo("input", second["ref"], "gamepad", "on")
    assert [g["mask"] for g in both["players"]] == [7, 1]
    assert demo("input", first["ref"], "mouse", "off")["players"][0]["mask"] == 3
    a, b = first["ref"], second["ref"]
    demo("pad", a, "button_a", "on")
    assert demo("pad", b, "button_b", "on")["gamepad"]["buttons"] == ["button_a"]
    demo("test-pads", "maybe", good=False)
    testing = demo("test-pads", "on")["gamepad"]
    assert not testing["enabled"] and testing["testing"] and 0 < testing["remaining"] <= 15
    assert testing["check"] == {"complete": False, "sampled": 2, "detected": 2, "peak": 2}
    assert [d["player"] for d in testing["order"]] == [1, 2]
    assert all(d["active"] and d["seen"] and not d["local"] and not d["contributing"] for d in testing["order"])
    assert [d["slot"] for d in testing["order"]] == [1, 2]
    assert all(set(d) == {"slot", "player", "local", "known", "permitted", "active", "seen", "contributing",
                          "solo", "withHost"} and not d["solo"] and not d["withHost"]
               for d in testing["order"])
    stopped = demo("test-pads", "off")["gamepad"]
    assert "check" not in stopped
    assert not stopped["testing"] and all(not d["active"] and not d["seen"] for d in stopped["order"])
    demo("share", "attach", good=False)
    demo("share", "live", good=False)
    demo("share", "next", good=False)
    shared = demo("share", "on")["gamepad"]
    assert all(d["contributing"] for d in shared["order"])
    assert demo("test-pads", "on")["gamepad"]["active"]
    assert shared["active"] and shared["buttons"] == ["button_a", "button_b"]
    demo("pad", b, "button_a", "on")
    assert demo("pad", a, "button_a", "off")["gamepad"]["buttons"] == ["button_a", "button_b"]
    demo("pad", a, "move", "-0.5", "0")
    assert demo("pad", b, "move", "0", "1")["gamepad"]["move"] == [-.5, 0]
    assert demo("pad", a, "move", "0", "0")["gamepad"]["move"] == [0, 1]
    demo("pad", b, "move", "nan", "0", good=False)
    demo("pad", b, "unknown", "on", good=False)
    revoked = demo("input", b, "gamepad", "off")["gamepad"]
    assert not any(revoked["order"][1][k] for k in ("active", "seen", "permitted", "contributing"))
    assert not revoked["active"] and not revoked["buttons"] and revoked["move"] == [0, 0]
    demo("pad", b, "button_a", "on", good=False)
    assert not demo("input", b, "gamepad", "on")["gamepad"]["buttons"]
    assert len(demo("remove", second["ref"])["players"]) == 1
    finished = demo("end")
    assert not finished["gamepad"]["testing"] and not finished["gamepad"]["order"]
    assert not finished["players"] and not finished["gamepad"]["enabled"]
    demo("quit")
    wait_exit()
    again = demo("guest", "--start", "--guests", "0")
    assert again["pid"] != pid and len(again["players"]) == 1
    demo("remove", first["ref"], good=False)
    one, two = demo("guest")["players"]
    for g in (one, two):
        demo("input", g["ref"], "gamepad", "on")
    assert demo("share", "on")["gamepad"]["active"]
    assert demo("pad", two["ref"], "point", "1", "-1")["gamepad"]["point"] == [1, -1]
    assert demo("share", "off")["gamepad"]["point"] == [0, 0]
    demo("end")
    demo("quit")
    wait_exit()

    # Exercise the production CLI path without loading the native Steam client.
    # Copy the GUI so its sibling helper resolves to the test adapter only.
    folder = Path(root)
    fixture = Path(sys.argv[2]).resolve()
    exe = Path(shutil.copy2(exe, folder / "multitap"))
    (folder / "multitap-steam").symlink_to(fixture)
    (folder / ".steam").mkdir()
    (folder / "steam").symlink_to(shutil.which("sleep"))
    os.chdir(folder)
    with subprocess.Popen([folder / "steam", "20"]) as standin:
        try:
            (folder / ".steam/steam.pid").write_text(str(standin.pid))
            live = run("--start", "status")
            assert live["connected"] and not live["demo"] and live["game"] == "43"
            order = run("order")["lastSteamOrder"]
            assert order["connected"] == 3 and order["visible"] == 2 and "token" not in order
            assert not order["movable"] and not order["groupReady"]
            run("order", "first", "2", good=False)
            run("order", "move", "0", "2", good=False)
            demo("guest", good=False)
            run("guest", good=False)
            run("share", "on", good=False)
            run("handoff", "1", good=False)
            run("handoff", "2", good=False)
            assert run("handoff", "off")["ok"]
            assert run("test-pads", "on")["gamepad"]["testing"]
            assert not run("test-pads", "off")["gamepad"]["testing"]
            assert "idle" in run("share", "next", good=False)["error"]
            assert run("panel")["pid"] == live["pid"]
            before = run("order")["lastSteamOrder"]
            assert before["movable"]
            run("order", "first", "5", good=False)  # No emulated slot.
            first = run("order", "first", "2")["lastSteamOrder"]
            assert first["rows"][0] == before["rows"][1]
            assert run("order", "undo")["lastSteamOrder"]["rows"] == before["rows"]
            run("order", "undo", good=False)
            moved = run("order", "move", "1", "4")["lastSteamOrder"]
            assert moved["rows"][3] == before["rows"][0] and not moved["rows"][0]["number"]
            assert run("order", "undo")["lastSteamOrder"]["rows"] == before["rows"]
            run("quit")
            wait_exit()
            os.environ["MULTITAP_TEST_START"] = "exit-game"
            assert not run("--start", "order")["lastSteamOrder"]["movable"]
            assert run("--start", "share", "next-live")["gamepad"]["allowTemporary"]
            run("quit")
            wait_exit()
            (folder / "steamapps/common/Wolf").mkdir(parents=True)
            (folder / "steamapps/appmanifest_3884860.acf").write_text(
                '"appid" "3884860" "name" "Wolf" "installdir" "Wolf" "stateflags" "4"')
            armed = run("--start", "share", "next")["gamepad"]
            assert armed["armed"] and not armed["enabled"] and not armed["allowTemporary"]
            assert not run("share", "off")["gamepad"]["armed"]
            run("share", "next")
            run("quit")
            wait_exit()
            assert not run("--start", "status")["gamepad"]["armed"]
            run("quit")
            wait_exit()
        finally:
            standin.terminate()
