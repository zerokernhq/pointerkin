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
        # The final bytes can arrive before the server commits the count.
        # Wait for the HTTP/1.0 connection to close before querying the total.
        with connection.sock.makefile("rb") as stream:
            response = connection.getresponse()
            body = response.read()
            assert not stream.read()
            return response.status, response.headers, body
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
        browser = {"User-Agent": "Test browser"}
        headers = request(binary, **browser, **{"X-Forwarded-Proto": "https"})[1]
        cookie = headers["Set-Cookie"]
        assert cookie and "HttpOnly" in cookie and "SameSite=Lax" in cookie
        assert "Path=/" + binary in cookie and "Secure" in cookie
        browser["Cookie"] = cookie.split(";")[0]
        with ThreadPoolExecutor(max_workers=4) as pool:
            list(pool.map(lambda _: request(binary, **browser), range(6)))
        assert count() == {"downloads": 9}
        server.shutdown()

    with make_server(0, web, database) as server:
        Thread(target=server.serve_forever, daemon=True).start()
        request(binary, **browser)
        assert count() == {"downloads": 9}
        # A different browser with the same user agent still gets counted.
        request(binary, **{"User-Agent": "Test browser"})
        assert count() == {"downloads": 10}
        (web / binary).write_bytes(b"new version")
        request(binary, **browser)
        assert count() == {"downloads": 11}
        assert "Set-Cookie" not in request(binary, **{"Sec-GPC": "1"})[1]
        assert "Set-Cookie" not in request(binary, DNT="1")[1]
        assert count() == {"downloads": 13}
        with server.connect() as db:
            db.execute("UPDATE recent SET expires = 0")
        request(binary, **browser)
        assert count() == {"downloads": 14}
        with server.connect() as db:
            assert db.execute("SELECT count(*) FROM recent").fetchone() == (1,)
        server.shutdown()
    print("Download counting, deduplication, privacy signals and restart passed")
