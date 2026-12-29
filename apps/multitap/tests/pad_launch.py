"""Launch option contract, plus optional integration with installed Proton builds."""
from hashlib import sha256
import json
import os
from pathlib import Path
from struct import pack, pack_into
import subprocess
import sys
from tempfile import TemporaryDirectory
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "proton"))
import launch

GAME = "847321"


def fixture(split=False):
    # Synthetic ELF with unrelated calls between the required methods.
    data = bytearray(4096)
    data[:7] = b"\x7fELF\x02\x01\x01"
    pack_into("<HH", data, 16, 3, 62)
    pack_into("<Q", data, 40, 64)
    pack_into("<HH", data, 58, 64, 6)

    def section(i, kind, offset, size, stride=0, flags=0):
        pack_into("<IIQQQQIIQQ", data, 64 + 64*i, 0, kind, flags, offset, offset, size, 1, 0, 1, stride)

    names = b"\0".join((*launch.METHODS, launch.NATIVE, launch.WOW)) + b"\0"
    section(1, 3, 512, len(names))
    data[512:512 + len(names)] = names
    section(2, 2, 1024, len(launch.METHODS)*24, 24)
    section(3, 11, 1280, (1 if split else 2)*24, 24)
    section(4, 1, 1536, 256, flags=6)
    section(5, 4, 2048, len(launch.METHODS)*24, 24, flags=2)
    for i, name in enumerate((launch.NATIVE, launch.WOW)):
        pack_into("<IBBHQQ", data, 1280+24*i, names.index(name), 17, 0, 4, 3000+i*128, 16*8)
    digest = sha256()
    for i, name in enumerate(launch.METHODS):
        address = 1536 + i
        pack_into("<IBBHQQ", data, 1024+24*i, names.index(name), 2, 0, 4, address, 1)
        pack_into("<QQq", data, 2048+24*i, 3000+16*i, 8, address)
        data[address] = i
        digest.update(bytes([1, i]))
    return data, digest.hexdigest()


def isolated():
    with TemporaryDirectory() as tmp, patch.dict(os.environ, XDG_RUNTIME_DIR=""):
        directory = Path(tmp)
        os.environ["XDG_RUNTIME_DIR"] = tmp
        base = directory / "Proton - Selected"
        adapter = directory / "lsteamclient.so"
        adapter.write_bytes(b"alternate")
        bridge = base / launch.BRIDGE
        bridge.parent.mkdir(parents=True)
        (base / "proton").touch()
        (bridge.parent / "ntdll.so").touch()
        caller = base / launch.WINE / "x86_64-windows/lsteamclient.dll"
        caller.parent.mkdir()
        caller.touch()
        data, digest = fixture()
        bridge.write_bytes(data)
        marker = directory / ("multitap-pad-" + GAME)
        original = ["/runtime/_v2-entry-point", "--verb=waitforexitandrun", "--",
                    str(base / "proton"), "waitforexitandrun", "game with spaces.exe", "", "$literal"]

        def plan(argv=original, game=GAME):
            return launch.command(argv, game, adapter)

        for invalid in ("0", "", "042", "42/../", "16777216", "1.2", None):
            assert plan(game=invalid) == original and not marker.exists()
        with (patch.object(launch, "ADAPTER_DIGEST", sha256(adapter.read_bytes()).hexdigest()),
              patch.object(launch.shutil, "which", return_value="/bin/bwrap"),
              patch.object(launch.subprocess, "run", return_value=subprocess.CompletedProcess([], 0)) as probe,
              patch.object(launch, "PROFILES", {digest})):
            with patch.object(launch, "PROFILES", set()):
                assert plan() == original and marker.read_bytes().endswith(b" Proton")
                probe.assert_not_called()
            wrapped = plan()
            assert probe.call_args.args[0] == wrapped[:wrapped.index("--setenv")] + ["--", "/usr/bin/true"]
            assert marker.read_bytes().endswith(b" Ready") and wrapped[wrapped.index("--") + 1:] == original
            assert b"Selected" not in marker.read_bytes()
            assert plan(game="42") == wrapped
            assert (directory / "multitap-pad-42").read_bytes().endswith(b" Ready")
            launch.report("Ready", [directory / "Proton - Experimental"], GAME)
            assert marker.read_bytes().endswith(b" Ready Experimental")
            bind = wrapped.index("--ro-bind")
            assert wrapped[bind:bind + 6] == ["--ro-bind", str(bridge), str(adapter),
                                            "--ro-bind", str(adapter), str(bridge)]
            assert wrapped[wrapped.index("MULTITAP_PAD_LAYOUT")+1].startswith("input006-v2 16 0 1536 2 1537 ")
            assert plan(original + original) == original + original
            assert plan(["/native/game"]) == ["/native/game"]
            assert marker.read_bytes().endswith(b" Command")
            with patch.object(launch.subprocess, "run", return_value=subprocess.CompletedProcess([], 1)):
                assert plan() == original and marker.read_bytes().endswith(b" Namespace")
            with patch.object(launch.subprocess, "run", side_effect=subprocess.TimeoutExpired("bwrap", 4)):
                assert plan() == original and marker.read_bytes().endswith(b" Namespace")
            with patch.object(launch.shutil, "which", return_value=None):
                assert plan() == original and marker.read_bytes().endswith(b" Bubblewrap")
            for pos in (0, 16, 58, 1280, 1536, 2048, 2056, 2064):
                changed = data.copy()
                changed[pos] ^= 1
                bridge.write_bytes(changed)
                assert plan() == original, pos
            bridge.write_bytes(data[:1100])
            assert plan() == original
            huge = data.copy()
            pack_into("<Q", huge, 40, (1 << 64) - 1)
            bridge.write_bytes(huge)
            assert plan() == original and marker.read_bytes().endswith(b" Proton")
            pack_into("<Q", data, 2048, 3000+8)
            bridge.write_bytes(data)
            moved = plan()
            assert "16 1 1536" in moved[moved.index("MULTITAP_PAD_LAYOUT")+1]
            caller.unlink()
            assert plan() == original and marker.read_bytes().endswith(b" Package")
            caller.touch()

            # Native-only tables are safe only in a complete split installation.
            split, _ = fixture(split=True)
            bridge.write_bytes(split)
            assert plan() == original and marker.read_bytes().endswith(b" Proton")
            native = base / launch.SPLIT_BRIDGE
            native.parent.mkdir(parents=True)
            (native.parent / "ntdll.so").touch()
            dll = base / launch.SPLIT_WINE / "x86_64-windows/lsteamclient.dll"
            dll.parent.mkdir()
            dll.touch()
            native.write_bytes(split)
            assert plan() == original and marker.read_bytes().endswith(b" Package")
            bridge.unlink()
            assert plan() == original and marker.read_bytes().endswith(b" Package")
            i386 = base / launch.I386_BRIDGE
            i386.parent.mkdir()
            i386.write_bytes(split)
            assert plan() == original and marker.read_bytes().endswith(b" Package")
            i386.write_bytes(b"\x7fELF\x01\x01\x01" + bytes(9) + pack("<HH", 3, 3))
            older = plan()
            assert older[older.index("MULTITAP_PAD_LAYOUT")+1].startswith("input006-split-v2 ")
            assert older.count(str(native)) == 2 and str(i386) not in older
            assert launch.label(Path("GE-Proton9-27")) == "GE"
            assert launch.label(Path("Proton-CachyOS Latest")) == "CachyOS"
            assert launch.label(Path("Proton 9.0 (Beta)")) == "9.0"
            adapter.write_bytes(b"another release")
            assert plan() == original and marker.read_bytes().endswith(b" Adapter")
            adapter.unlink()
            assert plan() == original and marker.read_bytes().endswith(b" Adapter")

        # Run a fallback through exec, including an empty and a shell-looking
        # argument. The fake game returns a distinctive status exactly once.
        game = directory / "fake game"
        game.write_text('#!/bin/sh\nprintf "%s\\0" "$@" >> "$0.args"\nexit 37\n')
        game.chmod(0o700)
        run = subprocess.run([sys.executable, "-I", launch.__file__, game, *original[1:]],
                             env=dict(os.environ, SteamAppId=GAME, PATH=tmp), capture_output=True, timeout=5)
        assert run.returncode == 37 and b"Bubblewrap" in run.stderr
        assert (directory / "fake game.args").read_bytes() == b"".join(os.fsencode(arg)+b"\0" for arg in original[1:])


def installed(build, proton):
    # No Steam client, prefix or game needed. Keep the real controller
    # socket out of reach even if Multitap is open on the desktop.
    with TemporaryDirectory() as tmp:
        relative = launch.package(proton)
        stock = proton / relative
        env = dict(os.environ, SteamAppId=GAME, XDG_RUNTIME_DIR=tmp,
                   LD_LIBRARY_PATH=str(stock.parent))
        check = subprocess.run([build / "multitap", "launcher", "check", proton],
                               capture_output=True, env=dict(os.environ, XDG_RUNTIME_DIR=tmp), timeout=15)
        result = json.loads(check.stdout)
        assert check.returncode == 0 and result["ok"], result
        assert result["layout"] == ("split" if relative == launch.SPLIT_BRIDGE else "unified")
        assert not list(Path(tmp).glob("multitap-pad-*"))
        print(proton.name, result["layout"], flush=True)
        files = [stock] + ([proton / launch.I386_BRIDGE] if relative == launch.SPLIT_BRIDGE else [])
        before = [sha256(p.read_bytes()).digest() for p in files]
        subprocess.run(["unshare", "--user", "--map-root-user", "--net",
                        build / "multitap-pad/launch", build / "test-multitap-pads",
                        stock, proton / "proton", "waitforexitandrun"], env=env, check=True, timeout=15)
        assert (Path(tmp) / ("multitap-pad-" + GAME)).read_bytes().split()[2] == b"Ready"
        assert [sha256(p.read_bytes()).digest() for p in files] == before


if __name__ == "__main__":
    isolated()
    for path in sys.argv[2:]:
        installed(Path(sys.argv[1]).resolve(), Path(path).resolve())
