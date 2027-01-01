<!--
DRAFT. The three Mac betas after 4.1.3 (build 1849), prepared 2026-12-27, NOT published.
Publish each only after the owner has tested the one before (4.1.3 build 1849 first).
-->
# Mac betas 4.1.4, 4.1.5 and 4.1.6

Each is one change for Mac testers, built on the one before. They replace the plan in
RELEASE-4.2.md section 1 (betas from main's merge commits), which would have left out the
4.1.3 wire colour repair and the later fixes to each feature.

| Beta | Branch (on `private`) | Commit | Build | What's new | Notes |
|---|---|---|---|---|---|
| 4.1.4 | `rel/mac-4.1.4` | `6aa75128` | 1869 | gate and label colours | `notes-mac-4.1.4.md` |
| 4.1.5 | `rel/mac-4.1.5` | `438ee7b3` | 1874 | side panel options | `notes-mac-4.1.5.md` |
| 4.1.6 | `rel/mac-4.1.6` | `60f70bc8` | 1879 | NAND only / NOR only | `notes-mac-4.1.6.md` |

All three are above 4.1.3's 1849 and below main's count (1941 on 2026-12-27), so 4.2 from
main still beats them.

## What each branch holds

- **4.1.4** = `rel/mac-4.1.3-fix` (4.1.3 build 1849: 32401936 + the wire colour repair
  76ca6ea0 and ae621987) + PR #55 merged whole (c3ce3e59; its base is 32401936, so nothing
  else comes with it) + 5a7abaed (#69: Custom… and Settings' wire colours keep to their own)
  + the part colour hunks of 7d7a073b (#66: swatch names, the Colour group, a 4.5:1 colour
  name) + Info.plist 4.1.4.
- **4.1.5** = 4.1.4 + the Mac and core parts of PR #58 (`cherry-pick -m1 4f210f18`, as one
  commit) + 44e43738 (#65: the tour says which side the panel is on) + 92378e20 (#69: the
  launch self-test reads the panel's side) + the side panel hunks of 7d7a073b (#66) +
  Info.plist 4.1.5.
- **4.1.6** = 4.1.5 + the Mac and core parts of PR #59 (`cherry-pick -m1 b9167dcc`, as one
  commit) + c695c44b's Mac half (#69: the tour shows all parts with NAND Only on, then puts
  it back) + the rest of 7d7a073b (#66: the NAND note's contrast and names, `--a11y-check`)
  + 3c56783a (#69: Show All Parts no longer leaves the hand pointer stuck) + Info.plist 4.1.6.

At 4.1.6 the feature files (CLSidePanel, PartColors, Welcome, RenderSidePanel, QuickAddView,
CircuitDocument, Library.cpp) match main, apart from main's non-feature changes (Help >
Release Notes from #61, ApiGuard from #63).

**Left out on purpose** (they reach the Mac in 4.2, from main):
- PRs #58 and #59's **Windows and Linux halves** and their CI. They sit on PR #57 (Windows
  and Linux Search Commands), which no Mac beta carries, so cherry-picking them conflicted in
  about 30 Windows and Linux files. No Mac file depends on #57. These branches' Windows and
  Linux code stays at 4.1.3 + #55; nothing for Windows or Linux is released from them.
- Search Commands on the Mac (⌘K, `mac/App/CommandSearch.swift`): added after these betas, from main.
- cc482cfd (#68: names every Settings control for VoiceOver, darker hints). It's
  Settings-wide, not one feature's fix.
- The Windows- and Linux-only fixes in #65, #68 and #69.

## Checks run (2026-12-27)

Each on its own `CLEAN=1 mac/build.sh` build, one check after another, with no other
CedarLogic checks running. All passed; the binary's sha was the same before and after.

| Beta | Binary sha-256 (first 16) | session-check 2000 1 2 | launch-selftest | Feature checks |
|---|---|---|---|---|
| 4.1.4 | `cb79ab47ccd03d7c` | seeds 1, 2 pass | 57/57 | `--render-wire-colors` (migration cases), `part_colors_check`, `--render-part-colors` |
| 4.1.5 | `9e2f2bf7c25f41bd` | seeds 1, 2 pass | 57/57 | the 4.1.4 ones + `palette_order_check`, `--render-side-panel` |
| 4.1.6 | `77c2cee6fe7e408c` | seeds 1, 2 pass | 57/57 | the 4.1.5 ones + `--a11y-check` |

DMGs, made with dmgbuild from those tested apps (volume "CedarLogic Install"), are at
`<worktree>/mac/build/CedarLogic-<v>-Mac.dmg`. Not done: the FOCUS=1 on-screen gate (needs
the owner's screen).

## Publish (only when the owner says go; one beta at a time)

Run from the beta's own worktree, with nothing under `mac/` changed since the build (the
stamp would get "+"). `sign_update` comes from the main checkout. Dry run first and read it.
The DMGs are already made from the tested apps.

```bash
V=4.1.4                                            # then 4.1.5, then 4.1.6
CL="/Users/leviholliday/Coding Projects/2026/Cedarlogic"
WT="$CL/.claude/worktrees/mac-betas-${V//./}"      # mac-betas-414 / -415 / -416
NOTES="$CL/.claude/worktrees/mac-betas-docs/docs/release-4.2-drafts/notes-mac-$V.md"
APP="$WT/mac/build/CedarLogic.app"
DMG="$WT/mac/build/CedarLogic-$V-Mac.dmg"
export PATH="$CL/build/_deps/sparkle-native-2.10.1/bin:$PATH"
cd "$WT"

# 0. the tested app is the one you publish (compare with the table above / the sha below)
/usr/libexec/PlistBuddy -c "Print CFBundleGetInfoString" "$APP/Contents/Info.plist"
shasum -a 256 "$APP/Contents/MacOS/CedarLogic" | cut -c1-16

# 1. the release, titled like earlier betas
gh release create v$V -R leviholliday/CedarLogic-Releases --prerelease \
  --title "CedarLogic for Mac $V (beta)" --notes-file "$NOTES"

# 2. the feed (beta testers only): dry run, read it, then for real
scripts/publish-update.sh beta $V --native "$APP" --no-ci --notes "$NOTES" --dry-run
scripts/publish-update.sh beta $V --native "$APP" --no-ci --notes "$NOTES"

# 3. the DMG
gh release upload v$V "$DMG" -R leviholliday/CedarLogic-Releases

# 4. check: one item for this build in the beta feed; v4.1.1 still Latest
gh api repos/leviholliday/CedarLogic-Releases/contents/appcast-native-beta.xml -q .content \
  | base64 -d | grep -c "$(/usr/libexec/PlistBuddy -c 'Print CFBundleVersion' "$APP/Contents/Info.plist")"
gh release list -R leviholliday/CedarLogic-Releases -L 3
```

Then check the item's edSignature against the app's SUPublicEDKey (CryptoKit, as in
native-app-release.md) and that the zip's binary is the tested one.

If a worktree is gone: `git worktree add "$WT" private/rel/mac-$V`, `CLEAN=1 mac/build.sh`,
then session-check and launch-selftest again (a new build is an untested build), and make the
DMG again from it:
`~/src/dmgvenv/bin/dmgbuild -s mac/dmg-settings.py -D app="$APP" "CedarLogic Install" "$DMG"`.
