"""Start inside shared/tests/wayland-session with the directory of Release executables."""
from contextlib import contextmanager
import os
from pathlib import Path
import runpy
import subprocess
import sys
import time

from stdio import discover, fixtures, read, rpc, session


def kwin(name, source):
    script = Path.home() / (name+".js")
    script.write_text(source)

    def invoke(*args):
        return subprocess.check_output(["busctl", "--user", "call", "org.kde.KWin", *args], text=True)

    key = invoke("/Scripting", "org.kde.kwin.Scripting", "loadScript", "ss", str(script), name).split()[1]
    invoke("/Scripting/Script"+key, "org.kde.kwin.Script", "run")


@contextmanager
def connection(app, catalogue, forward):
    command = [binaries / (app if forward else app+"-mcp")]
    if forward:
        command.append("--mcp")
    if catalogue:
        command.extend(["--read-only", catalogue])
    else:
        command.append("--allow-edits")
    with session(command, home/".config") as p:
        if catalogue:
            discover(p, app, read_only=True)
            read(p, app)
        else:
            rpc(p, "initialize", protocolVersion="2025-11-25")["result"]
            rpc(p, "notifications/initialized")
        assert Path(f"/proc/{p.pid}/exe").resolve().name == app+"-mcp"
        yield p


def desktop(app, catalogue):
    gui = [binaries / app, *(["--root"] if app=="tracker" else []), catalogue]
    kwin("listen"+app, """workspace.windowAdded.connect(function(w) {
        if (w.normalWindow && w.resourceClass==="APP") console.warn("probe-visible-APP");
    });""".replace("APP", app))
    with connection(app, catalogue, False) as first:
        with subprocess.Popen(gui) as window:
            try:
                for _ in range(300):
                    assert window.poll() is None
                    if "probe-visible-"+app in log.read_text(errors="replace"):
                        break
                    time.sleep(.05)
                else:
                    raise AssertionError("Window did not appear")
                with connection(app, catalogue, True) as second:
                    assert first.pid!=second.pid
                    read(first, app)
                assert window.poll() is None
                kwin("close"+app, """workspace.windowList().forEach(function(w) {
                    if (w.normalWindow && w.resourceClass==="APP") w.closeWindow();
                });""".replace("APP", app))
                assert window.wait(timeout=12)==0
            finally:
                if window.poll() is None:
                    window.terminate()
        read(first, app)


def crosspoint():
    profiles = runpy.run_path(str(root/"apps/crosspoint/tests/inspection.py"))
    profiles["fixture"](home/".config/crosspoint")
    lock = Path(os.environ["XDG_RUNTIME_DIR"])/"crosspoint-editor.lock"
    args = dict(device=profiles["device"],changes=[profiles["change"]("Desktop","k:D","#AA55CC")],output="json")
    with connection("crosspoint",None,False) as first:
        lock.write_text(f"{os.getpid()}\n{Path('/proc/self/exe').resolve().name}\n")
        try:
            with connection("crosspoint",None,True) as second:
                preview = rpc(first,"tools/call", name="preview_changes",arguments=args)["result"]
                apply = dict(args,revision=preview["structuredContent"]["revision"])
                result = rpc(second,"tools/call",name="apply_changes",arguments=apply)["result"]
                assert result["isError"] and "editor" in result["content"][0]["text"].lower()
        finally:
            lock.unlink()
        result = rpc(first,"tools/call",name="apply_changes",arguments=apply)["result"]
        assert result["structuredContent"]["saved"]


if __name__=="__main__":
    root = Path(__file__).resolve().parents[1]
    home = Path.home()
    log = home/"kwin.log"
    if home.parent!=root/"build" or not home.name.startswith("wayland-") or not log.is_file():
        raise SystemExit("Use the private wayland-session harness")
    os.environ["XDG_CONFIG_HOME"]=str(home/".config")
    binaries = Path(sys.argv[1]).resolve()
    books, cards = fixtures(home,10)
    desktop("library", books)
    desktop("tracker", cards)
    crosspoint()
