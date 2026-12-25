"""Build and package a clean checkout for the static site on x64 Linux."""

import gzip
import hashlib
from pathlib import Path
import subprocess
import tarfile
import tempfile
import zipfile

root = Path(__file__).resolve().parent.parent
binary = root / "build" / "pointerkin"
exe = binary.with_suffix(".exe")


def check_builds():
    elf = binary.read_bytes()
    if elf[:6] != b"\x7fELF\x02\x01" or elf[18:20] != b"\x3e\x00":
        raise SystemExit("Expected an x86-64 Linux build.")

    pe = exe.read_bytes()
    offset = int.from_bytes(pe[60:64], "little")
    if (
        pe[:2] != b"MZ"
        or pe[offset : offset + 6] != b"PE\0\0\x64\x86"
        or pe[offset + 24 : offset + 26] != b"\x0b\x02"
    ):
        raise SystemExit("Expected an x64 Windows build.")

    if (root / "web" / "kin.wasm").read_bytes()[:8] != b"\0asm\x01\0\0\0":
        raise SystemExit("Expected a WebAssembly module.")


def package(stage):
    windows = stage / "pointerkin-windows-x64.zip"
    linux = stage / "pointerkin-linux-x64.tar.gz"
    source = stage / "pointerkin-source.zip"
    subprocess.run(
        ["git", "archive", "--format=zip", "--prefix=pointerkin/", "-o", source, "HEAD"],
        cwd=root,
        check=True,
    )
    with zipfile.ZipFile(windows, "w") as archive:
        for path in [exe, root / "LICENSE"]:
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

    manifest = stage / "SHA256SUMS"
    files = (windows, linux, source)
    with manifest.open("w", encoding="ascii", newline="\n") as sums:
        for path in files:
            digest = hashlib.sha256(path.read_bytes()).hexdigest()
            print(f"{digest}  {path.name}", file=sums)

    out = root / "web" / "downloads"
    out.mkdir(exist_ok=True)
    for path in (*files, manifest):
        path.replace(out / path.name)


if __name__ == "__main__":
    if subprocess.check_output(["git", "status", "--porcelain"], cwd=root):
        raise SystemExit("Commit or isolate local changes before packaging HEAD.")
    # Ignored build products can survive a branch switch or a compiler change.
    subprocess.run(["make", "-B", "linux", "windows", "web"], cwd=root, check=True)
    check_builds()
    with tempfile.TemporaryDirectory(dir=root / "build") as temp:
        package(Path(temp))
