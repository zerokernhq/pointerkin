"""Exercise the preview server with local files and simulated GitHub responses."""

import json
import sys
from concurrent.futures import ThreadPoolExecutor
from http.client import HTTPConnection
from io import BytesIO
from pathlib import Path
from tempfile import TemporaryDirectory
from threading import Thread
from unittest.mock import patch
from urllib.error import HTTPError

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools.serve import Server, snapshot


def request(path, method="GET"):
    connection = HTTPConnection(*server.server_address, timeout=5)
    try:
        connection.request(method, "/" + path)
        response = connection.getresponse()
        assert "Set-Cookie" not in response.headers
        return response.status, response.read()
    finally:
        connection.close()


def metadata():
    status, data = request("release.json")
    assert status == 200
    return json.loads(data)


def asset(name, count):
    return {"name": name, "size": 1024, "state": "uploaded", "download_count": count}


with TemporaryDirectory() as tmp:
    web = Path(tmp) / "web"
    (web / "downloads").mkdir(parents=True)
    (web / "index.html").write_text("home")
    secret = Path(tmp) / "private"
    secret.write_text("private")
    (web / "private").symlink_to(secret)
    binary = "pointerkin-linux-x64"
    (web / "downloads" / binary).write_bytes(b"old download")
    (web / "downloads/SHA256SUMS").write_text("old checksums")
    (web / "old.exe").write_text("old executable")
    with Server(0, web) as server, patch("tools.serve.urlopen") as fetch:
        Thread(target=server.serve_forever, daemon=True).start()
        assert request("")[1] == b"home"
        for name in [
            "private",
            "old.exe",
            "downloads/",
            "downloads/" + binary,
            "downloads/SHA256SUMS",
            "downloads/count.json",
        ]:
            for method in ["GET", "HEAD"]:
                assert request(name, method)[0] == 404
        fetch.assert_not_called()
        fetch.side_effect = HTTPError("", 404, "private", {}, None)
        assert metadata() == {}
        fetch.side_effect = None
        sums = asset("SHA256SUMS", 21)
        linux = asset(binary, 4)
        dmg = asset("pointerkin-macos-universal.dmg", 9)
        windows = asset("pointerkin-windows-x64.exe", 5)
        release = {
            "tag_name": "v1.2.3",
            "draft": False,
            "prerelease": False,
            "assets": [sums, linux, dmg, windows, asset("other.zip", 6)],
        }
        for change in [
            {"draft": True},
            {"prerelease": True},
            {"assets": [linux]},
            {"tag_name": "../elsewhere"},
            {"assets": None},
            {"assets": [sums, dict(linux, state="new")]},
        ]:
            server.refresh_at = 0
            fetch.return_value = BytesIO(json.dumps({**release, **change}).encode())
            assert metadata() == {}
        server.refresh_at = 0
        fetch.reset_mock()
        fetch.return_value = BytesIO(json.dumps(release).encode())
        with ThreadPoolExecutor(max_workers=4) as pool:
            for data in pool.map(lambda _: metadata(), range(8)):
                assert data == {
                    "tag": "v1.2.3",
                    "downloads": 18,
                    "files": {binary: 1024, dmg["name"]: 1024, windows["name"]: 1024},
                }
        fetch.assert_called_once()
        assert (
            fetch.call_args.args[0]
            == "https://api.github.com/repos/zerokernhq/pointerkin/releases/latest"
        )
        fetch.side_effect = lambda *_args, **_kwargs: BytesIO(json.dumps(release).encode())
        assert snapshot("v1.2.3") == {
            "tag": "v1.2.3",
            "files": {binary: 1024, dmg["name"]: 1024, windows["name"]: 1024},
        }
        try:
            snapshot("v1.2.2")
        except SystemExit:
            pass
        else:
            raise AssertionError("Site build accepted an unexpected tag")
        server.refresh_at = 0
        fetch.side_effect = TimeoutError()
        assert metadata() == {}
        server.shutdown()
    print(
        "GitHub release filtering, cache, failure handling and local file isolation passed"
    )
