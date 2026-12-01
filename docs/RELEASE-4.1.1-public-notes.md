<!--
The notes for the v4.1.1 release page in leviholliday/CedarLogic-Releases, for
Mac, Windows and Linux (go-list step 5: scripts/release-assets.sh sets them,
without this comment), and for the Mac's update window.

-->
# CedarLogic 4.1.1

An update for **Mac, Windows and Linux** that makes Tidy Up and Straighten draw neater circuits, and fixes two wire bugs. If you already have CedarLogic, it will offer this update by itself (or use Check for Updates).

## Better

**Tidy Up, keep rough layout**
- Wires no longer loop round displays, keypads and blocks.
- A part dropped on top of another goes back beside it, and labels stacked beside a part return to pin order.
- Crowded parts are moved apart just enough for the wires between them.

**Tidy Up, full rearrange**
- Captions stay with the part they label.
- Parts drawn turned round are laid out right to left, as drawn.
- Separate groups are stacked instead of being laid out in one long strip, and labels sit next to what drives them.

**Straighten**
- Fewer staircases and doubled-back branches.
- A wire through a busy group goes straight through it instead of round the outside.

## Fixed

- **A wire no longer falls into two pieces** when you drag a bend of it onto the line of the wire on either side.
- **Undo after Tidy Up puts every wire back on its pins.** Connect Nearby, Disconnect or picking parts up while Tidy Up's preview was still showing could leave a wire off its pin after two Undos.

If a circuit comes out worse than before, please send it with Help › Send Feedback.

## Install

**Mac** (macOS 14 Sonoma or newer, Apple silicon)

```
brew install --cask leviholliday/tap/cedarlogic
```

Or download `CedarLogic-4.1.1-Mac.dmg` below and drag CedarLogic to Applications. The first time you open it, macOS may say it can't check the app: open System Settings › Privacy & Security, scroll down and click **Open Anyway**. You only do this once.

**Windows** (Windows 10 or 11, 64-bit)

```
irm https://cedarlogic.netlify.app/install.ps1 | iex
```

Or with Scoop:

```
scoop bucket add cedarlogic https://github.com/leviholliday/scoop-cedarlogic
scoop install cedarlogic/cedarlogic
```

Or download the installer below: `CedarLogic-4.1.1-Windows-Setup-x64.exe` for most PCs, `-ARM64.exe` for Windows on ARM. If Windows says "Windows protected your PC", click **More info**, then **Run anyway**. The `.zip` files run without installing. No administrator is needed.

**Linux** (Ubuntu 22.04, Debian 12, Raspberry Pi OS Bookworm 64-bit on a Pi 4 or 5, Fedora 36, or newer)

```
curl -fsSL https://cedarlogic.netlify.app/install.sh | sh
```

On Ubuntu, Debian, Mint, Zorin and Raspberry Pi OS it installs the .deb with apt; on Fedora and the rest it puts the AppImage in your home folder. Or download `cedarlogic_4.1.1_amd64.deb` (PCs) or `cedarlogic_4.1.1_arm64.deb` (Raspberry Pi), or an AppImage (`x86_64` or `aarch64`) below.

Every installer checks CedarLogic's signature before it installs anything. `SHA256SUMS` and its `.sig` below list every file.

## Questions, bugs, ideas

Use **Help › Send Feedback** in the app, or write to **cedarlogic@proton.me**. More at [cedarlogic.netlify.app](https://cedarlogic.netlify.app). Earlier releases and their notes are on the [releases page](https://github.com/leviholliday/CedarLogic-Releases/releases).
