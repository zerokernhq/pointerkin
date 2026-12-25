"""Serve the playground on loopback and keep a single download total."""

import argparse
from contextlib import closing
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from io import BytesIO
import json
from pathlib import Path
import sqlite3
import sys

ROOT = Path(__file__).resolve().parents[1]
BINARIES = {
    "pointerkin-linux-x64",
    "pointerkin-windows-x64.exe",
    "pointerkin-macos-universal.dmg",
}


class Server(ThreadingHTTPServer):
    def handle_error(self, request, client_address):
        # The default handler prints the client address and a traceback.
        print("Could not complete request", file=sys.stderr)

    def connect(self):
        return closing(sqlite3.connect(self.database, isolation_level=None))


class Handler(SimpleHTTPRequestHandler):
    timeout = 15
    attachment = None

    def log_message(self, *args):
        pass  # No access logs or per-visitor identifiers.

    def send_head(self):
        self.attachment = None
        path = self.path.partition("?")[0]
        if path == "/downloads/count.json":
            with self.server.connect() as db:
                (total,) = db.execute("SELECT total FROM counter").fetchone()
            body = json.dumps({"downloads": total}).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            return BytesIO(body)

        if path == "/":
            self.path = "/index.html"
        root = Path(self.directory)
        try:
            file = Path(self.translate_path(self.path)).resolve()
            if not file.is_relative_to(root) or not file.is_file():
                raise ValueError
        except (OSError, RuntimeError, ValueError):
            self.send_error(404)
            return None
        if file.parent == root / "downloads" and file.name in BINARIES:
            self.attachment = file.name
        return super().send_head()

    def send_response(self, code, message=None):
        super().send_response(code, message)
        if self.attachment and code == 200:
            self.send_header("Cache-Control", "no-store")
            self.send_header(
                "Content-Disposition", f'attachment; filename="{self.attachment}"'
            )

    def copyfile(self, source, output):
        # Only GET with a body reaches here. A failed write skips the increment.
        super().copyfile(source, output)
        if self.attachment:
            with self.server.connect() as db:
                db.execute("UPDATE counter SET total = total + 1")


def make_server(port, directory, database):
    directory = directory.resolve()
    database = database.resolve()
    if database.is_relative_to(directory):
        raise ValueError("Keep the counter outside the web directory")
    database.parent.mkdir(parents=True, exist_ok=True)
    with closing(sqlite3.connect(database, isolation_level=None)) as db:
        db.execute("CREATE TABLE IF NOT EXISTS counter (total INTEGER NOT NULL)")
        db.execute("INSERT INTO counter SELECT 0 WHERE NOT EXISTS (SELECT 1 FROM counter)")
    server = Server(("127.0.0.1", port), partial(Handler, directory=directory))
    server.database = database
    return server


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=8080)
    parser.add_argument("--directory", type=Path, default=ROOT / "web")
    parser.add_argument("--database", type=Path, default=ROOT / "build/downloads.sqlite3")
    args = parser.parse_args()
    with make_server(args.port, args.directory, args.database) as server:
        print(f"Serving http://127.0.0.1:{server.server_port}/", flush=True)
        server.serve_forever()
