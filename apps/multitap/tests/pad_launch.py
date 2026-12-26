"""Launch option contract, plus optional integration with installed Proton builds."""
from hashlib import sha256
import os
from pathlib import Path
from struct import pack, pack_into
import subprocess
import sys
from tempfile import TemporaryDirectory
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "proton"))
import launch


def fixture():
    # Synthetic ELF with unrelated calls between the six Steam Input methods.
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
    section(2, 2, 1024, 6*24, 24)
    section(3, 11, 1280, 2*24, 24)
    section(4, 1, 1536, 256, flags=6)
    section(5, 4, 2048, 6*24, 24, flags=2)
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
        (bridge.parent / "ntdll.so").touch()
        caller = base / launch.WINE / "x86_64-windows/lsteamclient.dll"
        caller.parent.mkdir()
        caller.touch()
        data, digest = fixture()
        bridge.write_bytes(data)
        marker = directory / ("multitap-pad-" + launch.GAME)
        original = ["/runtime/_v2-entry-point", "--verb=waitforexitandrun", "--",
                    str(base / "proton"), "waitforexitandrun", "game with spaces.exe", "", "$literal"]

        def plan(argv=original, game=launch.GAME):
            return launch.command(argv, game, adapter)

        assert plan(game="42") == original and plan(game=None) == original and not marker.exists()
        assert plan() == original and marker.read_bytes().endswith(b" Proton")
        with (patch.dict(launch.PROFILES, {digest: "input006-v1"}),
              patch.object(launch, "ADAPTER_DIGEST", sha256(adapter.read_bytes()).hexdigest()),
              patch.object(launch.shutil, "which", return_value="/bin/bwrap")):
            wrapped = plan()
            assert not marker.exists() and wrapped[wrapped.index("--") + 1:] == original
            bind = wrapped.index("--ro-bind")
            assert wrapped[bind:bind + 6] == ["--ro-bind", str(bridge), str(adapter),
                                            "--ro-bind", str(adapter), str(bridge)]
            assert wrapped[wrapped.index("MULTITAP_PAD_LAYOUT")+1].startswith("input006-v1 16 0 1536 2 1537 ")
            assert plan(original + original) == original + original
            assert plan(["/native/game"]) == ["/native/game"]
            with patch.object(launch.shutil, "which", return_value=None):
                assert plan() == original and marker.read_bytes().endswith(b" Bubblewrap")
            for pos in (0, 16, 58, 1280, 1536, 2048, 2056, 2064):
                changed = data.copy()
                changed[pos] ^= 1
                bridge.write_bytes(changed)
                assert plan() == original, pos
            bridge.write_bytes(data[:1100])
            assert plan() == original
            pack_into("<Q", data, 2048, 3000+8)
            bridge.write_bytes(data)
            moved = plan()
            assert "16 1 1536" in moved[moved.index("MULTITAP_PAD_LAYOUT")+1]
            caller.unlink()
            assert plan() == original
            caller.touch()
            adapter.write_bytes(b"another release")
            assert plan() == original and marker.read_bytes().endswith(b" Adapter")
            adapter.unlink()
            assert plan() == original and marker.read_bytes().endswith(b" Adapter")


def installed(build, proton):
    # No Steam client, prefix or game needed. Keep the real controller
    # socket out of reach even if Multitap is open on the desktop.
    with TemporaryDirectory() as tmp:
        env = dict(os.environ, SteamAppId=launch.GAME, XDG_RUNTIME_DIR=tmp,
                   LD_LIBRARY_PATH=str(proton / launch.UNIX))
        stock = proton / launch.BRIDGE
        before = sha256(stock.read_bytes()).digest()
        subprocess.run(["unshare", "--user", "--map-root-user", "--net",
                        build / "multitap-pad/launch", build / "test-multitap-pads",
                        stock, proton / "proton", "waitforexitandrun"], env=env, check=True, timeout=15)
        assert sha256(stock.read_bytes()).digest() == before


if __name__ == "__main__":
    isolated()
    for path in sys.argv[2:]:
        installed(Path(sys.argv[1]).resolve(), Path(path).resolve())
