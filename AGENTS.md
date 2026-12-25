# Working on Pointerkin

## Where to make changes

- Keep gesture timing in `core/kin.c`, drawing in `core/art.c` and audio in `core/sound.c`. The desktop apps and WebAssembly playground share this C11 engine.
- Put platform input, cursor visibility and window handling in `desktop/`. Keep browser controls and layout in `web/`.
- Keep the desktop app offline. Process input in memory and never record pointer history. The website uses aggregate GitHub release counts without visitor identifiers.
- Use original character art. Render README animations with the shared engine and keep each portrait linked to its matching playground companion.

## Build and test

From the repository root on Ubuntu 24.04, install the tools for Linux, Windows cross compilation, WebAssembly and X11 testing

```sh
sudo apt-get install build-essential pkg-config libx11-dev libxext-dev libxi-dev libxrandr-dev libxft-dev libxfixes-dev clang-18 lld-18 gcc-mingw-w64-x86-64 xvfb xauth x11-utils xdotool fonts-dejavu-core python3
```

Run the checks for the code you changed

- **Engine** · `make test` checks behavior and rendered frames. For motion changes, check all eight directions, interruptions and the smallest size in the playground.
- **Web** · Run `make web` and `node tests/web.cjs --web-only` with Node 22 or newer. Use `python3 tests/downloads.py` for download changes. Check mouse and touch controls with `make serve` at [the playground](http://127.0.0.1:8080/#playground).
- **Linux** · `make linux` then `xvfb-run -a timeout 15 tests/x11.sh`
- **Windows** · `make windows` uses MinGW-w64. In an MSYS2 MinGW shell use `make windows WIN_CC=gcc WINDRES=windres`
- **macOS** · Run `make macos` and `make test-macos` in a graphical session before `make dmg`

On affected desktops, check click-through, monitor changes and pointer restoration on pause and exit. Format changed C and Objective-C with clang-format and web files with Prettier. In pull requests, include the tested platforms and screenshots for visible changes.

## Changes to main

Contributors need an up-to-date pull request, a fresh approval, resolved review threads and passing checks. Organization owners can merge or push directly. Force pushes and deletion are blocked for everyone.

Keep the required job names in [Verify](.github/workflows/verify.yml) in sync with the branch rules. Documentation changes skip builds. Web changes run playground and download checks. Changes to shared inputs such as `web/logo.png`, release tags and manual runs trigger all platforms.

## Packaging

In a clean x64 Linux checkout, run `python3 tools/package.py` then `node tests/web.cjs` with Node 22 or newer. Keep `build/`, `dist/` and `web/kin.wasm` out of commits.

[Verify](.github/workflows/verify.yml) assembles the tested files without publishing. For an approved release, upload the EXE, Linux binary, universal DMG, license and `SHA256SUMS` covering those four files.

After publication, run `make site TAG=v0.1.0` with the published tag. Serve `dist/public` as static files and `dist/api/downloads.mjs` at `/api/downloads`. Keep the pinned GitHub links working when the counter is offline.
