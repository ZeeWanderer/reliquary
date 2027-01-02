"""Run the portal fixture on a private bus and a synthetic PipeWire video graph."""

from contextlib import ExitStack
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from xml.sax.saxutils import escape

from playback import eventually, kill


def test(root, binary):
    graph = root / "graph"
    graph.mkdir(mode=0o700)
    address = "unix:path=" + str(root / "bus")
    # No service directories. Losing our mock must never activate a desktop portal.
    config = root / "bus.conf"
    config.write_text(f"""<busconfig>
  <type>session</type><auth>EXTERNAL</auth><listen>{escape(address)}</listen>
  <policy context="default">
    <allow user="*"/><allow own="*"/>
    <allow send_destination="*"/><allow receive_sender="*"/>
  </policy>
</busconfig>""")
    env = {key: os.environ[key] for key in ("PATH", "LD_LIBRARY_PATH") if key in os.environ}
    env.update(HOME=str(root), XDG_RUNTIME_DIR=str(root), TMPDIR=str(root),
               PIPEWIRE_RUNTIME_DIR=str(graph), PIPEWIRE_REMOTE="pipewire-0",
               DBUS_SESSION_BUS_ADDRESS=address, DBUS_SYSTEM_BUS_ADDRESS=address,
               PULSE_SERVER="unix:" + str(root / "pulse/native"), GIO_USE_VFS="local",
               GST_REGISTRY=str(root / "gst.registry"), CROSSPOINT_PRIVATE_SCREENCAST=str(root))
    with ExitStack() as stack:
        def start(*args):
            proc = subprocess.Popen(args, cwd=root, env=env)
            stack.callback(kill, proc)
            return proc

        bus = start("dbus-daemon", "--nofork", "--config-file=" + str(config))
        eventually(lambda: (root / "bus").is_socket())
        for plugin in ("videotestsrc", "pipewiresink", "pipewiresrc", "videoconvertscale", "videorate", "pngenc", "fdsink"):
            if subprocess.run(["gst-inspect-1.0", plugin], env=env, cwd=root, timeout=6,
                              stdout=subprocess.DEVNULL).returncode:
                return 77
        server = start("pipewire")
        eventually(lambda: (graph / "pipewire-0").is_socket())
        policy = start("wireplumber", "-p", "policy")
        source = start("gst-launch-1.0", "-q", "videotestsrc", "pattern=red", "is-live=true",
                       "!", "video/x-raw,width=960,height=720,format=BGRx,framerate=30/1",
                       "!", "pipewiresink", "mode=provide",
                       "stream-properties=props,node.name=crosspoint_fixture,media.class=Video/Source")

        def find_source():
            dump = subprocess.check_output(["pw-dump"], env=env, cwd=root, timeout=3)
            for node in json.loads(dump):
                props = node.get("info", {}).get("props", {})
                if props.get("node.name") == "crosspoint_fixture":
                    return node["id"], props["object.serial"]

        node, serial = eventually(find_source, timeout=6)
        if any(proc.poll() is not None for proc in (bus, server, policy, source)):
            raise RuntimeError("Private screencast fixture exited prematurely")
        # The client cannot find the graph by opening its default socket.
        # Only the connected descriptor passed by the fake portal reaches it.
        env.update(PIPEWIRE_RUNTIME_DIR=str(root), CROSSPOINT_TEST_NODE=str(node),
                   CROSSPOINT_TEST_SERIAL=str(serial))
        return subprocess.run([binary], env=env, cwd=root, timeout=35).returncode


if __name__ == "__main__":
    if not all(shutil.which(tool) for tool in ("dbus-daemon", "pipewire", "wireplumber", "pw-dump",
                                                "gst-launch-1.0", "gst-inspect-1.0")):
        sys.exit(77)
    build = Path(__file__).resolve().parents[3] / "build"
    with tempfile.TemporaryDirectory(dir=build, prefix="sc-") as folder:
        if len(os.fsencode(folder)) > 80:
            sys.exit(77)
        sys.exit(test(Path(folder), Path(sys.argv[1]).resolve()))
