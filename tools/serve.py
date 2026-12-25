"""Serve the playground and cache public GitHub release metadata on loopback."""

import argparse
import json
import re
import sys
import time
from functools import partial
from http.client import HTTPException
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from io import BytesIO
from pathlib import Path
from threading import Lock
from urllib.request import urlopen

ROOT = Path(__file__).resolve().parents[1]
LATEST = "https://api.github.com/repos/zerokernhq/pointerkin/releases/latest"
BINARIES = {
    "pointerkin-linux-x64",
    "pointerkin-windows-x64.exe",
    "pointerkin-macos-universal.dmg",
    "pointerkin-macos.command",
}


def latest_release():
    # Anonymous requests keep private releases out of the public playground.
    with urlopen(LATEST, timeout=4) as response:
        release = json.loads(response.read(1024 * 1024))
    tag = release["tag_name"]
    if (
        release["draft"]
        or release["prerelease"]
        or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._+-]{0,127}", tag)
    ):
        return {}
    files = {}
    total = 0
    checksums = False
    for asset in release["assets"]:
        name, size = asset["name"], asset["size"]
        if asset["state"] != "uploaded" or type(size) is not int or size <= 0:
            continue
        if name == "SHA256SUMS":
            checksums = True
        elif name in BINARIES:
            count = asset["download_count"]
            if type(count) is not int or count < 0:
                return {}
            total += count
            files[name] = size
    if not checksums or not files:
        return {}
    return {"tag": tag, "downloads": total, "files": files}


class Server(ThreadingHTTPServer):
    def __init__(self, port, directory):
        super().__init__(("127.0.0.1", port), partial(Handler, directory=directory))
        self.lock = Lock()
        self.refresh_at = 0

    def metadata(self):
        with self.lock:
            if time.monotonic() >= self.refresh_at:
                try:
                    release = latest_release()
                except (OSError, HTTPException, ValueError, TypeError, KeyError):
                    # A private repo, rate limit or outage leaves the playground usable.
                    release = {}
                self.body = json.dumps(release).encode()
                self.refresh_at = time.monotonic() + 300
            return self.body

    def handle_error(self, request, client_address):
        print("Could not complete request", file=sys.stderr)


class Handler(SimpleHTTPRequestHandler):
    timeout = 15

    def log_message(self, *args):
        pass  # Do not log addresses, headers or download requests.

    def send_head(self):
        path = self.path.partition("?")[0]
        if path == "/release.json":
            body = self.server.metadata()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            return BytesIO(body)

        if path == "/":
            self.path = "/index.html"
        # Old checkouts may still contain web/downloads or symlinks.
        file = Path(self.translate_path(self.path))
        if (
            file.parent != Path(self.directory)
            or file.is_symlink()
            or file.name.startswith(".")
            or not file.is_file()
            or file.suffix
            not in {
                ".html",
                ".css",
                ".js",
                ".wasm",
                ".png",
                ".webp",
                ".woff2",
                ".svg",
                ".txt",
            }
        ):
            self.send_error(404)
            return None
        return super().send_head()


def snapshot(tag):
    release = latest_release()
    if not tag or release.get("tag") != tag:
        raise SystemExit("Expected TAG to match the latest public GitHub release")
    # Counts change after deployment. Only pin the verified tag and asset sizes.
    return {"tag": tag, "files": release["files"]}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=8080)
    parser.add_argument("--directory", type=Path, default=ROOT / "web")
    parser.add_argument("--snapshot", metavar="TAG", help="Print a static release manifest")
    args = parser.parse_args()
    if args.snapshot is not None:
        print(json.dumps(snapshot(args.snapshot)))
        sys.exit()
    with Server(args.port, args.directory.resolve()) as server:
        print(f"Serving http://127.0.0.1:{server.server_port}/", flush=True)
        server.serve_forever()
