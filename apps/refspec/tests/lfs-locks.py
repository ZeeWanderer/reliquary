"""Loopback LFS lock service for the disposable Refspec worktree."""
from http.server import BaseHTTPRequestHandler, HTTPServer
import json
from pathlib import Path
import sys
import threading


class Locks(BaseHTTPRequestHandler):
    current = {}

    def reply(self, status, **values):
        data = json.dumps(values).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/vnd.git-lfs+json")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def handle_one_request(self):
        super().handle_one_request()
        if self.raw_requestline:
            Path("contact").touch()

    def do_GET(self):
        if self.path.partition("?")[0] == "/locks":
            return self.reply(200, locks=list(self.current.values()))
        self.reply(404, message="Unknown endpoint")

    def do_POST(self):
        request = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        if self.path == "/locks/verify":
            return self.reply(200, ours=list(self.current.values()), theirs=[])
        if self.path == "/locks":
            lock = dict(id="73", path=request["path"], owner=dict(name="Operator"), locked_at="2026-01-01T00:00:00Z")
            if self.current:
                return self.reply(409, message="Already locked", lock=self.current["73"])
            self.current["73"] = lock
            Path("locked").write_text(lock["path"])
            return self.reply(201, lock=lock)
        if self.path == "/locks/73/unlock" and self.current:
            Path("released").write_text(str(request.get("force", False)))
            return self.reply(200, lock=self.current.pop("73"))
        self.reply(404, message="Unknown lock")


with HTTPServer(("127.0.0.1", 0), Locks) as server:
    # Stop even if the test driver aborts.
    def watch():
        sys.stdin.read()
        server.shutdown()

    threading.Thread(target=watch, daemon=True).start()
    print(f"http://127.0.0.1:{server.server_port}", flush=True)
    server.serve_forever(poll_interval=0.1)
