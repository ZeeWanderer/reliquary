"""Shared stdio contract tests and optional Linux memory measurements."""
import argparse
from contextlib import closing, ExitStack, contextmanager
import hashlib
import json
import os
from pathlib import Path
import sqlite3
from statistics import median
import subprocess
import tempfile
import time
import uuid


def fixtures(root, size):
    src = Path(__file__).resolve().parents[1] / "apps/library/src"
    library, tracker = root / "books", root / "shows"
    library.mkdir()
    with closing(sqlite3.connect(library / "catalog.sqlite")) as db:
        for schema in ("catalog.sql", "catalog-v2.sql", "catalog-v3.sql"):
            db.executescript((src / schema).read_text())
        db.execute("INSERT INTO library(singleton,id) VALUES(1,?)", (str(uuid.UUID(int=1)),))
        db.execute("INSERT INTO section(id,name,name_key) VALUES('s','Books','books')")
        db.executemany("INSERT INTO work(id,section_id,title) VALUES(?,'s',?)",
                       ((str(i), f"Book {i}") for i in range(size)))
        db.commit()
    (tracker / "cards").mkdir(parents=True)
    (tracker / "tracker.json").write_text('{"version":1}')
    for i in range(size):
        key = str(uuid.UUID(int=i + 1))
        card = dict(id=key, title=f"Novel {i}", kind="novel", version=1, status="active",
                    progress="3", notes="x" * 512, updated=str(i))
        (tracker / "cards" / (key + ".json")).write_text(json.dumps(card))
    return library, tracker


def receive(p):
    line = p.stdout.readline()
    assert line, f"Unexpected exit from {p.args}"
    return json.loads(line)


def rpc(p, method, **params):
    notify = method.startswith("notifications/")
    request = dict(jsonrpc="2.0", method=method, params=params)
    if not notify:
        request["id"] = "probe"
    print(json.dumps(request), file=p.stdin, flush=True)
    if not notify:
        response = receive(p)
        assert response["id"] == "probe" and response["jsonrpc"] == "2.0", response
        return response


@contextmanager
def session(command, config=None):
    env = dict(os.environ, LIBRARY_INTAKE="", RELIQUARY_MCP_COMPAT="0", XDG_CONFIG_HOME=str(config or command[-1].parent), QT_QPA_PLATFORM="unavailable")
    with subprocess.Popen(command, env=env, text=True, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as p:
        try:
            yield p
        finally:
            p.stdin.close()
            try:
                assert p.wait(timeout=4) == 0
            except subprocess.TimeoutExpired:
                p.kill()
                raise


def discover(p, name, version="2025-11-25", *, read_only=False):
    init = rpc(p, "initialize", protocolVersion=version)["result"]
    assert init["serverInfo"]["name"] == name and init["protocolVersion"] == version
    rpc(p, "notifications/initialized")
    tools = rpc(p, "tools/list")["result"]["tools"]
    if read_only:
        assert len(tools) == (6 if name == "library" else 4)
        assert all(tool["annotations"]["readOnlyHint"] for tool in tools)
    else:
        assert len(tools) == (9 if name == "library" else 8)
    return tools


def read(p, name, structured=True):
    tool = "search_library" if name == "library" else "query_cards"
    result = rpc(p, "tools/call", name=tool, arguments={"limit": 2,"output":"json"} if name=="library" else {"limit": 2})["result"]
    assert not result.get("isError"), result
    data = json.loads(result["content"][0]["text"])
    assert ("structuredContent" in result) == structured
    if structured:
        assert result["structuredContent"] == data
    assert len(data["items" if name == "library" else "cards"]) == 2
    return data


def modules(p):
    paths = Path(f"/proc/{p.pid}/maps").read_text().splitlines()
    return sorted({line.split("/libQt6")[-1].split(".so")[0] for line in paths if "/libQt6" in line})


def check(name, command):
    if "--mcp" not in command:
        assert command[0].name in (f"{name}-mcp", f"{name}-mcpd")
    with session([*command[:-1], "--read-only", "--root", command[-1]]) as readonly:
        discover(readonly, name, read_only=True)
        read(readonly, name)
    with session(command) as p:
        assert rpc(p, "tools/list")["error"]["code"] == -32002
        discover(p, name)
        allowed = ["Core", "Sql"] if name == "library" else ["Core"]
        assert modules(p) == allowed, modules(p)
        read(p, name)
        assert modules(p) == allowed, modules(p)
        # Oversized input must not consume the next complete request.
        size = 256 * 1024 if name == "library" else 1024 * 1024
        print("x" * (size + 1), file=p.stdin)
        print('{"jsonrpc":"2.0","id":0,"method":"ping"}', file=p.stdin, flush=True)
        assert receive(p)["error"]["code"] == -32600
        assert receive(p)["result"] == {}
        with session(command) as other:
            discover(other, name, "2024-11-05")
            read(other, name, structured=False)
        assert rpc(p, "ping")["result"] == {}


def sample(processes):
    rows = []
    for p in processes:
        lines = Path(f"/proc/{p.pid}/smaps_rollup").read_text().splitlines()[1:]
        fields = {line.split(":")[0]: int(line.split()[1]) for line in lines}
        rows.append((fields["Rss"], fields["Pss"], fields["Private_Dirty"] + fields["Private_Clean"]))
    return [median(column) for column in zip(*rows)]


def profile(name, command):
    with ExitStack() as stack:
        group = [stack.enter_context(session(command)) for _ in range(5)]
        tools = [discover(p, name) for p in group]
        assert all(t == tools[0] for t in tools)
        initial = sample(group)
        loaded = modules(group[0])
        for _ in range(10):
            reads = [read(p, name) for p in group]
            assert all(data == reads[0] for data in reads)
        time.sleep(0.4)
        signature = hashlib.sha256(json.dumps([tools[0], reads[0]], sort_keys=True).encode()).hexdigest()[:12]
        print(name, "median KiB [RSS, PSS, private]", "discovery", initial,
              "idle after reads", sample(group), "Qt", loaded, "schema+result", signature, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("library", type=Path)
    parser.add_argument("tracker", type=Path)
    parser.add_argument("--profile", action="store_true")
    parser.add_argument("--legacy-library", action="store_true", help="Pass --mcp to the Library desktop binary")
    parser.add_argument("--legacy-tracker", action="store_true", help="Pass --mcp to the Tracker desktop binary")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        library, tracker = fixtures(Path(directory), 1000 if args.profile else 5)
        run = profile if args.profile else check
        run("library", [args.library, *(["--mcp"] if args.legacy_library else []), library])
        run("tracker", [args.tracker, *(["--mcp"] if args.legacy_tracker else []), tracker])
