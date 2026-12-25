"""Package local x64 builds and committed source for the static site."""

import gzip
import hashlib
from pathlib import Path
import subprocess
import tarfile
import zipfile

root = Path(__file__).resolve().parent.parent
out = root / "web" / "downloads"
out.mkdir(exist_ok=True)
windows = out / "pointerkin-windows-x64.zip"
linux = out / "pointerkin-linux-x64.tar.gz"
source = out / "pointerkin-source.zip"

if subprocess.check_output(["git", "status", "--porcelain"], cwd=root):
    raise SystemExit("Commit or isolate local changes before packaging HEAD.")

binary = root / "build" / "pointerkin"
if binary.read_bytes()[:4] != b"\x7fELF" or binary.read_bytes()[18:20] != b"\x3e\x00":
    raise SystemExit("Expected an x86-64 Linux build.")

subprocess.run(
    ["git", "archive", "--format=zip", "--prefix=pointerkin/", "-o", source, "HEAD"],
    cwd=root,
    check=True,
)
with zipfile.ZipFile(windows, "w", compression=zipfile.ZIP_DEFLATED) as archive:
    for path in [root / "build" / "pointerkin.exe", root / "LICENSE"]:
        info = zipfile.ZipInfo(path.name)
        info.compress_type = zipfile.ZIP_DEFLATED
        archive.writestr(info, path.read_bytes())

with gzip.GzipFile(linux, "wb", mtime=0) as stream, tarfile.open(
    mode="w", fileobj=stream
) as archive:
    for path in [binary, root / "LICENSE"]:
        info = tarfile.TarInfo(path.name)
        info.size = path.stat().st_size
        info.mode = 0o755 if path == binary else 0o644
        with path.open("rb") as data:
            archive.addfile(info, data)

with (out / "SHA256SUMS").open("w", encoding="ascii", newline="\n") as manifest:
    for path in (windows, linux, source):
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        print(f"{digest}  {path.name}", file=manifest)
