<img src="web/logo.png" alt="" width="64">

# Pointerkin

Choose Midnight (black), Ginger (orange tabby) or Snow (white). Each cat follows your pointer, reacts to clicks and curls up when you stop moving. The desktop apps and browser share a C renderer, gesture engine and locally generated sounds.

## Run a preview build

Pointerkin previews are distributed directly outside the Microsoft Store and Mac App Store. The archives are unsigned. Only proceed if you trust the source and have [verified the download](#verify-a-download). Stop if the checksum differs, a file appears damaged, your device blocks it by policy or a scanner detects a threat. Keep security protections enabled.

### Windows x64

1. On Windows 10 version 1703 or later, extract the ZIP. Right-click `pointerkin.exe` and choose [Scan with Microsoft Defender](https://support.microsoft.com/en-us/windows/experience/scan-an-item-with-windows-security) under **Show more options** if needed.
2. Open `pointerkin.exe` as a regular user. If [SmartScreen](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/publish-first-app#step-6-handle-smartscreen-for-new-apps) only warns about an unrecognized app, select **More info** and check the filename. The publisher will be unknown. Only for a trusted, verified copy with a clean scan, choose **Run anyway** if offered. If [Smart App Control](https://support.microsoft.com/en-us/windows/security/threat-malware-protection/smart-app-control-frequently-asked-questions) blocks it, stop.
3. Click the notification area icon to switch cats, choose a size, play an action, pause or quit.

### Linux x86-64

Extract the tarball and run `./pointerkin` as your normal user in an X11 session. If extraction lost the executable bit, run `chmod u+x ./pointerkin` on the verified file. Requires X11, Xext, Xi, Xrandr, Xft and a system sans-serif font. Native Wayland tracking is unsupported.

Use the control window or keys 1 (Ginger), 2 (Midnight) and 3 (Snow) to choose a cat, F1–F6 for actions, F7–F9 for size, Space to pause and Q to quit. Minimize the controls to keep the companion running.

### macOS from source

The universal target requires macOS 11 or later. The site offers source only. There is no Developer ID signature or Apple notarization for this preview.

1. With Xcode Command Line Tools installed, review the source, then run `make macos` and `open build/Pointerkin.app` from the project root.
2. If macOS only reports an unverified developer for your trusted local build, open **System Settings** and select **Privacy & Security**. Choose **Open Anyway** if available and confirm as described in [Apple’s guidance](https://support.apple.com/en-us/102445).
3. Use the menu bar icon to change settings or quit. Run `make test-macos` in a graphical session to check the bundle, launch and quit.

### Controls

Move slowly or quickly, reverse direction several times, click either button, middle-click, drag or scroll. Hold the pointer still to see the companion sit, lie down and sleep. Sound starts muted on desktop. Use Sound in the Windows or macOS menu, or M in the Linux control window. Linux audio requires `libpulse-simple.so.0` with a PulseAudio or compatible PipeWire server. Mouse events continue to reach the window underneath. The desktop keeps the system pointer visible for precise work. Windows checks for volume keys, Linux responds to volume keys delivered to its focused controls, and macOS listens for output volume or mute changes. These may trigger a meow depending on the device and operating system.

## Privacy

Pointerkin processes pointer position, mouse buttons and wheel events in memory for animation. The app has no telemetry, network client, background service, startup registration or saved pointer history. It does not inspect documents, window titles, clipboard contents or screenshots. Pause hides the pet and stops pointer monitoring. Quit ends the process. Settings apply to the current session.

The website serves local fonts, artwork and a WebAssembly module. The playground does not send pointer events or audio to a server. A web host can still receive ordinary HTTP requests.

## Verify a download

Obtain `SHA256SUMS` from a trusted release and compare the matching SHA-256 digest before extracting. A matching hash confirms file integrity. It cannot establish safety or prove who published the file.

Windows PowerShell, from the download directory

```powershell
$file = 'pointerkin-windows-x64.zip'
$hash = (Get-FileHash -Algorithm SHA256 $file -ErrorAction Stop).Hash
if ((Get-Content .\SHA256SUMS) -notcontains "$hash  $file") { throw 'Checksum mismatch' }
```

On Linux check the archive or on macOS check the source ZIP. Look for the exact filename followed by `OK`.

```sh
grep '  pointerkin-linux-x64\.tar\.gz$' SHA256SUMS | sha256sum --check
grep '  pointerkin-source\.zip$' SHA256SUMS | shasum -a 256 --check
```

For an optional local malware scan, use ClamAV with current definitions. For example, run `clamscan --infected pointerkin-windows-x64.zip`. No file or hash submission to a third-party scanner is required.

## Build and test

Run these commands in the project root. GNU Make, a C11 compiler and the development headers for the selected platform are needed. The Linux build also needs pkg-config. The browser module uses Clang with the WebAssembly target and LLD.

```sh
# Ubuntu 24.04 build and test tools
sudo apt-get install build-essential pkg-config libx11-dev libxext-dev libxi-dev libxrandr-dev libxft-dev clang-18 lld-18 gcc-mingw-w64-x86-64 xvfb xauth x11-utils xdotool fonts-dejavu-core python3
make test linux windows web
xvfb-run -a timeout 15 tests/x11.sh
make serve
```

Open [the landing page](http://127.0.0.1:8080/) and scroll to the playground or choose **Try playground** for the full screen view. Select a cat and click a pose to play the animation. In the play area the cat replaces the pointer. Click either mouse button for a paw tap, middle-click for both paws or scroll in the full screen view to roll. Shake gently to purr or quickly to spin.

On a touchscreen, tap for the left paw, hold for the right, touch with two fingers to roll or three for both paws. Swipe through the poses on short screens. The settings button switches between cat selection and size and volume controls. Press M to mute or Space to pause when the play area has focus. Browsers can require a click or tap before audio starts. With reduced motion enabled, press Play to start.

`make windows` uses MinGW-w64. In an MSYS2 MinGW shell with GCC, binutils and Make, use `make windows WIN_CC=gcc WINDRES=windres`. Override `WASM_CC` to choose another Clang installation. The desktop executables do not load WebAssembly.

## Maintain and contribute

- `core/kin.c` handles gesture recognition, timing and movement. `core/art.c` draws the cats for every platform and `core/sound.c` synthesizes short effects. The hosts in `desktop/` provide menus, input and transparent windows. The static site lives in `web/`.
- Keep artwork original and document rights for contributions. Add a behavior test when changing interaction logic. For animation changes, check the smallest desktop size and multiple directions in the playground. For host changes, check click-through, sleep, pause, monitor changes and exit on the affected platform.
- Run `make test` and the affected builds. Format C and Objective-C with clang-format, and web source with Prettier. Include the tested OS, steps and relevant screenshots in a pull request. Keep local profiles, binaries and personal paths out of commits.
- For release packaging, run `make test` and `python3 tools/package.py` in a clean Git checkout on x64 Linux. The script rebuilds all three targets, checks their formats and creates archives with a checksum manifest under `web/downloads/`. Serve the complete `web/` directory after packaging. A source ZIP can build the apps and playground but does not contain Git history or generated downloads.
- The verification workflow exercises X11, checks the Windows archive and runs launch tests on Windows and macOS. It produces a separate Mac artifact and does not publish a release. Local testing here used Ubuntu 24.04 with Xvfb and Wine. Confirm native Windows and macOS behavior, signatures and checksums before release.

Code and original character artwork are available under the [MIT license](LICENSE). The logo and landing page illustration were generated for Pointerkin with OpenAI image generation. The bundled fonts have separate licenses for [DM Sans](web/OFL-DMSans.txt) and [Fredoka](web/OFL-Fredoka.txt).
