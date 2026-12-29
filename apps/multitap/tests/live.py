"""Exercise the worker through a cold game start with a test Steam client."""
import json
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory


def run(helper, root):
    def set_file(name, text=""):
        pending = root / "next"
        pending.write_text(text)
        pending.replace(root / name)

    def send(action, game="3884860", **fields):
        print(json.dumps(dict(action=action, game=game, **fields)), file=helper.stdin, flush=True)

    def wait(predicate):
        for line in helper.stdout:
            frame = json.loads(line)
            if "players" in frame and predicate(frame, frame["gamepad"]):
                return frame
        raise AssertionError("Unexpected helper exit")

    def pads(predicate):
        return wait(lambda _, p: predicate(p))["gamepad"]

    def arm(temporary=False):
        send("share", "0", enabled=True, next=True, live=temporary)
        state = pads(lambda p: p.get("armed"))
        assert not state["enabled"] and state["allowTemporary"] == temporary

    def marker(status="Ready"):
        start = Path("/proc/self/stat").read_text().rsplit(") ", 1)[1].split()[19]
        set_file("multitap-pad-3884860", f"{os.getpid()} {start} {status}")

    def separate_launch():
        (root / "reader-open").unlink(missing_ok=True)
        set_file("scenario", "wolf")
        state = pads(lambda p: p.get("canLive"))
        assert not state["enabled"] and not state["detected"] and "live" not in state
        assert "outputSlot" not in state and not state["order"]
        set_file("scenario", "exit-game")
        assert not pads(lambda p: p.get("canArm"))["armed"]
        assert not (root / "virtual").exists() and not (root / "reader-open").exists()

    pads(lambda p: p.get("canArm"))
    separate_launch()
    # A skipped launch still permits read-only checks. Never silently switch
    # the user to a virtual controller or make the game use another Proton.
    marker("Namespace GE")
    set_file("scenario", "wolf")
    skipped = pads(lambda p: "Bubblewrap" in p.get("issue", ""))
    assert skipped["build"] == "GE-Proton" and skipped["canCheck"] and not skipped.get("canLive")
    for name in ("window", "existing", "host-tap"):
        set_file(name)
    send("test-pads", enabled=True)
    checking = pads(lambda p: p.get("check", {}).get("detected") == 1)
    assert checking["monitor"] == "ready" and checking["issue"] == skipped["issue"]
    assert not checking["enabled"] and not (root / "virtual").exists()
    send("test-pads", enabled=False)
    pads(lambda p: not p["testing"])
    set_file("scenario", "exit-game")
    pads(lambda p: p.get("canArm"))
    for name in ("multitap-pad-3884860", "reader-open", "window", "existing", "host-tap"):
        (root / name).unlink()
    arm()
    set_file("scenario", "launch")
    waiting = wait(lambda f, _: f["game"] == "43")["gamepad"]
    assert waiting["selected"] and waiting["awaitingAdapter"] and "live" not in waiting
    assert not (root / "virtual").exists() and not (root / "reader-open").exists()
    send("share", "43", enabled=False)
    assert not pads(lambda p: not p.get("selected")).get("awaitingAdapter")
    set_file("scenario", "exit-game")
    assert not pads(lambda p: p.get("canArm"))["armed"]

    # Both early and late launch markers work without starting a worker.
    for late in (False, True):
        arm()
        if not late:
            marker()
        set_file("scenario", "wolf")
        if late:
            pads(lambda p: p.get("awaitingAdapter"))
            marker()
        pending = pads(lambda p: p.get("waiting") and "live" not in p)
        assert pending["enabled"] and not (root / "virtual").exists() and not (root / "reader-open").exists()
        send("share", enabled=False)
        pads(lambda p: not p.get("enabled"))
        set_file("scenario", "exit-game")
        assert not pads(lambda p: p.get("canArm"))["armed"]
        (root / "multitap-pad-3884860").unlink()

    arm(temporary=True)
    set_file("scenario", "wolf")
    pads(lambda p: p.get("live") == "starting" and p["available"])
    assert not (root / "virtual").exists()
    send("share", enabled=False)
    pads(lambda p: not p["enabled"] and "live" not in p)
    set_file("scenario", "exit-game")
    pads(lambda p: p.get("canArm"))
    arm(temporary=True)
    set_file("scenario", "wolf")
    pads(lambda p: p.get("live") == "starting" and p["available"])
    set_file("background")
    set_file("window")
    assert not pads(lambda p: p.get("live") == "focus").get("connectPads")
    assert not (root / "virtual").exists()
    (root / "background").unlink()
    assert pads(lambda p: p.get("live") == "ready")["connectPads"]
    set_file("background")
    assert pads(lambda p: p.get("live") == "focus")["connectPads"]
    (root / "background").unlink()
    set_file("sources")
    order = pads(lambda p: p.get("controllers") == 2)["order"]
    assert order[0]["local"] and not order[1]["local"] and not order[1]["permitted"]
    send("invite", target="1")
    wait(lambda f, _: f["players"] and f["players"][0]["submitted"])
    set_file("scenario", "wolf-direct")
    guest = wait(lambda f, _: f["players"] and not f["players"][0]["pending"]
                 and not f["players"][0]["awaiting"])["players"][0]
    send("input", target=guest["token"], device=0, enabled=True)
    ready = pads(lambda p: p.get("contributors") == 2)
    assert ready["order"][1]["player"] == 1
    assert [row["model"] for row in ready["order"]] == ["PS4", "Xbox 360"]
    events = ["1", "3"]
    assert (root / "events").read_text().splitlines() == events
    with (root / "virtual").open() as output:
        for gap in ("empty-order", "wrong-output", "stale"):
            set_file(gap)
            paused = pads(lambda p: p.get("live") == "recovering")
            assert paused["enabled"] and not paused["active"] and not paused["contributors"]
            assert not paused["order"] and "outputSlot" not in paused
            if gap != "stale":
                (root / gap).unlink()
            ready = pads(lambda p: p.get("contributors") == 2)
            assert ready["outputSlot"] == 1 and [row["slot"] for row in ready["order"]] == [2, 3]
            assert os.path.samefile(output.fileno(), root / "virtual")
            if gap == "stale":
                (root / gap).unlink()
            events.extend(["0", "3"])
            assert (root / "events").read_text().splitlines() == events
    assert (root / "reader-open").read_text() == "11"
    set_file("swapped")
    swapped = pads(lambda p: p.get("live") == "reorder")
    assert swapped["enabled"] and not swapped["contributors"] and swapped["outputSlot"] == 2
    assert [row["slot"] for row in swapped["order"]] == [1, 3]
    (root / "swapped").unlink()
    pads(lambda p: p.get("contributors") == 2)
    send("test-pads", enabled=True)
    pads(lambda p: p.get("check", {}).get("peak") == 2)
    set_file("background")
    paused = pads(lambda p: p.get("live") == "focus")
    assert not paused["contributors"] and paused["selected"]
    result = pads(lambda p: p.get("check", {}).get("complete"))
    assert result["check"] == {"complete": True, "sampled": 2, "detected": 2, "peak": 2}
    assert all(row["seen"] and not row["active"] for row in result["order"])
    (root / "background").unlink()
    pads(lambda p: p.get("contributors") == 2)
    send("input", target=guest["token"], device=0, enabled=False)
    revoked = pads(lambda p: p.get("contributors") == 1 and not p["order"][1]["permitted"])
    assert "check" not in revoked and not any(d["seen"] for d in revoked["order"])
    set_file("empty-order")
    pads(lambda p: p.get("live") == "recovering")
    set_file("unmapped")
    (root / "empty-order").unlink()
    recovered = pads(lambda p: p.get("live") == "ready" and not p["order"][1]["known"])
    assert not recovered["order"][1]["local"] and recovered["contributors"] == 1
    set_file("host-only")
    assert pads(lambda p: p.get("controllers") == 1)["order"][0]["local"]
    (root / "host-only").unlink()
    returned = pads(lambda p: p.get("controllers") == 2)
    assert returned["contributors"] == 1 and not returned["order"][1]["known"]
    assert not returned["order"][1]["local"] and not returned["order"][1]["permitted"]
    (root / "unmapped").unlink()
    mapped = pads(lambda p: p["order"][1]["player"] == 1)
    assert not mapped["order"][1]["permitted"] and mapped["contributors"] == 1
    assert (root / "events").read_text().splitlines() == events + ["0", "3", "0", "3", "1", "0", "1"]
    set_file("scenario", "wolf-gone")
    # An empty roster without a stop event revokes all guest input but
    # must not release the key on its own.
    gap = wait(lambda f, p: not f["players"] and not p.get("permitted"))["gamepad"]
    assert gap["selected"] and gap["enabled"] and not gap["active"]
    send("share", enabled=False)
    assert not pads(lambda p: "live" not in p)["selected"]
    assert not (root / "virtual").exists()
    # Explicit Separate takes precedence even while waiting for a lost pad.
    send("share", live=True, enabled=True)
    pads(lambda p: p.get("live") == "ready")
    set_file("empty-order")
    pads(lambda p: p.get("live") == "recovering")
    send("share", enabled=False)
    stopped = pads(lambda p: not p.get("enabled") and p.get("canLive"))
    assert not stopped["order"] and "live" not in stopped and "outputSlot" not in stopped
    assert not (root / "virtual").exists()
    (root / "empty-order").unlink()
    set_file("scenario", "exit-game")
    pads(lambda p: p.get("canArm"))
    separate_launch()


with TemporaryDirectory() as folder:
    root = Path(folder)
    (root / "steamapps/common/Wolf").mkdir(parents=True)
    (root / "steamapps/appmanifest_3884860.acf").write_text(
        '"appid" "3884860" "name" "Wolf" "installdir" "Wolf" "stateflags" "4"')
    env = dict(os.environ, MULTITAP_TEST_START="exit-game", XDG_RUNTIME_DIR=folder, HOME=folder)
    with subprocess.Popen([sys.argv[1]], cwd=root, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, env=env, text=True) as helper:
        try:
            run(helper, root)
        finally:
            helper.stdin.close()
            assert helper.wait(3) == 0
