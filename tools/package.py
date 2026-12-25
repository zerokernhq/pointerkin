"""Build and package a clean checkout for the static site on x64 Linux."""

import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile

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
    files = {
        "pointerkin-windows-x64.exe": exe,
        "pointerkin-linux-x64": binary,
        "LICENSE": root / "LICENSE",
    }
    manifest = stage / "SHA256SUMS"
    with manifest.open("w", encoding="ascii", newline="\n") as sums:
        for name, src in files.items():
            shutil.copy(src, stage / name)
            digest = hashlib.sha256((stage / name).read_bytes()).hexdigest()
            print(f"{digest}  {name}", file=sums)

    out = root / "web" / "downloads"
    out.mkdir(exist_ok=True)
    # Never serve old archives or a Mac image left over from a different build.
    for name in (
        "pointerkin-windows-x64.zip",
        "pointerkin-linux-x64.tar.gz",
        "pointerkin-source.zip",
        "pointerkin-macos-universal.dmg",
    ):
        (out / name).unlink(missing_ok=True)
    for name in (*files, manifest.name):
        (stage / name).replace(out / name)


if __name__ == "__main__":
    if subprocess.check_output(["git", "status", "--porcelain"], cwd=root):
        raise SystemExit("Commit or isolate local changes before packaging HEAD.")
    # Ignored build products can survive a branch switch or a compiler change.
    subprocess.run(["make", "-B", "linux", "windows", "web"], cwd=root, check=True)
    check_builds()
    with tempfile.TemporaryDirectory(dir=root / "build") as temp:
        package(Path(temp))
