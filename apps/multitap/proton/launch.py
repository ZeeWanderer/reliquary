#!/usr/bin/python3 -I
"""Use the selected Proton and its own Steam bridge for this launch only."""
from hashlib import sha256
import os
from pathlib import Path
import shutil
from struct import Struct, error as StructError, unpack_from
import sys
from tempfile import NamedTemporaryFile


GAME = "3884860"
ADAPTER_DIGEST = "@adapter_digest@"
WINE = Path("files/lib/wine")
UNIX = WINE / "x86_64-unix"
BRIDGE = UNIX / "lsteamclient.so"
NATIVE = b"__wine_unix_call_funcs"
WOW = b"__wine_unix_call_wow64_funcs"
# Order is shared with the SteamInput006 parameter layouts in wine.cppm.
METHODS = tuple(b"ISteamInput_SteamInput006_Get" + name for name in (
    b"ConnectedControllers", b"DigitalActionData", b"AnalogActionData",
    b"RemotePlaySessionID", b"DigitalActionHandle", b"AnalogActionHandle"))
# Only the six short, self-contained Unix call implementations are pinned.
# Length-prefixed bodies cover argument packing and return conventions. A
# rebuild elsewhere, a new loader or a reordered table needs no new profile.
PROFILES = {
    "3338129d52c4c58702ea29e4c0dbb2c987f94b6381f7837f8a9eafe0bb7f5cae": "input006-v1",
    "c4d2ab4d2f6e681fc17c0b729be1a79f3a11c0fd1af5b3abfba7841b39168c36": "input006-v1",
}


def require(condition):
    if not condition:
        raise ValueError("Unsupported Proton Steam Input layout")


def inspect(data):
    """Read ELF64 metadata without loading Proton code into the Steam launcher."""
    require(data[:7] == b"\x7fELF\x02\x01\x01" and unpack_from("<HH", data, 16) == (3, 62))
    offset, = unpack_from("<Q", data, 40)
    stride, count = unpack_from("<HH", data, 58)
    section = Struct("<IIQQQQIIQQ")
    require(stride == section.size and 0 < count <= 4096)
    sections = [section.unpack_from(data, offset + stride * i) for i in range(count)]

    def contents(s):
        start, length = s[4:6]
        require(start + length <= len(data))
        return memoryview(data)[start:start + length]

    symbol = Struct("<IBBHQQ")
    relocation = Struct("<QQq")
    tables, calls = {}, {}
    for s in sections:
        if s[1] not in (2, 11):  # SHT_SYMTAB, SHT_DYNSYM
            continue
        require(s[9] == symbol.size)
        strings = bytes(contents(sections[s[6]]))
        for name, info, _, index, address, size in symbol.iter_unpack(contents(s)):
            if not index:
                continue
            if s[1] == 11:
                key = strings[name:name + 32].split(b"\0", 1)[0]
                if key in (NATIVE, WOW):
                    require(key not in tables and info & 15 == 1 and 0 < size <= 8192 * 8 and not size % 8)
                    tables[key] = address, size
            elif strings.startswith(b"ISteamInput_SteamInput006_Get", name):
                key = strings[name:name + 96].split(b"\0", 1)[0]
                if key in METHODS:
                    code = sections[index]
                    pos = address - code[3]
                    require(key not in calls and info & 15 == 2 and code[2] & 4 and
                            0 < size < 256 and 0 <= pos <= code[5] - size)
                    calls[key] = address, bytes(contents(code)[pos:pos + size])

    base, size = tables[NATIVE]
    require(tables[WOW][1] == size)
    digest = sha256()
    for name in METHODS:
        body = calls[name][1]
        digest.update(bytes([len(body)]) + body)
    profile = PROFILES[digest.hexdigest()]
    # Resolve each unique method from this build's actual native relocations.
    slots, occupied = {}, set()
    for s in sections:
        if s[1] != 4 or not s[2] & 2:  # allocated SHT_RELA
            continue
        require(s[9] == relocation.size)
        for dest, kind, target in relocation.iter_unpack(contents(s)):
            if base <= dest < base + size:
                require(kind == 8 and not (dest - base) % 8)  # R_X86_64_RELATIVE
                require(dest not in occupied)
                occupied.add(dest)
                slots[target] = (dest - base) // 8 if target not in slots else None
    methods = [calls[name][0] for name in METHODS]
    require(len(set(methods)) == len(methods) and all(slots.get(addr) is not None for addr in methods))
    return profile, size // 8, [(slots[addr], addr) for addr in methods]


def layout(root):
    try:
        require((root / UNIX / "ntdll.so").is_file())
        require((root / WINE / "x86_64-windows/lsteamclient.dll").is_file())
        return inspect((root / BRIDGE).read_bytes())
    except (OSError, ValueError, KeyError, IndexError, StructError):
        return None


def report(issue):
    # A game can start before Multitap does. The helper accepts a warning
    # only while this particular launcher process (including exec) is alive.
    runtime = os.getenv("XDG_RUNTIME_DIR")
    if issue:
        print(f"Multitap: controller sharing skipped ({issue}). Launching normally.", file=sys.stderr)
    if not runtime:
        return
    path = Path(runtime) / ("multitap-pad-" + GAME)
    try:
        if not issue:
            path.unlink(missing_ok=True)
            return
        start = Path("/proc/self/stat").read_bytes().rsplit(b") ", 1)[1].split()[19]
        with NamedTemporaryFile(dir=runtime, delete=False) as marker:
            marker.write(b"%d %s %s" % (os.getpid(), start, issue.encode()))
        os.replace(marker.name, path)
    except (OSError, IndexError):
        pass  # Diagnostics never prevent a launch.


def paired(adapter):
    try:
        return sha256(adapter.read_bytes()).hexdigest() == ADAPTER_DIGEST
    except OSError:
        return False


def command(argv, app, adapter):
    if app != GAME:
        return argv
    roots = [Path(arg).parent for arg, verb in zip(argv, argv[1:])
             if arg.startswith("/") and arg.endswith("/proton") and verb in ("run", "waitforexitandrun", "runinprefix")]
    detected = layout(roots[0]) if len(roots) == 1 else None
    bwrap = shutil.which("bwrap")
    if not detected or not bwrap or not paired(adapter):
        report("Proton" if not detected else "Bubblewrap" if not bwrap else "Adapter")
        return argv

    profile, count, methods = detected
    plan = " ".join([profile, str(count)] + [f"{slot} {addr}" for slot, addr in methods])
    original = str(roots[0] / BRIDGE)
    report(None)
    # Bubblewrap resolves both sources in the parent namespace. Exchange
    # the two paths for this process tree, keeping both files read-only.
    return [bwrap, "--bind", "/", "/", "--dev-bind", "/dev", "/dev",
            "--ro-bind", original, str(adapter), "--ro-bind", str(adapter), original,
            "--setenv", "MULTITAP_PAD_STOCK", str(adapter),
            "--setenv", "MULTITAP_PAD_LAYOUT", plan, "--", *argv]


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit("Use this launcher followed by %command% in Steam launch options.")
    launcher = Path(__file__).resolve()
    adapter = launcher.with_name("lsteamclientd.so" if launcher.name == "launchd" else BRIDGE.name)
    args = command(sys.argv[1:], os.getenv("SteamAppId"), adapter)
    # Never replay a command if the wrapped game exits with an error.
    os.execvp(args[0], args)
