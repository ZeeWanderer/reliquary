"""Exercise the release executable inside a private session bus."""

import hashlib
import json
import os
import signal
import subprocess
import sys
import tempfile
import time
from contextlib import contextmanager
from pathlib import Path

binary = sys.argv[1]


def children(pid):
    return Path(f"/proc/{pid}/task/{pid}/children").read_text().split()


def editor_pid(pid):
    for _ in range(150):
        running = children(pid)
        if running:
            assert len(running) == 1
            # /proc exposes a forked child before exec. At this point its
            # argv can be empty or still show the parent's --login.
            child = int(running[0])
            try:
                image = Path(f"/proc/{child}/cmdline").read_bytes().split(b"\x00", 1)[0]
            except FileNotFoundError:
                image = b""
            if os.path.basename(image) in (b"crosspoint-editor", b"crosspoint-editord"):
                return child
        time.sleep(0.04)
    raise RuntimeError("no editor appeared")


@contextmanager
def private_bus():
    # Own the daemon so the test can exercise logout without touching Plasma.
    bus = subprocess.Popen(
        ["dbus-daemon", "--session", "--nofork", "--print-address=1"],
        stdout=subprocess.PIPE,
        text=True,
    )
    try:
        address = bus.stdout.readline().strip()
        if not address:
            raise RuntimeError("cannot start private bus")
        os.environ["DBUS_SESSION_BUS_ADDRESS"] = address
        os.environ["DBUS_SYSTEM_BUS_ADDRESS"] = address
        yield bus
    finally:
        bus.terminate()
        bus.wait(timeout=4)


@contextmanager
def login():
    process = subprocess.Popen([binary, "--login"])
    try:
        for _ in range(100):
            reply = subprocess.run(
                ["busctl", "--user", "status", "org.reliquary.Crosspoint"],
                check=False,
                capture_output=True,
            )
            if reply.returncode == 0:
                break
            time.sleep(0.04)
        else:
            raise RuntimeError("missing owner")
        yield process
    finally:
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=4)


def editor_handoff(runtime):
    # Two session buses let the old editor retain its real lease while a
    # replacement resident owns its name. No signals to the user's session.
    lease = Path(runtime) / "crosspoint-editor.lock"

    def owns(pid):
        try:
            return lease.read_bytes().partition(b"\n")[0] == str(pid).encode()
        except FileNotFoundError:
            return False

    def wait_for_editor(process):
        pid = editor_pid(process.pid)
        for _ in range(120):
            if owns(pid):
                return pid
            assert process.poll() is None
            time.sleep(.025)
        raise AssertionError("editor never acquired the lease")

    def quit_session(process, address):
        subprocess.run([
            "busctl", "--address=" + address, "call",
            f"org.kde.StatusNotifierItem-{process.pid}-1", "/TrayMenu",
            "com.canonical.dbusmenu", "Event", "isvu", "2", "clicked", "i", "0", "0",
        ], check=True, timeout=5)
        assert process.wait(timeout=5) == 0

    # Simulate an editor unable to finish a save within the stop budget.
    # Hold only the private child and always let it process owner loss.
    with private_bus(), login() as resident:
        subprocess.run([binary], check=True, timeout=5)
        editor = wait_for_editor(resident)
        child_fd = os.pidfd_open(editor)
        try:
            assert str(editor) in children(resident.pid)
            signal.pidfd_send_signal(child_fd, signal.SIGSTOP)
            try:
                resident.terminate()
                assert resident.wait(timeout=4) == 0
                assert owns(editor)
                assert Path(f"/proc/{editor}/exe").exists()
            finally:
                signal.pidfd_send_signal(child_fd, signal.SIGCONT)
        finally:
            os.close(child_fd)
        for _ in range(160):
            if not owns(editor):
                break
            time.sleep(.025)
        assert not owns(editor)

    with private_bus(), login() as previous:
        previous_bus = os.environ["DBUS_SESSION_BUS_ADDRESS"]
        subprocess.run([binary], check=True, timeout=5)
        original = wait_for_editor(previous)
        with private_bus():
            # A long-lived draft or writer must win. The pending launch
            # expires rather than taking over its files or opening later.
            result = subprocess.run([binary, "--profiles"], capture_output=True, timeout=6)
            assert result.returncode == 1 and b"previous window" in result.stderr, result
            assert owns(original)
            with login() as replacement:
                subprocess.run([binary, "--profiles"], check=True, timeout=5)
                child = editor_pid(replacement.pid)
                subprocess.run([binary, "--settings"], check=True, timeout=5)
                assert owns(original)
                quit_session(previous, previous_bus)
                assert wait_for_editor(replacement) == child
                subprocess.run([binary], check=True, timeout=5)
                assert editor_pid(replacement.pid) == child and owns(child)
                quit_session(replacement, os.environ["DBUS_SESSION_BUS_ADDRESS"])
                assert not lease.exists()


def profile_restart(index):
    # Only Arena owns this request. The absent keyboard must stay dormant
    # on Desktop unless Arena owns the lighting panel across profiles.
    unit = "0" * 24
    initial = {"version": 2, "games": {"Arena": "123"}, "follow": False,
               "profileOutputs": {"Arena": {unit: "typing"}}}
    index.write_text(json.dumps(initial))

    def cli(*args):
        return json.loads(subprocess.check_output([binary, "--cli", *args], timeout=5))

    def check(owner, phase):
        expected = {"owner": "running", "lighting": phase, "listening": False}
        for _ in range(50):
            report = cli("keyboard_status", "--device", unit)
            if report["live"] == expected:
                break
            time.sleep(.04)
        assert report["live"] == expected and report["savedAccess"]["typing"], report
        assert not children(owner.pid)

    with private_bus():
        for change in (dict(op="pin", profile="Arena"),
                       dict(op="lock", profile="Arena", device=unit, panel="lighting")):
            with login() as owner:
                check(owner, "off")
                changes = json.dumps([change])
                plan = cli("preview_routing", "--changes", changes)
                undo = cli("apply_routing", "--changes", changes, "--revision", plan["revision"])["undo"]
                check(owner, "waiting")
            with login() as restarted:
                check(restarted, "waiting")
                assert cli("apply_routing", "--changes", json.dumps(undo["changes"]),
                           "--revision", undo["revision"])["saved"]
                check(restarted, "off")
            assert json.loads(index.read_text()) == initial
        with login() as restarted:
            check(restarted, "off")


with tempfile.TemporaryDirectory(dir=Path.cwd()) as tmp:
    for name in (
        "HOME",
        "TMPDIR",
        "XDG_CONFIG_HOME",
        "XDG_CACHE_HOME",
        "XDG_RUNTIME_DIR",
    ):
        os.environ[name] = tmp
    os.environ.update(QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="software")
    def status(tool="power_status"):
        data = subprocess.check_output([binary, "--cli", tool, "--device", "0" * 24], timeout=5)
        return json.loads(data)["live"]

    with private_bus():
        assert status() == {"owner": "offline"}
        absent = subprocess.run([binary, "--session-usb"], capture_output=True, timeout=5)
        assert absent.returncode and not absent.stdout
        assert status("keyboard_status") == {"owner": "offline"}
        assert status() == {"owner": "offline"}
        # Contradictory launcher requests must fail before creating an owner.
        for flags in (("--settings", "--profiles"), ("--tray", "--demo"), ("--login", "--settings")):
            assert subprocess.run([binary, *flags], timeout=5).returncode == 2
        assert status() == {"owner": "offline"}
    # A service stop must return through Qt and unwind the resident's
    # hardware leases. Default signal termination returns a negative code.
    with private_bus(), login() as resident:
        assert status()["owner"] == "running"
        resident.terminate()
        assert resident.wait(timeout=4) == 0
    # The saved permission survives a login without the corresponding
    # keyboard. The listener must remain closed and the owner headless.
    index = Path(tmp) / "crosspoint" / "profiles.json"
    index.parent.mkdir(exist_ok=True)
    profile_restart(index)
    index.write_text(json.dumps({"version": 2, "games": {}, "keyboards": {"0" * 24: "typing"}}))
    with private_bus(), login() as process:
        attachments = json.loads(subprocess.check_output([binary, "--session-usb"], timeout=5))
        assert set(attachments) == {"usb"} and isinstance(attachments["usb"], list)
        assert all(len(tag) == 24 and set(tag) <= set("0123456789abcdef") for tag in attachments["usb"])
        for _ in range(60):
            report = status("keyboard_status")
            if report.get("lighting") == "waiting":
                break
            time.sleep(.04)
        assert report == {"owner": "running", "lighting": "waiting", "listening": False}, report
        assert not children(process.pid)
        # Simulate an editor lost after the atomic save, before the D-Bus
        # notification. The resident must forget access while still headless.
        saved = index.read_bytes()
        draft = index.with_suffix(".new")
        draft.write_text(json.dumps({"version": 2, "games": {}}))
        draft.replace(index)
        for _ in range(60):
            report = status("keyboard_status")
            if report.get("lighting") == "off":
                break
            time.sleep(.04)
        assert report == {"owner": "running", "lighting": "off", "listening": False}, report
        draft.write_bytes(saved)
        draft.replace(index)
        time.sleep(.1)
        assert status("keyboard_status") == report
        assert not children(process.pid)
    index.unlink()
    with private_bus() as bus, login() as process:
        # Login must work before the panel without loading GUI dependencies.
        maps = Path(f"/proc/{process.pid}/maps")
        for library in (
            "libQt6Quick",
            "libQt6Network",
            "libQt6WebSockets",
            "crosspoint-gsi",
            "crosspoint-led",
            "libQt6Gui",
            "libQt6Qml",
            "libvulkan",
            "libopenal",
            "libsndfile",
            "libsamplerate",
            "crosspoint-voice",
            "libei.so",
            "libpipewire-0.3",
        ):
            assert library not in maps.read_text()
        subprocess.run([binary, "--tray"], check=True, timeout=5)
        assert status() == {"owner": "running", "monitoring": False}
        assert status("keyboard_status") == {"owner": "running", "lighting": "off", "listening": False}
        assert not children(process.pid)
        item = [
            "busctl", "--user", "call", f"org.kde.StatusNotifierItem-{process.pid}-1",
            "/StatusNotifierItem", "org.kde.StatusNotifierItem",
        ]
        # Secondary activation stops macros. Scrolling has no Crosspoint
        # action. Neither interaction may wake the editor.
        subprocess.run([*item, "SecondaryActivate", "ii", "0", "0"], check=True, timeout=5)
        subprocess.run([*item, "Scroll", "is", "120", "vertical"], check=True, timeout=5)
        assert not children(process.pid)
        menu = [
            "busctl", "--user", "call", f"org.kde.StatusNotifierItem-{process.pid}-1",
            "/TrayMenu", "com.canonical.dbusmenu",
        ]
        layout = subprocess.check_output([*menu, "GetLayout", "iias", "0", "1", "0"], timeout=5)
        assert all(label in layout for label in (b"Show Crosspoint", b"Profiles", b"Settings", b"Quit"))
        assert not children(process.pid)
        click = [*menu, "Event", "isvu"]
        subprocess.run([*click, "4", "clicked", "i", "0", "0"], check=True, timeout=5)
        editor = editor_pid(process.pid)
        assert b"--profiles" in Path(f"/proc/{editor}/cmdline").read_bytes().split(b"\x00")
        subprocess.run([*item, "Activate", "ii", "0", "0"], check=True, timeout=5)
        for action in ("1", "3"):
            subprocess.run([*click, action, "clicked", "i", "0", "0"], check=True, timeout=5)
            assert editor_pid(process.pid) == editor
        for mode in ([], ["--profiles"], ["--settings"], ["--tray"]):
            subprocess.run([binary, *mode], check=True, timeout=5)
            assert editor_pid(process.pid) == editor
        assert process.poll() is None
        assert "libQt6Gui" not in maps.read_text()
        # A live editor can coexist with previews, but its undo history
        # must never overwrite a newer batch from another process.
        for _ in range(100):
            if (Path(tmp) / "crosspoint-editor.lock").exists():
                break
            time.sleep(.04)
        assert (Path(tmp) / "crosspoint-editor.lock").exists()
        batch = ["--device", "0" * 24, "--changes",
                 '[{"profile":"Desktop","field":"typing","op":"set","value":"echo"}]']
        def preview():
            return json.loads(subprocess.check_output([binary, "--cli", "preview_changes", *batch], timeout=5))

        save = [binary, "--cli", "apply_changes", *batch, "--revision", preview()["revision"]]
        busy = subprocess.run(save, capture_output=True, timeout=5)
        assert busy.returncode and b"Close the editor" in busy.stderr
        binding = ["--device", "0" * 24, "--panel", "assignments", "--changes",
                   '[{"profile":"Desktop","field":"assign:F8","op":"set","value":"media:play"}]']

        def bind_key():
            plan = json.loads(subprocess.check_output([binary, "--cli", "preview_bindings", *binding], timeout=5))
            assert not plan["impact"][0]["savedAccess"]
            return [binary, "--cli", "apply_bindings", *binding, "--revision", plan["revision"]]

        busy = subprocess.run(bind_key(), capture_output=True, timeout=5)
        assert busy.returncode and b"Close the editor" in busy.stderr
        plan = ["--device", "0" * 24, "--settings", '{"idle":1}']
        revision = json.loads(subprocess.check_output([binary, "--cli", "preview_power", *plan], timeout=5))["revision"]
        busy = subprocess.run([binary, "--cli", "apply_power", *plan, "--revision", revision],
                              capture_output=True, timeout=5)
        assert busy.returncode and b"Close the editor" in busy.stderr
        route = ["--changes", '[{"op":"pin","profile":"Desktop"}]']
        def pin_desktop():
            rev = json.loads(subprocess.check_output([binary, "--cli", "preview_routing", *route], timeout=5))
            return [binary, "--cli", "apply_routing", *route, "--revision", rev["revision"]]

        busy = subprocess.run(pin_desktop(), capture_output=True, timeout=5)
        assert busy.returncode and b"Close the editor" in busy.stderr
        create = ["--op", "create", "--name", "Practice", "--ids", '["123"]']

        def create_profile():
            plan = json.loads(subprocess.check_output([binary, "--cli", "preview_profile", *create], timeout=5))
            return [binary, "--cli", "apply_profile", *create, "--revision", plan["revision"]]

        busy = subprocess.run(create_profile(), capture_output=True, timeout=5)
        assert busy.returncode and b"Close the editor" in busy.stderr

        def save_backup():
            args = ["--op", "create", "--profile", "Desktop"]
            plan = json.loads(subprocess.check_output([binary, "--cli", "preview_backup", *args], timeout=5))
            return [binary, "--cli", "apply_backup", *args, "--revision", plan["revision"]]

        busy = subprocess.run(save_backup(), capture_output=True, timeout=5)
        assert busy.returncode and b"Close the editor" in busy.stderr
        assert not (index.parent / "backups").exists()
        assert editor_pid(process.pid) == editor
        subprocess.run(
            [*click, "2", "clicked", "i", "0", "0"],
            check=True,
            timeout=5,
        )
        assert process.wait(timeout=6) == 0
        assert not Path(f"/proc/{editor}").exists()

        # Quit released the name. A new login loses its bus while waiting
        # for the panel and must never open a fallback editor on logout.
        with login() as pending:
            subprocess.run([binary, "--tray"], check=True, timeout=5)
            save[-1] = preview()["revision"]
            assert json.loads(subprocess.check_output(save, timeout=5))["saved"]
            assert not preview()["writes"]
            archive = json.loads(subprocess.check_output(save_backup(), timeout=5))
            assert archive["saved"] and (index.parent / "backups" / (archive["backup"] + ".json")).is_file()
            assert status("keyboard_status") == {"owner": "running", "lighting": "off", "listening": False}
            undo = json.loads(subprocess.check_output(pin_desktop(), timeout=5))["undo"]
            assert json.loads(subprocess.check_output(
                [binary, "--cli", "apply_routing", "--changes", json.dumps(undo["changes"]),
                 "--revision", undo["revision"]], timeout=5))["saved"]
            undo = json.loads(subprocess.check_output(create_profile(), timeout=5))["undo"]
            assert json.loads(index.read_text())["games"] == {"Practice": "123"}
            # A valid digest without an authorized writer cannot make the
            # owner accept a match handoff. Neither path opens the editor.
            digest = hashlib.sha256(index.read_bytes()).hexdigest()
            denied = subprocess.check_output([
                "busctl", "--user", "call", "org.reliquary.Crosspoint", "/Crosspoint",
                "org.reliquary.Crosspoint", "MatchesSaved", "ss", "Practice", digest,
            ], timeout=5)
            assert denied.strip() == b"b false"
            assert subprocess.run([binary, "--session-matches"], text=True, timeout=5,
                                  input=json.dumps(dict(profile="Practice", revision=digest))).returncode == 1

            def profile_command(tool, **options):
                args = [binary, "--cli", tool]
                for key, value in options.items():
                    args.extend(("--" + key, json.dumps(value) if isinstance(value, list) else value))
                return json.loads(subprocess.check_output(args, timeout=5))

            for request in (dict(ids=["456", "org.example.desktop"]), dict(state="paused"), dict(ids=[])):
                plan = profile_command("preview_matches", profile="Practice", **request)
                applied = profile_command("apply_matches", profile="Practice", revision=plan["revision"], **request)
                assert applied["saved"] and applied["owner"] == "running", applied
                reversed_match = profile_command("apply_matches", **applied["undo"])
                assert reversed_match["saved"] and reversed_match["owner"] == "running", reversed_match
                assert hashlib.sha256(index.read_bytes()).hexdigest() == digest
            assert status("keyboard_status") == {"owner": "running", "lighting": "off", "listening": False}
            assert json.loads(subprocess.check_output(
                [binary, "--cli", "apply_profile", "--op", undo["op"], "--name", undo["name"],
                 "--revision", undo["revision"]], timeout=5))["saved"]
            assert json.loads(index.read_text())["games"] == {}
            # This is a saved assignment on an absent keyboard. No live
            # grant, editor, portal or virtual input device is needed.
            binding_undo = json.loads(subprocess.check_output(bind_key(), timeout=5))["undo"]
            assert not json.loads(index.read_text()).get("assignments")
            assert profile_command("apply_bindings", **binding_undo)["saved"]
            assert status("keyboard_status") == {"owner": "running", "lighting": "off", "listening": False}
            assert not children(pending.pid)
            bus.terminate()
            assert pending.wait(timeout=4) == 0

    editor_handoff(tmp)
