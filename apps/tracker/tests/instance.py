"""Run under dbus-run-session. Only temporary catalogue roots are opened."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

binary = Path(sys.argv[1]).resolve()


def wait_for_catalogue(process, root):
    for _ in range(500):
        if (root/".git"/"HEAD").exists():
            assert (root/"tracker.json").exists()
            return
        assert process.poll() is None
        time.sleep(.01)
    raise AssertionError(f"Waiting for Git initialization at {root}")


with tempfile.TemporaryDirectory() as tmp:
    base = Path(tmp)
    env = dict(os.environ, XDG_CONFIG_HOME=tmp, XDG_STATE_HOME=tmp, QT_QPA_PLATFORM="offscreen",
               QT_QUICK_BACKEND="software", WAYLAND_DISPLAY="tracker-test-" + base.name)
    first, second = base/"first", base/"second"
    for run in range(2):
        primary = subprocess.Popen([binary, "--root", first], env=env)
        try:
            wait_for_catalogue(primary, first)
            assert Path(f"/proc/{primary.pid}/exe").samefile(binary)
            subprocess.run([binary], env=env, check=True, timeout=8)
            subprocess.run([binary, "--root", second], env=env, check=True, timeout=8)
            wait_for_catalogue(primary, second)
            subprocess.run([binary, "--check", "--root", first], env={**env, "QT_QPA_PLATFORM":"unavailable"}, check=True, timeout=8)
            assert primary.poll() is None
        finally:
            primary.terminate()
            primary.wait(timeout=5)
        first, second = base/"restart", base/"next"
print("Activation, explicit root forwarding, headless validation and restart passed")
