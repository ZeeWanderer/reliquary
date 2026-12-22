"""Review an x86-64 Linux client without loading or calling it.

Run with Python 3 and GNU binutils. Results are candidates for manual review.
This does not validate argument types, engine dispatch or callback layouts.
"""
from collections import Counter, defaultdict
import hashlib

from pathlib import Path
import re
import struct
import subprocess
import sys

API = "IClientRemoteClientManagerMap"
METHODS = {
    "group": ["GetLocalRemotePlayTogetherGroupID", "BCreateRemotePlayGroup", "GetAvailableRemotePlayTogetherGuestID"],
    "invite": ["BCreateRemotePlayInviteAndSession", "ShowRemotePlayTogetherUI"],
    "cancel": ["CancelRemotePlayInviteAndSession"],
    "controller": ["SetPerUserControllerInputEnabled"],
    "keyboard": ["SetPerUserKeyboardInputEnabled"],
    "mouse": ["SetPerUserMouseInputEnabled"],
    "sessions": ["GetStreamClientPlayer", "GetStreamingSessionForRemotePlayer"],
    "publish": ["UpdateRemotePlayTogetherGroup"],
    "desktop": ["SetStreamingDesktopToRemotePlayTogetherEnabled", "BStreamingDesktopToRemotePlayTogetherEnabled"],
    "stop": ["BIsStreamingSessionActive", "StopStreamingSession", "DisbandRemotePlayTogetherGroup"],
}
WATCH = set(sum(METHODS.values(), []))


def run(*args):
    return subprocess.check_output(args, text=True, encoding="utf-8", errors="replace")


def table(path):
    data = path.read_bytes()
    if data[:6] != b"\x7fELF\x02\x01" or struct.unpack_from("<H", data, 18)[0] != 62:
        raise ValueError("expected little-endian x86-64 ELF")
    sections = {}
    for name, addr, off, size in re.findall(
        r"^\s*\[\s*\d+\]\s+(\.\S+)\s+\w+\s+(\w+)\s+(\w+)\s+(\w+)", run("readelf","-SW",path), re.M):
        sections[name] = tuple(int(n, 16) for n in (addr, off, size))

    def inside(sec, a):
        start, _, size = sections[sec]
        return start <= a < start + size
    ro = {key for key in sections if key.startswith(".rodata")}
    def read_name(a):
        for key in ro:
            if inside(key, a):
                start, offset, size = sections[key]
                first = a - start + offset
                last = data.find(b"\0", first, min(first + 128, offset + size))
                return data[first:last].decode("ascii", errors="replace") if last != -1 else ""
        return ""
    _, start, size = sections[".rela.dyn"]
    refs = {addr:val for addr,kind,val in struct.iter_unpack("<QQq", data[start:start+size])
            if kind == 8 and inside(".data.rel.ro", addr)}
    rtti = str(len(API))+API
    types = {loc-8 for loc,name in refs.items() if read_name(name)==rtti}
    heads = [loc+8 for loc,t in refs.items() if t in types and inside(".text",refs.get(loc+8,0))]
    if len(types) != 1 or len(heads) != 1:
        raise ValueError(f"ambiguous or missing interface metadata ({len(types)} types, {len(heads)} tables)")
    funcs = []
    while inside(".text", refs.get(heads[0]+8*len(funcs),0)):
        funcs.append(refs[heads[0]+8*len(funcs)])
    return data, funcs, read_name


def references(path, funcs, read_name):
    selected = set(funcs)
    bounds = {}
    for start,end in re.findall(r" FDE .*?pc=([0-9a-f]+)\.\.([0-9a-f]+)", run("readelf","-wf",path)):
        a, b = int(start,16), int(end,16)
        if a in selected and b > a:
            if a in bounds:
                raise ValueError("conflicting unwind records")
            bounds[a] = b
    if not bounds:
        raise ValueError("no unwind records for interface")
    # Decode only the contiguous runs covering the target interface.
    runs = []
    for start,end in sorted(bounds.items()):
        if runs and start - runs[-1][1] < 1024:
            runs[-1][1] = max(end, runs[-1][1])
        else:
            runs.append([start,end])
    hits = defaultdict(list)
    calls = defaultdict(list)
    for start,end in runs:
        dis = run("objdump","-d","--no-show-raw-insn",f"--start-address={start}",f"--stop-address={end}",path)
        fn = None
        for line in dis.splitlines():
            match = re.match(r"\s*([0-9a-f]+):\s+(\S+)\s*(.*)",line)
            if not match:
                continue
            pc,op,arg = match.groups()
            addr = int(pc,16)
            if addr in bounds:
                fn = addr
            if fn is None or addr >= bounds[fn]:
                continue
            if op.startswith("lea"):
                target = re.search(r"\(%rip\),(%\w+)\s+#\s*([0-9a-f]+)",arg)
                if not target:
                    continue
                name = read_name(int(target[2],16))
                if re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]{5,95}",name):
                    hits[fn].append((name,addr-fn,target[1]))
            if op.startswith("call") and re.match(r"[0-9a-f]+ ",arg):
                calls[fn].append((arg.split()[0],addr-fn))
    return hits,calls,len(bounds)


def classify(funcs,hits,calls):
    # Learn the common call destination on the unrequested methods, then check the
    # selected ones against that result. Reject disagreement, collisions or ties.
    scoped, corroborated, destinations = defaultdict(list), {}, {}
    for fn in funcs:
        evidence = hits[fn]
        names = {n for n,_,reg in evidence if reg=="%r8"}
        repeated = {n for n,_,reg in evidence if reg=="%rsi"}
        if not any(n==API[:-3] for n,_,_ in evidence):
            continue
        for n in names|repeated:
            scoped[n].append(fn)
        if len(names)!=1 or names != repeated:
            continue
        name = next(iter(names))
        edges = {next((t for t,at in calls[fn] if at>pos),None)
                 for n,pos,r in evidence if r=="%r8" and n==name}
        if len(edges)==1 and None not in edges:
            corroborated[fn]=name
            destinations[fn]=next(iter(edges))
    votes = Counter(destinations[f] for f,n in corroborated.items() if n not in WATCH)
    best = votes.most_common(1)
    if not best or best[0][1] <= len(set(funcs))/2:
        return {},{},0
    common, count = best[0]
    status = {}
    for name in sorted(WATCH):
        matches = scoped[name]
        if not matches:
            status[name]="unknown"
        elif len(matches)!=1 or corroborated.get(matches[0])!=name or destinations.get(matches[0])!=common:
            status[name]="failed"
        else:
            status[name]="verified"
    return status, {f:n for f,n in corroborated.items() if destinations[f]==common and len(scoped[n])==1},count


def review(path):
    data, funcs, name = table(path)
    hits, calls, coverage = references(path, funcs, name)
    status, labels, votes = classify(funcs, hits, calls)
    if (coverage != len(funcs) or len(set(funcs)) != len(funcs)
            or len(labels) != len(funcs) or not all(status.get(n) == 'verified' for n in WATCH)):
        raise ValueError("Incomplete or conflicting client evidence")
    if hashlib.sha256(path.read_bytes()).digest() != hashlib.sha256(data).digest():
        raise ValueError("Steam changed during inspection")
    print("SHA-256", hashlib.sha256(data).hexdigest())
    print("Interface entries", coverage, "Independent votes", votes)
    for i,fn in enumerate(funcs):
        if labels[fn] in WATCH:
            print(i, labels[fn])

if __name__ == '__main__':
    if len(sys.argv)!=2:
        raise SystemExit('Pass a Linux steamclient.so path')
    review(Path(sys.argv[1]))
