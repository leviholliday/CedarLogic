<!--
DRAFT. The notes for the v4.2 release page in leviholliday/CedarLogic-Releases, for Mac,
Windows and Linux. At version-bump time copy to docs/RELEASE-4.2-public-notes.md (go-list step 5).
The Windows and Linux update prompt shows the first four points (first sentence, 140
characters), the website's What's New the first eight: keep the order.
-->
# CedarLogic 4.2

An update for **Mac, Windows and Linux**: your own colours for wires, gates and labels, a NAND-only challenge and a handier side panel. If you already have CedarLogic, it will offer this update by itself (or use Check for Updates).

## New

- **Pick your own wire colours, for light and dark mode, with a colour-blind-friendly set.** It's in Settings › Appearance, and the set uses Okabe and Ito's published colours.
- **Give gates and labels colours of their own, saved in the circuit.** Right-click a part and choose Colour. Older versions still open the file, just without the colours.
- **NAND only or NOR only: build every other gate yourself.** Choose it in View › Side Panel, then save what you build as parts. New NAND and NOR exercises are in File › New from Template.
- **Search Commands finds any menu command as you type.** Help › Search Commands (Ctrl+K, or ⌘K on the Mac).
- **Sort the side panel, reorder its categories or put it on the right.** It's in View › Side Panel. On Linux you can now drag its edge to make it wider, as on Windows.
- **Help › Release Notes opens what changed in your version**, and What's New shows once after the update, with buttons to try things.
- **Windows: the app and its installer are now signed**, so Windows can check they're really CedarLogic's.
- **Windows and Linux: the update question now says what the update does.** You'll see it from the next update on.

## Fixed

- **Tidy Up's preview is no longer saved, or lost, without you knowing.** Saving or closing keeps it first as an undo step.
- **Copied and exported pictures have lines you can see** at 2x and larger.
- **A wire between two pins on the same spot no longer comes loose** when Straighten or a damaged file redraws it.
- **Better with a keyboard and a screen reader**, including Settings, part colours and the side panel.
- **Windows and Linux: going back to an older version no longer wipes newer settings.**
- **Mac: if a Classroom or Sync action goes wrong, the window says so** instead of waiting for ever.

## Changed

- **If you don't share usage stats, CedarLogic asks once more after an update.** Nothing changes unless you say yes.

Thank you to everyone who sends ideas: most of this release came from one person's feedback.

## Install

**Mac** (macOS 14 Sonoma or newer, Apple silicon)

```
brew install --cask leviholliday/tap/cedarlogic
```

Or download `CedarLogic-4.2-Mac.dmg` below and drag CedarLogic to Applications. The first time you open it, macOS may say it can't check the app: open System Settings › Privacy & Security, scroll down and click **Open Anyway**. You only do this once.

**Windows** (Windows 10 or 11, 64-bit)

```
irm https://cedarlogic.netlify.app/install.ps1 | iex
```

Or with Scoop:

```
scoop bucket add cedarlogic https://github.com/leviholliday/scoop-cedarlogic
scoop install cedarlogic/cedarlogic
```

Or download the installer below: `CedarLogic-4.2-Windows-Setup-x64.exe` for most PCs, `-ARM64.exe` for Windows on ARM. It's signed, but Windows may still say "Windows protected your PC" while the signature is new: click **More info**, then **Run anyway**. The `.zip` files run without installing. No administrator is needed.

**Linux** (Ubuntu 22.04, Debian 12, Raspberry Pi OS Bookworm 64-bit on a Pi 4 or 5, Fedora 36, or newer)

```
curl -fsSL https://cedarlogic.netlify.app/install.sh | sh
```

On Ubuntu, Debian, Mint, Zorin and Raspberry Pi OS it installs the .deb with apt; on Fedora and the rest it puts the AppImage in your home folder. Or download `cedarlogic_4.2_amd64.deb` (PCs) or `cedarlogic_4.2_arm64.deb` (Raspberry Pi), or an AppImage (`x86_64` or `aarch64`) below.

Every installer checks CedarLogic's signature before it installs anything. `SHA256SUMS` and its `.sig` below list every file.

## Questions, bugs, ideas

Use **Help › Send Feedback** in the app, or write to **cedarlogic@proton.me**. More at [cedarlogic.netlify.app](https://cedarlogic.netlify.app). Earlier releases and their notes are on the [releases page](https://github.com/leviholliday/CedarLogic-Releases/releases).
