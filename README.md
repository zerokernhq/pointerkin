<p align="center">
  <img src=".github/companions.png" width="900" alt="Pointerkin with Ink the black cat, Maple the orange tabby, Pearl the white cat, Mist the blue grey cat, Chai the seal point and Fern the red fox">
</p>

<p align="center">
  <strong>Five cats and one fox for your desktop</strong><br>
  A <a href="https://zerokernhq.tech/">ZeroKernHQ</a> product<br>
  <a href="#choose-your-build">Downloads</a> · <a href="#gestures">Gestures</a> · <a href="#performance">Performance</a> · <a href="#build-and-test">Build and test</a> · <a href="LICENSE">MIT</a>
</p>

Your companion follows the pointer, swats at clicks and curls up when you stop moving. The desktop overlay lets clicks and drags reach the app underneath. The companion hides the system pointer by default where supported. Pause or quit to bring it back.

For precise work, turn on **Show pointer** in the Windows tray or Mac menu bar, or press **P** in the Linux control window. The setting lasts until you quit. The arrow can remain visible on macOS when another app has focus, on older X11 servers and under Wine.

Fern has a four-beat walk and a bounding gallop. Watch the white tip of the brush follow each turn.

The playground draws the same poses in a browser using WebAssembly. The native apps run offline without a browser or a background service. Both use the same C renderer and synthesize short sounds on demand.

## Choose your build

Desktop files and `SHA256SUMS` come from [Pointerkin releases on GitHub](https://github.com/zerokernhq/pointerkin/releases). In the playground, open **Downloads** for availability and first run instructions. If no public build is available, use **Try playground** or [build from source](#build-and-test).

| Platform                                   | File                         | What to expect                                   |
| ------------------------------------------ | ---------------------------- | ------------------------------------------------ |
| Windows 10 version 1703 or later, x64      | `pointerkin-windows-x64.exe` | Portable app with a tray menu                    |
| Linux x86-64 with X11                      | `pointerkin-linux-x64`       | Native executable with a control window          |
| macOS 11 or later, Apple silicon and Intel | `pointerkin-macos.command`   | Local builder requiring Apple Command Line Tools |

**Preview builds are unsigned and distributed outside the Microsoft Store and Mac App Store.** [Verify your file](#verify-a-download) before opening it. Stop if the hash differs, the OS reports damage, a security policy blocks the app or a scanner detects a threat. Keep security protections enabled.

### Windows

1. Right-click the EXE and select [Scan with Microsoft Defender](https://support.microsoft.com/en-us/windows/experience/scan-an-item-with-windows-security) under **Show more options** if needed.
2. Open the verified file as a regular user. If [SmartScreen](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/publish-first-app#step-6-handle-smartscreen-for-new-apps) only warns that the publisher is unrecognized, choose **More info** and check the filename. Only choose **Run anyway** if offered for a trusted copy with a clean scan. Stop if [Smart App Control](https://support.microsoft.com/en-us/windows/security/threat-malware-protection/smart-app-control-frequently-asked-questions) blocks it.
3. Use the notification area icon to select a companion, enable sound, pause or quit.

### Linux

Use a terminal in the download folder in an X11 session. Run as your normal user.

```sh
chmod u+x pointerkin-linux-x64
./pointerkin-linux-x64
```

Requires X11, Xext, Xi, Xrandr, Xft, Xfixes and a system sans-serif font. Hiding the arrow requires XFixes 4 or later. Native Wayland tracking is unsupported. Optional audio uses `libpulse-simple.so.0` with PulseAudio or a compatible PipeWire server.

Click a portrait or press **1** Maple, **2** Ink, **3** Pearl, **4** Mist, **5** Chai or **6** Fern in the control window. Use **F1 to F6** for actions, **F7 to F9** for size, **M** for sound, **Space** to pause and **Q** to quit. Minimize the controls to keep the companion on screen.

### macOS

Choose **macOS** to see which file is available. If the release contains a tested `pointerkin-macos-universal.dmg`, open the verified disk image and drag Pointerkin to Applications.

If only `pointerkin-macos.command` is available, it builds the app locally. This route has not been tested on macOS. Install [Apple Command Line Tools](https://developer.apple.com/documentation/xcode/installing-the-command-line-tools) with `xcode-select --install` if needed. Verify the checksum and review the script before running it in Terminal from your download folder.

```sh
sh pointerkin-macos.command
```

The builder includes the Mac sources and icons. It runs `make macos` in a new folder beside the download and reveals `Pointerkin.app` in Finder. Move the app to Applications, open it and use the menu bar icon to change companions or quit.

From a checkout, use `make macos` and `open build/Pointerkin.app`. Run `make test-macos` in a graphical session before creating the disk image with `make dmg`.

The preview has no Developer ID signature or Apple notarization. For an unverified developer warning on a trusted build, see [Apple’s guidance](https://support.apple.com/en-us/102445) on **System Settings** → **Privacy & Security** → **Open Anyway**.

## Gestures

Select a portrait to switch companions. In the browser, select any example to replay it. The playground hides the pointer only inside the active play area.

| Mouse                  | Touch in the full screen playground | Reaction                        |
| ---------------------- | ----------------------------------- | ------------------------------- |
| Move slowly or quickly | Drag slowly or quickly              | Walk or run in eight directions |
| Left click             | Tap                                 | Left paw                        |
| Right click            | Long press                          | Right paw                       |
| Middle click           | Three fingers                       | Both paws                       |
| Scroll the wheel       | Two fingers                         | Curl up and roll                |
| Shake gently           | Change direction gently             | Turn with hearts                |
| Shake hard             | Change direction quickly            | Spin, fall and recover          |
| Stop moving            | Lift your fingers                   | Sit, curl up and sleep          |
| Move again             | Drag again                          | Wake and stretch                |

On the landing page the wheel scrolls the page. Choose **Try playground** to use the wheel for rolls. Select **Volume** to hear a meow or Fern’s two yips. Use **M** to mute and **Space** to pause while the playground has focus. With reduced motion enabled, press Play to start.

Desktop sound starts muted. Windows checks volume keys, Linux reacts to volume keys delivered to its focused controls and macOS listens for output volume or mute changes.

## Performance

One Linux X11 preview run per companion on Ubuntu 24.04 x64 with Xvfb, a 72 px overlay and sound off. The test sampled 12 seconds asleep and 12 seconds moving with clicks and scrolling. CPU percentages use one core.

| Measurement                      |      Ink |     Fern |
| -------------------------------- | -------: | -------: |
| Median resident memory in motion | 6.44 MiB | 6.47 MiB |
| CPU asleep                       |    0.33% |    0.42% |
| CPU in motion                    |    3.25% |    3.25% |
| Median response                  |  8.35 ms |  9.25 ms |
| 95th percentile response         | 15.42 ms | 16.26 ms |
| Window updates in 12 seconds     |      720 |      720 |
| Longest gap between updates      | 19.63 ms | 17.56 ms |

Response measures the time from a simulated pointer move to the first overlay window movement across 20 trials per companion. Display latency and compositor work are outside this measurement. Results vary by hardware and platform.

## Privacy

Pointerkin processes pointer position, mouse buttons and wheel events in memory. The desktop app has no telemetry, network client, startup registration or saved pointer history. It does not inspect documents, window titles, clipboard contents or screenshots. Pause hides the companion and stops pointer monitoring. Quit ends the process.

The playground uses local fonts, artwork and code. Pointer movement and audio stay in the browser. The preview server checks the latest public GitHub release at most once every five minutes. It sends no visitor details to GitHub. The total sums GitHub’s download counts for the desktop files in that release, including the Mac builder. Repeat downloads can count again. The total cannot establish how many people installed the app.

Pointerkin sets no tracking cookies, stores no browser fingerprints and keeps no access logs. Hosting providers receive web requests and GitHub handles requests for release files.

## Verify a download

Obtain `SHA256SUMS` from a trusted release. A checksum checks integrity but cannot establish authorship or safety.

In Windows PowerShell from the download folder

```powershell
$file = 'pointerkin-windows-x64.exe'
$hash = (Get-FileHash -Algorithm SHA256 $file -ErrorAction Stop).Hash
if ((Get-Content .\SHA256SUMS -ErrorAction Stop) -notcontains "$hash  $file") { throw 'Checksum mismatch' }
```

On Linux or macOS run the matching command and look for the filename followed by `OK`

```sh
grep '  pointerkin-linux-x64$' SHA256SUMS | sha256sum --check
grep '  pointerkin-macos\.command$' SHA256SUMS | shasum -a 256 --check
grep '  pointerkin-macos-universal\.dmg$' SHA256SUMS | shasum -a 256 --check
```

For an optional local scan, use ClamAV with current definitions, for example `clamscan --infected pointerkin-linux-x64`. No third-party file upload is required.

## Build and test

The native builds use a C11 compiler and system libraries. The browser module uses Clang with the WebAssembly target and LLD. Start in a clean checkout.

```sh
# Ubuntu 24.04
sudo apt-get install build-essential pkg-config libx11-dev libxext-dev libxi-dev libxrandr-dev libxft-dev libxfixes-dev clang-18 lld-18 gcc-mingw-w64-x86-64 xvfb xauth x11-utils xdotool fonts-dejavu-core python3
make test linux windows web
xvfb-run -a timeout 15 tests/x11.sh
python3 tests/downloads.py
make serve
```

Open [the playground](http://127.0.0.1:8080/#playground) or [start with Fern](http://127.0.0.1:8080/?pet=fern#playground). To share a different companion, replace `fern` with its name.

To prepare local release files, run `python3 tools/package.py` in a clean Git checkout on x64 Linux. It forces fresh builds, validates file formats and writes binaries, the Mac builder, the license and checksums to `build/downloads/` outside the web root. Run `node tests/web.cjs` with Node 22 or newer to check the platform file formats, hashes, web assets and renderer.

`make windows` uses MinGW-w64. In an MSYS2 MinGW shell with GCC, binutils and Make, use `make windows WIN_CC=gcc WINDRES=windres`. Override `WASM_CC` to choose another Clang installation.

## Contributing

- Gesture timing lives in `core/kin.c`, rendering in `core/art.c` and sound in `core/sound.c`. The desktop hosts live in `desktop/` and the playground in `web/`.
- Keep character artwork original. Test the smallest cursor size, all directions and interruptions when changing animation. For desktop changes, check click-through, pause, monitor changes and exit on the affected platform.
- Run `make test` and the affected builds. Format C and Objective-C with clang-format and web files with Prettier. Include the tested OS, reproduction steps and relevant screenshots in a pull request.
- The [verification workflow](.github/workflows/verify.yml) checks X11, Windows and macOS. It assembles individual files in the internal `release-files` artifact after the native jobs succeed. It does not publish releases. For an approved release, attach the verified files individually with `LICENSE` and `SHA256SUMS` to the same GitHub release. The site only enables links for published files when the release includes checksums.

## Credits and license

[Cat Cursor](https://cat-cursor-xi.vercel.app/) by [@bitan_builds](https://x.com/bitan_builds) inspired the cursor companion and the gesture guide. [Dotkin](https://github.com/Abinanthan-CG/dotkin) by [Abinanthan-CG](https://github.com/Abinanthan-CG) inspired the blue grey coat and the illustrated introduction.

Pointerkin’s code and original character artwork are [MIT licensed](LICENSE). No artwork or code from either reference is bundled. The Pointerkin wordmark and landing page illustration were made with OpenAI image generation. The [GitHub mark](https://brand.github.com/foundations/logo) belongs to GitHub. The bundled fonts have separate licenses for [DM Sans](web/OFL-DMSans.txt) and [Fredoka](web/OFL-Fredoka.txt).
