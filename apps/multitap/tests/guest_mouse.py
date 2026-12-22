"""Exercise the controller and nested server with a private executable path."""
import json
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

with TemporaryDirectory(prefix="multitap hosting ") as directory:
    root = Path(directory)
    (root / "screen.json").write_text(json.dumps({"screens": [
        {"name": "Plasma", "width": 2560, "height": 1440, "refreshRate": 165}
    ]}))

    def stub(name, code):
        path = root / name
        path.write_text("#!/bin/sh\nset -eu\n" + code)
        path.chmod(0o755)

    stub("bazzite-steam", """
        echo bazzite >> "$HOME/wrappers"
        exec steam "$@"
    """)
    stub("gamescope", """
        echo "$*" >> "$HOME/display"
        while test "$1" != --; do shift; done
        shift
        LIBEI_SOCKET=inside "$WLR_XWAYLAND" :42 -rootless "argument with spaces"
        export GAMESCOPE_WAYLAND_DISPLAY=socket GAMESCOPE_LIMITER_FILE=limiter
        export XDG_CURRENT_DESKTOP=gamescope ENABLE_GAMESCOPE_WSI=1
        exec "$@"
    """)
    stub("Xwayland", """
        test -z "${LIBEI_SOCKET+x}"
        test "$#" = 3
        test "$3" = "argument with spaces"
        echo "$1 $2" >> "$HOME/server"
    """)
    stub("steam", """
        test -z "${WLR_XWAYLAND+x}${GAMESCOPE_WAYLAND_DISPLAY+x}${GAMESCOPE_LIMITER_FILE+x}"
        test -z "${ENABLE_GAMESCOPE_WSI+x}${MULTITAP_XWAYLAND+x}"
        test "$XDG_CURRENT_DESKTOP" = KDE
        test "$LIBEI_SOCKET" = outside
        echo "$# $*" >> "$HOME/launches"
    """)
    stub("helper", """
        if test "${MULTITAP_XWAYLAND:-}" = 1; then exec "$WORKER" "$@"; fi
        echo attempt >> "$HOME/checks"
        /bin/cat "$HOME/session"
        if test -f "$HOME/online"; then
            while read -r request; do echo unexpected >> "$HOME/commands"; done
        fi
    """)

    for base in (root, root / "other library"):
        (base / "steamapps/common/Game").mkdir(parents=True)
    (root / "steamapps/libraryfolders.vdf").write_text(
        f'"libraryfolders" {{ "1" {{ "path" "{root}/other library" }} }}')
    for i, name in enumerate(("Dungeon Alchemist", "Sky Circuit", "Last Call BBS", "Moon Rally",
                              "Blue Summit", "Árcade Rush", "Missing", "Proton Experimental",
                              "Steam Linux Runtime 3.0", "Partial", "Bad ID", "Outside"), 1):
        folder = root if i % 2 else root / "other library"
        install = "Missing" if i == 7 else ".." if i == 12 else "Game"
        (folder / f"steamapps/appmanifest_{i}.acf").write_text(
            f'"AppState" {{ "appid" "{i if i != 11 else 444}" "name" "{name}" '
            f'"StateFlags" "{2 if i == 10 else 4}" "installdir" "{install}" "LastPlayed" "{100-i}" }}')

    env = dict(PATH=directory, HOME=directory, XDG_CONFIG_HOME=directory, WAYLAND_DISPLAY="wayland-test",
               XDG_CURRENT_DESKTOP="KDE", LIBEI_SOCKET="outside", WORKER=sys.argv[2],
               MULTITAP_FIXTURE=directory, QT_SCALE_FACTOR="1.25", QT_QUICK_BACKEND="software",
               QT_QPA_PLATFORM=f"offscreen:configfile={root}/screen.json",
               MULTITAP_FRAMES=os.environ.get("MULTITAP_FRAMES", ""))
    subprocess.run([sys.argv[1], "ordinary"], env=env, cwd=root, timeout=10, check=True)
    assert not (root/"wrappers").exists() and not (root/"launches").exists()
    subprocess.run([sys.argv[2], "--demo", "--check"], env={**env, "MULTITAP_XWAYLAND":"1"},
                   cwd=root, check=True, timeout=5)
    assert not (root/"server").exists()
    env["MULTITAP_EXPERIMENTAL_HOSTING"]="1"
    subprocess.run([sys.argv[1], "hosting"], env=env, cwd=root, timeout=25, check=True)
