"""Run the real scheduler and verify the recording after process teardown."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def inspect(*args):
    return subprocess.check_output([sys.executable, tool, trace, *args], text=True)


binary, tool = sys.argv[1:]
with tempfile.TemporaryDirectory(dir=".") as work:
    trace = Path(work).absolute() / "trace.jsonl"
    env = dict(os.environ, RELIQUARY_JOB_TRACE=str(trace), TMPDIR=str(trace.parent))
    subprocess.run([binary], check=True, env=env, timeout=22)
    entries = json.loads(trace.read_text())
    assert not any(row["event"] == "error" for row in entries)
    assert sum(row["event"] == "apply" and row["key"] == "page" for row in entries) == 1
    assert "test-domain" not in trace.read_text()
    assert "Qt timer" in inspect()
    graph = inspect("--dot")
    assert "sum" in graph and graph.count(" -> ") == 4
    spans = json.loads(inspect("--timeline"))["traceEvents"]
    assert all(row.get("dur", 0) >= 0 for row in spans)
    assert any(row.get("cat") == "worker" and row["name"] == "sum" for row in spans)
