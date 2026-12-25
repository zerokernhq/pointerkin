"""Serve the playground on loopback and count completed file responses."""

import argparse
from contextlib import closing
from functools import partial
import hashlib
from http.cookies import CookieError, SimpleCookie
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from io import BytesIO
import json
from pathlib import Path
import secrets
import sqlite3
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
BINARIES = {
    "pointerkin-linux-x64",
    "pointerkin-windows-x64.exe",
    "pointerkin-macos-universal.dmg",
    "pointerkin-macos.command",
}
WINDOW = 30 * 24 * 60 * 60


class Server(ThreadingHTTPServer):
    def handle_error(self, request, client_address):
        # The default handler prints the client address and a traceback.
        print("Could not complete request", file=sys.stderr)

    def connect(self):
        return closing(sqlite3.connect(self.database, isolation_level=None))


class Handler(SimpleHTTPRequestHandler):
    timeout = 15
    attachment = None
    fingerprint = None

    def log_message(self, *args):
        pass  # Do not log addresses, headers or download requests.

    def send_head(self):
        self.attachment = None
        self.fingerprint = None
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

    def start_fingerprint(self):
        if self.headers.get("Sec-GPC") == "1" or self.headers.get("DNT") == "1":
            return
        # Scope the random salt to this file. Two browsers sending the same
        # user agent must not be conflated, even on a shared network.
        cookies = SimpleCookie()
        try:
            cookies.load(self.headers.get("Cookie", ""))
        except CookieError:
            return
        token = cookies.get("pk_download")
        salt = token.value if token else ""
        if len(salt) != 32 or any(c not in "0123456789abcdef" for c in salt):
            salt = secrets.token_hex(16)
            secure = "; Secure" if self.headers.get("X-Forwarded-Proto") == "https" else ""
            self.send_header(
                "Set-Cookie",
                f"pk_download={salt}; Path=/downloads/{self.attachment}; "
                f"HttpOnly; SameSite=Lax; Max-Age={WINDOW}{secure}",
            )
        agent = self.headers.get("User-Agent", "")
        self.fingerprint = hashlib.sha256(f"{salt}:{self.attachment}:{agent}\0".encode())

    def send_response(self, code, message=None):
        super().send_response(code, message)
        if self.attachment and code == 200:
            self.send_header("Cache-Control", "no-store")
            self.send_header(
                "Content-Disposition", f'attachment; filename="{self.attachment}"'
            )
            if self.command == "GET":
                self.start_fingerprint()

    def copyfile(self, source, output):
        # Only GET with a body reaches here. A failed write skips the increment.
        if not self.attachment:
            return super().copyfile(source, output)
        # Hash the actual bytes so a new build at the same URL counts again.
        while block := source.read(65536):
            output.write(block)
            if self.fingerprint:
                self.fingerprint.update(block)
        with self.server.connect() as db, db:
            db.execute("BEGIN IMMEDIATE")
            now = int(time.time())
            db.execute("DELETE FROM recent WHERE expires <= ?", (now,))
            if self.fingerprint:
                added = db.execute(
                    "INSERT OR IGNORE INTO recent VALUES (?, ?)",
                    (self.fingerprint.digest(), now + WINDOW),
                )
                if not added.rowcount:
                    return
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
        db.execute("CREATE TABLE IF NOT EXISTS recent (digest BLOB PRIMARY KEY, expires INTEGER)")
        db.execute("CREATE INDEX IF NOT EXISTS recent_expiry ON recent (expires)")
        db.execute("DELETE FROM recent WHERE expires <= ?", (int(time.time()),))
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
