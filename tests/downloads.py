"""Exercise the local download server with disposable files and totals."""

from concurrent.futures import ThreadPoolExecutor
from http.client import HTTPConnection
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
from threading import Thread

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools.serve import make_server


def request(path, method="GET", **headers):
    connection = HTTPConnection(*server.server_address, timeout=5)
    try:
        connection.request(method, "/" + path, headers=headers)
        response = connection.getresponse()
        return response.status, response.headers, response.read()
    finally:
        connection.close()


def count():
    status, headers, data = request("downloads/count.json")
    assert status == 200 and headers["Cache-Control"] == "no-store"
    assert "Set-Cookie" not in headers
    return json.loads(data)


with TemporaryDirectory() as tmp:
    web = Path(tmp) / "web"
    database = Path(tmp) / "totals.db"
    (web / "downloads").mkdir(parents=True)
    (web / "index.html").write_text("home")
    (web / "private").symlink_to(database)
    binary = "downloads/pointerkin-linux-x64"
    (web / binary).write_bytes(b"test download")
    (web / "downloads/SHA256SUMS").write_bytes(b"test checksums")

    with make_server(0, web, database) as server:
        Thread(target=server.serve_forever, daemon=True).start()
        assert request("")[2] == b"home"
        assert request("downloads/")[0] == 404
        assert request("private")[0] == 404
        assert request("downloads/pointerkin-windows-x64.exe")[0] == 404
        assert request("downloads/SHA256SUMS")[0] == 200
        status, headers, data = request(binary, "HEAD")
        assert status == 200 and not data
        modified = {"If-Modified-Since": headers["Last-Modified"]}
        assert request(binary, **modified)[0] == 304
        assert count() == {"downloads": 0}
        with ThreadPoolExecutor(max_workers=4) as pool:
            for status, headers, data in pool.map(request, [binary] * 8):
                assert status == 200 and data == b"test download"
                assert headers["Cache-Control"] == "no-store"
                assert "attachment" in headers["Content-Disposition"]
        server.shutdown()

    with make_server(0, web, database) as server:
        Thread(target=server.serve_forever, daemon=True).start()
        assert count() == {"downloads": 8}
        server.shutdown()
    print("Download counting, exclusions, concurrent requests and restart passed")
