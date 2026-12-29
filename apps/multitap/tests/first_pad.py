"""Optional integration test with stock Proton, synthetic controllers and no Steam."""
import json
import os
from pathlib import Path
import shutil
from statistics import median
import subprocess
import sys
from tempfile import TemporaryDirectory

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here.parent / "proton"))
import launch


def trial(helper, proton, root):
    # This test may only find a process in its own disposable PID namespace.
    assert os.getpid() == 1 and os.readlink("/proc/self") == "1"
    host = root / "steamapps/common/Wolf"
    host.mkdir(parents=True)
    (root / "steamapps/appmanifest_3884860.acf").write_text(
        '"appid" "3884860" "name" "Wolf" "installdir" "Wolf" "stateflags" "4"')
    (root / "existing").touch()
    image = host / "TheWolfAmongUsRemastered.exe"
    subprocess.run(["x86_64-w64-mingw32-gcc", "-O2", here / "poll.c", "-o", image], check=True)
    files = proton / "files"
    prefix = root / "share/default_pfx"
    shutil.copytree(files / "share/default_pfx", prefix, symlinks=True)
    (root / "lib").symlink_to(files / "lib")
    for drive, link in [("c:", "../drive_c"), ("z:", "/")]:
        destination = prefix / "dosdevices" / drive
        destination.unlink(missing_ok=True)
        destination.symlink_to(link)
    env = dict(LC_ALL="C.UTF-8", HOME=str(root), XDG_RUNTIME_DIR=str(root), TMPDIR=str(root), PATH="/usr/bin:/bin")
    wine = files / "bin/wine64"
    if not wine.exists():
        wine = files / "bin/wine"
    _, _, calls = launch.layout(proton)
    assert helper.name == "test-multitap-host"
    print(proton.name, flush=True)
    client = subprocess.Popen([wine, image, *(str(slot) for slot, _ in calls[:3]), "1800"],
                              env=dict(env, WINEPREFIX=str(prefix), WINEDEBUG="-all",
                                       WINEDLLOVERRIDES="mscoree,mshtml=",
                                       LD_LIBRARY_PATH=f"{files}/lib:{proton / launch.UNIX}"),
                              cwd=root, stdout=subprocess.PIPE, text=True, pipesize=65536)

    def poll():
        fields = client.stdout.readline().split()
        assert len(fields) == 6 and fields[2] == "0.5", fields
        return int(fields[1]), float(fields[3]), float(fields[4]), int(fields[5])

    def observe(mask, y):
        # Ignore transitions that fell in the middle of a controller poll.
        costs = []
        for _ in range(400):
            pressed, stick, cost, _ = poll()
            if (pressed, stick) != (mask, y):
                costs.clear()
                continue
            costs.append(cost)
            if len(costs) == 15:
                print(f"  {mask:3} point.y {y:2} median {median(costs):.1f} us", flush=True)
                return
        raise AssertionError(("No stable input", mask, y, pressed, stick))

    def idle():
        (root / "idle").touch()
        for line in client.stdout:
            if line.strip() == "idle":
                return
        raise AssertionError("Client did not stop polling")

    def handoff():
        # Both players are holding A. Deliberately let the game see the
        # first pad's release well before the independent Steam Input reader.
        (root / "first-up").touch()
        released = 0
        for _ in range(400):
            pressed, stick, _, first_down = poll()
            assert (pressed, stick) == (112, -1), ("lost a shared hold", pressed, stick)
            if not first_down:
                released += 1
                if released == 15:
                    break
        assert released == 15, "The client never sampled the first pad's release"
        (root / "reader-up").touch()
        for _ in range(15):
            pressed, stick, _, first_down = poll()
            assert (pressed, stick, first_down) == (112, -1, 0)
        (root / "guest-up").touch()
        observe(96, -1)
        (root / "guest-up").unlink()
        observe(112, -1)

    observe(16, 0)
    pid, = [entry.parent.name for entry in Path("/proc").glob("[0-9]*/comm")
            if entry.read_text().strip() == image.name[:15]]
    (root / "window").write_text(pid)
    with subprocess.Popen([helper], cwd=root, env=dict(env, MULTITAP_TEST_START="wolf"),
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as session:
        def send(action, **fields):
            print(json.dumps(dict(action=action, game="3884860", **fields)), file=session.stdin, flush=True)

        def wait(check):
            for line in session.stdout:
                frame = json.loads(line)
                pads = frame.get("gamepad", {})
                assert not pads.get("issue"), pads
                if "players" in frame and check(frame, pads):
                    return frame
            raise AssertionError("Helper closed")

        try:
            wait(lambda f, _: f.get("game") == "3884860")
            send("share", attach=True, enabled=True)
            wait(lambda _, p: p.get("firstPad") and p.get("contributors") == 2 and p.get("applied"))
            observe(80, 0)
            send("invite", target="1")
            wait(lambda f, _: f["players"] and f["players"][0]["submitted"])
            (root / "scenario").write_text("wolf-direct")
            guest = wait(lambda f, _: f["players"] and not f["players"][0]["pending"]
                         and not f["players"][0]["awaiting"])["players"][0]
            send("input", target=guest["token"], device=0, enabled=True)
            wait(lambda _, p: p.get("contributors") == 3 and p.get("applied"))
            observe(112, -1)
            send("test-pads", enabled=True)
            wait(lambda _, p: p.get("check", {}).get("applied"))
            # Restart a check while the reader is still seeing all three
            # sources, but the independent client has stopped reading.
            idle()
            send("test-pads", enabled=True)
            fresh = wait(lambda _, p: p.get("check", {}).get("peak") == 3
                         and not p["check"]["applied"])["gamepad"]
            assert fresh["applied"] and fresh["testing"]
            (root / "idle").unlink()
            wait(lambda _, p: p.get("check", {}).get("applied"))
            observe(112, -1)
            (root / "background").touch()
            wait(lambda _, p: p.get("live") == "focus" and not p.get("applied"))
            observe(16, 0)
            idle()
            saved = wait(lambda _, p: p.get("check", {}).get("complete"))["gamepad"]
            assert not saved["applied"] and saved["check"] == {
                "complete": True, "sampled": 3, "detected": 3, "peak": 3, "applied": True}
            (root / "idle").unlink()
            (root / "background").unlink()
            wait(lambda _, p: p.get("contributors") == 3 and p.get("applied"))
            observe(112, -1)
            handoff()
            send("input", target=guest["token"], device=0, enabled=False)
            revoked = wait(lambda _, p: p.get("contributors") == 2 and p.get("applied"))
            assert "check" not in revoked["gamepad"]
            observe(64, 0)
            (root / "first-up").unlink()
            (root / "reader-up").unlink()
            observe(80, 0)
            send("share", enabled=False)
            wait(lambda _, p: "firstPad" not in p and not p.get("enabled"))
            observe(16, 0)
            assert not (root / "virtual").exists()
            assert "TracerPid:\t0\n" in Path(f"/proc/{pid}/status").read_text()
            send("share", attach=True, enabled=True)
            wait(lambda _, p: p.get("applied"))
            observe(80, 0)
            # The reader or Steam can disappear during a hold.
            session.stdin.close()
            assert session.wait(4) == 0
            observe(16, 0)
            assert "TracerPid:\t0\n" in Path(f"/proc/{pid}/status").read_text()
        finally:
            session.stdin.close()
            session.wait(4)
    client.stdout.read()
    assert not client.wait(timeout=19)
    print("PASS original → two local → guest → fresh test → focus → result → resume → overlap → release → revoke → original → reattach → disconnect", flush=True)


if __name__ == "__main__":
    if os.getpid() == 1:
        trial(Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3]))
    else:
        if len(sys.argv) < 3:
            raise SystemExit("Pass the preset bin directory and at least one Proton directory")
        for path in sys.argv[2:]:
            with TemporaryDirectory(dir=Path("build").resolve()) as temp:
                subprocess.run(["unshare", "--user", "--map-root-user", "--net", "--pid", "--fork",
                                "--mount-proc", sys.executable, "-B", __file__,
                                Path(sys.argv[1]).resolve() / "test-multitap-host",
                                Path(path).resolve(), temp], check=True, timeout=55,
                               env=dict(os.environ, TMPDIR=temp, TEMP=temp, TMP=temp))
