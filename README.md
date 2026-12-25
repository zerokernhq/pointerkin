<p align="center">
  <a href="https://pointerkin.zerokernhq.tech/#playground"><img src=".github/chase.png" width="720" alt="Pointerkin preview showing Ink chasing a golden dot, trading paw taps with Fern and rolling back"></a>
</p>

<p align="center">
  <strong>Five cats and a fox for your cursor</strong><br>
  Click for a swat or scroll for a roll
</p>

<p align="center">
  <a href="https://pointerkin.zerokernhq.tech/?pet=ink#playground"><img src=".github/companions/ink.png" width="96" alt="Play with Ink the black cat"></a>
  <a href="https://pointerkin.zerokernhq.tech/?pet=maple#playground"><img src=".github/companions/maple.png" width="96" alt="Play with Maple the orange tabby"></a>
  <a href="https://pointerkin.zerokernhq.tech/?pet=pearl#playground"><img src=".github/companions/pearl.png" width="96" alt="Play with Pearl the white cat"></a>
  <a href="https://pointerkin.zerokernhq.tech/?pet=mist#playground"><img src=".github/companions/mist.png" width="96" alt="Play with Mist the blue grey cat"></a>
  <a href="https://pointerkin.zerokernhq.tech/?pet=chai#playground"><img src=".github/companions/chai.png" width="96" alt="Play with Chai the seal point cat"></a>
  <a href="https://pointerkin.zerokernhq.tech/?pet=fern#playground"><img src=".github/companions/fern.png" width="96" alt="Play with Fern the red fox"></a>
</p>

<p align="center">Pick a pet to open the <a href="https://pointerkin.zerokernhq.tech/#playground">playground</a></p>

## Choose your build

| Download                                                                                                      | System                                      |
| ------------------------------------------------------------------------------------------------------------- | ------------------------------------------- |
| [Windows EXE](https://github.com/zerokernhq/pointerkin/releases/latest/download/pointerkin-windows-x64.exe)   | Windows 10 version 1703 or later · x64      |
| [macOS DMG](https://github.com/zerokernhq/pointerkin/releases/latest/download/pointerkin-macos-universal.dmg) | macOS 11 or later · Apple silicon and Intel |
| [Linux binary](https://github.com/zerokernhq/pointerkin/releases/latest/download/pointerkin-linux-x64)        | x64 · X11 only                              |

These downloads are unsigned and distributed outside the app stores. The Mac app is not notarized.

<details>
<summary><strong>Verify your download and open the app</strong></summary>

Save [SHA256SUMS](https://github.com/zerokernhq/pointerkin/releases/latest/download/SHA256SUMS) beside your download. Run the matching check in that folder. Stop on a mismatch, damage warning, policy block or threat alert. Keep security protections enabled.

**Windows** · Compare the PowerShell result with the EXE entry in `SHA256SUMS`

```powershell
Get-FileHash .\pointerkin-windows-x64.exe -Algorithm SHA256
```

[Scan with Defender](https://support.microsoft.com/en-us/windows/experience/scan-an-item-with-windows-security) before opening. If SmartScreen only warns about an unknown publisher, use **More info** to check the filename. Choose **Run anyway** only for a trusted, verified copy with a clean scan.

**macOS** · Check for `OK`, then open the DMG and drag Pointerkin to Applications

```sh
grep '  pointerkin-macos-universal\.dmg$' SHA256SUMS | shasum -a 256 --check
```

For an unverified developer warning, follow [Apple’s instructions](https://support.apple.com/en-us/102445).

**Linux** · Verify and launch in an X11 session

```sh
grep '  pointerkin-linux-x64$' SHA256SUMS | sha256sum --check &&
  chmod u+x pointerkin-linux-x64 && ./pointerkin-linux-x64
```

</details>

Your companion follows the pointer while clicks and drags pass through. To see the arrow too, select **Show pointer** in the tray or menu bar, or press **P** in the Linux controls.

The desktop app runs offline without telemetry or pointer history.

[Performance](https://pointerkin.zerokernhq.tech/#performance) · [Build and contribute](AGENTS.md) · [MIT license](LICENSE) · A [ZeroKernHQ](https://zerokernhq.tech/) product

## Credits

Inspired by [Cat Cursor](https://cat-cursor-xi.vercel.app/) from [@bitan_builds](https://x.com/bitan_builds) and [Dotkin](https://github.com/Abinanthan-CG/dotkin) from [Abinanthan-CG](https://github.com/Abinanthan-CG). The animations use Pointerkin’s own renderer and artwork.

<details>
<summary>Artwork and font licenses</summary>

The wordmark and landing page illustration were made with OpenAI image generation. The [GitHub mark](https://brand.github.com/foundations/logo) belongs to GitHub. See the licenses for [DM Sans](web/OFL-DMSans.txt) and [Fredoka](web/OFL-Fredoka.txt).

</details>
