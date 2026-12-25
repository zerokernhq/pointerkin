"""Build and package release assets outside the web root on x64 Linux."""

import base64
import hashlib
import shutil
import subprocess
import tempfile
from pathlib import Path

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


def mac_builder(target):
    """Ship readable build inputs when this host cannot produce a tested DMG."""
    inputs = (
        "Makefile",
        "LICENSE",
        "core/kin.h",
        "core/kin.c",
        "core/art.c",
        "core/sound.c",
        "desktop/macos.m",
        "desktop/Info.plist",
        "desktop/Pointerkin.icns",
        "web/logo.png",
    )
    with target.open("w", encoding="utf-8", newline="\n") as out:
        out.write("""#!/bin/sh
# Pointerkin local Mac builder. Only the two icon files are base64 encoded.
set -eu
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
if [ "$(uname -s)" != Darwin ]; then
    echo "This builder requires macOS 11 or newer" >&2
    exit 1
fi
if ! xcrun --find clang >/dev/null 2>&1; then
    echo "Install Apple Command Line Tools with xcode-select --install and try again" >&2
    exit 1
fi
cd "$(dirname "$0")"
folder=$(mktemp -d ./Pointerkin.XXXXXX)
cd "$folder"
mkdir core desktop web
""")
        # Quoted delimiters keep the source literal, including Make variables.
        for name in inputs:
            data = (root / name).read_bytes()
            image = name.endswith((".icns", ".png"))
            text = base64.encodebytes(data).decode() if image else data.decode()
            if "POINTERKIN_FILE" in text.splitlines():
                raise ValueError(f"Unexpected delimiter in {name}")
            command = "base64 -D" if image else "cat"
            out.write(f"{command} > {name} <<'POINTERKIN_FILE'\n")
            out.write(text.rstrip("\n") + "\nPOINTERKIN_FILE\n")
        out.write("""make macos
mv build/Pointerkin.app .
echo "Built $PWD/Pointerkin.app"
if [ -t 1 ]; then open -R Pointerkin.app; fi
""")
    subprocess.run(["sh", "-n", target], check=True)


def package(stage):
    builder = "pointerkin-macos.command"
    mac_builder(stage / builder)
    files = {
        "pointerkin-windows-x64.exe": exe,
        "pointerkin-linux-x64": binary,
        builder: stage / builder,
        "LICENSE": root / "LICENSE",
    }
    manifest = stage / "SHA256SUMS"
    with manifest.open("w", encoding="ascii", newline="\n") as sums:
        for name, src in files.items():
            if src != stage / name:
                shutil.copy(src, stage / name)
            digest = hashlib.sha256((stage / name).read_bytes()).hexdigest()
            print(f"{digest}  {name}", file=sums)

    out = root / "build" / "downloads"
    out.mkdir(exist_ok=True)
    # Never upload old archives or a Mac image left over from a different build.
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
