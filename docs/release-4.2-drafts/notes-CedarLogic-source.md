<!--
DRAFT. The "Latest" pointer release in the source repo (no files), made after v4.2 is out:
  sed '/^<!--$/,/^-->$/d' this-file > /tmp/src-notes.md
  gh release create v4.2 --repo leviholliday/CedarLogic --target <release commit> --latest --title "CedarLogic 4.2" --notes-file /tmp/src-notes.md
-->
**CedarLogic 4.2** for Mac, Windows and Linux. This repository holds the source code; this tag marks the exact commit 4.2 was built from.

**Downloads and release notes:** https://github.com/leviholliday/CedarLogic-Releases/releases/latest

Easiest installs:

- **Mac:** `brew install --cask leviholliday/tap/cedarlogic`
- **Windows:** `irm https://cedarlogic.netlify.app/install.ps1 | iex` in PowerShell
- **Linux and Raspberry Pi:** `curl -fsSL https://cedarlogic.netlify.app/install.sh | sh`

Website: https://cedarlogic.netlify.app
