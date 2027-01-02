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
    faults = [row for row in entries if row["event"] == "error"]
    assert sorted(row["key"] for row in faults) == ["fault.graph", "fault.stale", "fault.write"]
    for fault in faults:
        # A failed graph completes at its terminal node, even when the
        # exception was thrown by a prerequisite.
        terminal = [row["event"] for row in entries if row.get("job") == fault["job"]
                    and row["event"] in ("apply", "discard")]
        assert terminal == ["discard" if fault["key"] == "fault.stale" else "apply"]
    assert sum(row["event"] == "apply" and row["key"] == "page" for row in entries) == 1
    assert "test-domain" not in trace.read_text()
    assert "Qt timer" in inspect()
    graph = inspect("--dot")
    assert "sum" in graph and "decode" in graph and graph.count(" -> ") == 5
    spans = json.loads(inspect("--timeline"))["traceEvents"]
    assert all(row.get("dur", 0) >= 0 for row in spans)
    assert any(row.get("cat") == "worker" and row["name"] == "sum" for row in spans)
