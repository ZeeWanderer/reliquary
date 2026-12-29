#!/usr/bin/python3 -I
"""Use the selected Proton and its own Steam bridge for this launch only."""
from hashlib import sha256
import os
import re
from pathlib import Path
import shutil
import subprocess
from struct import Struct, error as StructError, unpack_from
import sys
from tempfile import NamedTemporaryFile


APP_LIMIT = 0xffffff
ADAPTER_DIGEST = "@adapter_digest@"
WINE = Path("files/lib/wine")
UNIX = WINE / "x86_64-unix"
BRIDGE = UNIX / "lsteamclient.so"
SPLIT_WINE = Path("files/lib64/wine")
SPLIT_BRIDGE = SPLIT_WINE / "x86_64-unix/lsteamclient.so"
I386_BRIDGE = WINE / "i386-unix/lsteamclient.so"
NATIVE = b"__wine_unix_call_funcs"
WOW = b"__wine_unix_call_wow64_funcs"
# Order is shared with the SteamInput006 parameter layouts in wine.cppm.
METHODS = tuple(b"ISteamInput_SteamInput006_Get" + name for name in (
    b"ConnectedControllers", b"DigitalActionData", b"AnalogActionData",
    b"RemotePlaySessionID"))
# Only the short, self-contained Unix call implementations are pinned.
# Length-prefixed bodies cover argument packing and return conventions. A
# rebuild elsewhere, a new loader or a reordered table needs no new profile.
PROFILES = {
    "0db5fa0de08a1cba65500b2b38e7a6662e290a97d1313046883b9d8c3c2b5080",
    "8a85a5d9b9a08b96ef94aa70891fc831ca4eca22b6ae18783b1748130d9ba762",
}

# Preserve the original six-method contract for the restricted trial.
TRIAL_METHODS = METHODS + (b"ISteamInput_SteamInput006_GetDigitalActionHandle",
                           b"ISteamInput_SteamInput006_GetAnalogActionHandle")
TRIAL_PROFILES = {
    "3338129d52c4c58702ea29e4c0dbb2c987f94b6381f7837f8a9eafe0bb7f5cae": "input006-v1",
    "c4d2ab4d2f6e681fc17c0b729be1a79f3a11c0fd1af5b3abfba7841b39168c36": "input006-v1",
}


def require(condition):
    if not condition:
        raise ValueError("Unsupported Proton Steam Input layout")


def inspect(data, verify=None, *, split=False):
    """Read ELF64 metadata without loading Proton code into the Steam launcher."""
    required = TRIAL_METHODS if verify else METHODS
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
                if key in required:
                    code = sections[index]
                    pos = address - code[3]
                    require(key not in calls and info & 15 == 2 and code[2] & 4 and
                            0 < size < 256 and 0 <= pos <= code[5] - size)
                    calls[key] = address, bytes(contents(code)[pos:pos + size])

    base, size = tables[NATIVE]
    if split:
        require(not verify and WOW not in tables)
    else:
        require(tables[WOW][1] == size)
    digest = sha256()
    for name in required:
        body = calls[name][1]
        digest.update(bytes([len(body)]) + body)
    if verify:
        profile = TRIAL_PROFILES[digest.hexdigest()]
        for name in required:
            verify(*calls[name])
    else:
        require(digest.hexdigest() in PROFILES)
        profile = "input006-split-v2" if split else "input006-v2"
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
    methods = [calls[name][0] for name in required]
    require(len(set(methods)) == len(methods) and all(slots.get(addr) is not None for addr in methods))
    return profile, size // 8, [(slots[addr], addr) for addr in methods]


def package(root):
    """Choose one coherent 64-bit Wine installation. Never mount over i386."""
    require((root / "proton").is_file())
    paths = [p for p in (BRIDGE, SPLIT_BRIDGE) if (root / p).is_file()]
    if len(paths) == 2 and (root / BRIDGE).samefile(root / SPLIT_BRIDGE):
        paths.pop()
    require(len(paths) == 1)
    relative, = paths
    wine = relative.parent.parent
    require((root / relative.parent / "ntdll.so").is_file())
    require((root / wine / "x86_64-windows/lsteamclient.dll").is_file())
    if relative == SPLIT_BRIDGE:
        require((root / I386_BRIDGE).is_file())
        with (root / I386_BRIDGE).open("rb") as handle:
            header = handle.read(20)
        require(header[:7] == b"\x7fELF\x01\x01\x01" and unpack_from("<HH", header, 16) == (3, 3))
    return relative


def layout(root, relative=BRIDGE):
    try:
        path = root / relative
        require(0 < path.stat().st_size <= 64 * 1024 * 1024)
        return inspect(path.read_bytes(), split=relative == SPLIT_BRIDGE)
    except (OSError, ValueError, KeyError, IndexError, StructError, OverflowError):
        return None


def label(root):
    # Only fixed families and version numbers can appear in diagnostics.
    official = re.fullmatch(r"Proton (?:- )?(Experimental|Hotfix|[0-9]{1,2}[.][0-9]{1,2})(?: \(Beta\))?", root.name)
    if official:
        return official[1]
    if re.fullmatch(r"GE-Proton[0-9]{1,2}-[0-9]{1,3}|Proton-GE Latest", root.name):
        return "GE"
    if re.fullmatch(r"Proton-CachyOS Latest(?:-x86_64_v[34])?", root.name):
        return "CachyOS"
    return ""


def report(status, roots, app):
    # A game can start before Multitap does. The helper accepts this status
    # only while this particular launcher process (including exec) is alive.
    runtime = os.getenv("XDG_RUNTIME_DIR")
    if status != "Ready":
        print(f"Multitap: controller sharing skipped ({status}). Launching normally.", file=sys.stderr)
    if not runtime:
        return
    path = Path(runtime) / ("multitap-pad-" + app)
    try:
        # Keep custom directory names and paths out of the report.
        family = label(roots[0]) if len(roots) == 1 else ""
        if family:
            status += " " + family
        start = Path("/proc/self/stat").read_bytes().rsplit(b") ", 1)[1].split()[19]
        with NamedTemporaryFile(dir=runtime, delete=False) as marker:
            marker.write(b"%d %s %s" % (os.getpid(), start, status.encode()))
        os.replace(marker.name, path)
    except (OSError, IndexError):
        pass  # Diagnostics never prevent a launch.


def paired(adapter):
    try:
        return adapter.is_file() and sha256(adapter.read_bytes()).hexdigest() == ADAPTER_DIGEST
    except OSError:
        return False


def preflight(root, adapter):
    """Run the same checks from the CLI and before dispatching a game."""
    bwrap = shutil.which("bwrap")
    if not bwrap:
        return "Bubblewrap", []
    if not paired(adapter):
        return "Adapter", []
    binds = [bwrap, "--bind", "/", "/", "--dev-bind", "/dev", "/dev"]
    if root is not None:
        try:
            relative = package(root)
        except (OSError, ValueError, StructError):
            return "Package", []
        detected = layout(root, relative)
        if not detected:
            return "Proton", []
        profile, count, methods = detected
        plan = " ".join([profile, str(count)] + [f"{slot} {addr}" for slot, addr in methods])
        original = str(root / relative)
        # Both sources are resolved in the parent namespace.
        binds += ["--ro-bind", original, str(adapter), "--ro-bind", str(adapter), original]

    # Executability alone does not mean user namespaces or the mounts are
    # available. Check before handing over Steam's one-shot command.
    try:
        check = subprocess.run([*binds, "--", "/usr/bin/true"], timeout=4,
                               stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL)
        if check.returncode:
            return "Namespace", []
    except (OSError, subprocess.TimeoutExpired):
        return "Namespace", []
    if root is None:
        return "Ready", []
    return "Ready", [*binds, "--setenv", "MULTITAP_PAD_STOCK", str(adapter),
                     "--setenv", "MULTITAP_PAD_LAYOUT", plan, "--"]


def command(argv, app, adapter):
    if not app or not re.fullmatch(r"[1-9][0-9]{0,7}", app) or int(app) > APP_LIMIT:
        return argv
    roots = [Path(arg).parent for arg, verb in zip(argv, argv[1:])
             if arg.startswith("/") and arg.endswith("/proton") and verb in ("run", "waitforexitandrun", "runinprefix")]
    if len(roots) != 1:
        report("Command", roots, app)
        return argv
    status, prefix = preflight(roots[0], adapter)
    report(status, roots, app)
    return [*prefix, *argv] if prefix else argv


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit("Use this launcher followed by %command% in Steam launch options.")
    launcher = Path(__file__).resolve()
    adapter = launcher.with_name("lsteamclientd.so" if launcher.name == "launchd" else BRIDGE.name)
    if sys.argv[1] == "--check" and len(sys.argv) in (2, 3):
        import json
        root = Path(sys.argv[2]).absolute() if len(sys.argv) == 3 else None
        status, prefix = preflight(root, adapter)
        result = {"ok": status == "Ready", "status": status}
        if root is not None:
            result["build"] = label(root)
        if prefix:
            plan = prefix[prefix.index("MULTITAP_PAD_LAYOUT") + 1]
            result["layout"] = "split" if plan.startswith("input006-split-") else "unified"
        print(json.dumps(result))
        raise SystemExit(0 if result["ok"] else 1)
    original = sys.argv[1:]
    args = command(original, os.getenv("SteamAppId"), adapter)
    if args is not original:
        try:
            os.execvp(args[0], args)
        except OSError:
            # exec itself failed. Bubblewrap and the game never started.
            report("Namespace", [], os.getenv("SteamAppId"))
    os.execvp(original[0], original)
