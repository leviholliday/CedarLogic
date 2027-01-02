# Releasing CedarLogic 4.2

The full list is [`packaging/README.md`](../packaging/README.md), "Release day: the go-list",
run by `scripts/release-day.sh`. This page is what's particular to this release, with the
traps from 0.4.1, 4.1 and 4.1.1. **Nothing here happens without the owner saying so.**
Push only to `private`, never `origin`.

## The version number (owner's call)

Proposed: **4.2**. 4.1.1 was fixes and neater layouts; this adds features people will notice
(colours, NAND only, command search, side panel options), so it isn't a 4.1.x point release.
Nothing needs a bigger number: files stay at format version 3 and older apps open them.
It also sits above every beta (4.1.2, 4.1.3, ...). The apps' What's New screen has its own key,
"4.2" (`CL_WHATS_NEW_KEY`); the old tour's stays "0.4".

To pick another number, set `V` below and rename it in the drafts:
`sed -i '' 's/4\.2/X.Y/g' docs/release-4.2-drafts/*.md docs/RELEASE-4.2.md`
(then check `4\.2\.0` spots and the `#v4.2` anchor).

```bash
V=4.2
```

## 1. Mac betas, one change each

Each waits for the owner to have tested the one before. 4.1.3 is out (build 1849, the wire
colour repair, branch `rel/mac-4.1.3-fix`). Each later beta is the one before plus only its
own change and that change's later fixes (from #65, #66, #69), plus one commit bumping only
`mac/App/Info.plist`. They're built, checked and ready: what each holds, the check results
and the exact publish commands are in [`release-4.2-drafts/mac-betas.md`](release-4.2-drafts/mac-betas.md).

| Beta | What's new in it | Branch | Build number |
|---|---|---|---|
| 4.1.4 | gate and label colours | `rel/mac-4.1.4` | 1869 |
| 4.1.5 | side panel options | `rel/mac-4.1.5` | 1874 |
| 4.1.6 | NAND only / NOR only | `rel/mac-4.1.6` | 1879 |

The loader fix and Help > Release Notes are only in `main` (from `c04bcb46`): they reach the
Mac in the release build (step 3 below offers it to Beta testers first).

For each: `CLEAN=1 mac/build.sh`; `mac/Tools/session-check.sh 2000 1 2`, **then**
`mac/Tools/launch-selftest.sh` (one after the other, never at once, and not while another
session runs checks); dmgbuild on the tested app; `gh release create v<v> --prerelease
--title "CedarLogic for Mac <v> (beta)"` in CedarLogic-Releases; `scripts/publish-update.sh
beta <v> --native <app> --no-ci --notes <file>` (`--dry-run` first; `sign_update` is in the
main checkout's `build/_deps/sparkle-native-2.10.1/bin`); upload the DMG; check the feed has
one item for it with a valid signature.

## 2. Bump to 4.2 (one PR, after the Mac betas)

- `mac/App/Info.plist` (`4.2`)
- `linux/CMakeLists.txt`, `windows/CMakeLists.txt` (`4.2.0`)
- the `CL_VERSION` fallbacks in `linux/App/App.h`, `linux/App/CrashReports.cpp`,
  `windows/App/App.h`, `windows/App/CrashReports.cpp`
- `windows/installer/CedarLogic.iss`
- CHANGELOG: `[Unreleased]` becomes `[4.2] - <date>`
- `cp docs/release-4.2-drafts/notes-CedarLogic-Releases.md docs/RELEASE-4.2-public-notes.md`
- `SUPPORT.md`, if it names a version

Leave `CL_WHATS_NEW_KEY` ("4.2") and `CL_WHATS_NEW_TOUR_KEY` ("0.4") in `CedarWhatsNew.h` alone: changing
either shows What's New, or the full intro, again. If the release gets another number, change
`CL_WHATS_NEW_TITLE` there too. Merge and wait for `main` to be green. `C` is
that commit; its commit count must beat the newest build in the Mac beta feed.

## 3. One Windows beta and one Linux beta

After every Mac beta is tested. `C` must be `private/main`'s tip with CI green.

```bash
scripts/release-ci.sh --go --yes --no-sign --commit <C>   # both platforms; --yes is required
echo y | scripts/sign-preview.sh windows
echo y | scripts/sign-preview.sh linux
```

- Without `--yes`, `release-ci.sh` from an agent shell pushes nothing (it reads `/dev/tty`),
  yet a chained sign-preview still signs the **old** build.
- `sign-preview.sh` refuses `--yes` when CMake or the `.iss` changed (every version bump).
  Run `--check-only` first, read the recipe changes, then `echo y |`.

Then the owner tests (Search Commands, Wayland placement on a real Wayland desktop if
possible, side panel, colours). A fix means a new commit, a new `C` and a new pair of betas.

## 4. Release to everyone (only when the owner says so)

Work in a fresh worktree under `.claude/worktrees/`, detached at `C`.

**Before anything:**

1. **Full dry run**, and read the summary:
   `scripts/release-day.sh --dry-run --version $V --commit <C> --site <site checkout>`
2. **Always pass `--version $V`.** The script's default is still `0.4`, so a call without it
   works on the v0.4 release. (Steps 4 and 5 pass it on to `release-assets.sh` since PR #44;
   call that script by hand only with `--version $V`.)
3. A kept `.release-work/state` supplies an old commit: delete it or always pass `--commit`.
4. **Site `releases.json` first:** in the site checkout, set `mac.next` and both `release`
   channels to the 4.2 file names and URLs, locally, not pushed. `release-assets.sh` checks
   names against it.
5. `gh release create v$V -R leviholliday/CedarLogic-Releases --prerelease` (if no Mac beta
   made it).

**Steps**, one at a time: `scripts/release-day.sh --go --yes --version $V --commit <C> --only N`.

| N | What | Watch for |
|---|---|---|
| 0 | ready | tap, bucket and site checkouts present |
| 1 | CI builds | if `C` is the tested beta, the builds are already there and signed; else as in section 3 |
| 2 | Mac build | `DMGBUILD=~/src/dmgvenv/bin/dmgbuild`; then session-check and launch-selftest, one at a time. FOCUS=1 gate only with the screen idle and unlocked |
| 3 | Mac beta | `--mac-app`, `--mac-notes docs/release-4.2-drafts/notes-mac-update.md` |
| 4, 5 | files, notes | check the notes landed on v$V, not another release |
| 6 | sign | |
| 7 | promote | 12 files, full release, Latest |
| 8 | one-liners (owner) | before promote, `install.sh --version` skips pre-releases: use `CEDARLOGIC_TAG=v$V` |
| 9 | Homebrew | `git -C ~/src/homebrew-tap pull --rebase` **before** the push (other apps share the tap). `brew audit` reads the published tap: it fails on livecheck until pushed, and `$(brew --repo leviholliday/tap)` needs a `git pull` to see it. An untrusted tap needs `brew trust` (owner's choice; else style only) |
| 10 | Scoop | check no stray files (`.DS_Store`) went in |
| 11 | winget | **still pending**: microsoft/winget-pkgs#472090 (0.4.0) was open on 2026-12-27. Don't submit 4.2 until it merges; then `packaging/winget/bump.sh $V` and, later, the site's `release_day.py --winget` |
| 12 | Releases README | |
| 13 | manifests | commit the cask, Scoop and winget manifest changes in a PR to `private` |
| 14 | website | section 5 |
| 15 | checks | every `/get/` link; each app's Check for Updates; `python3 scripts/sync-live-check.py https://cedarlogic.netlify.app --production` in the site; clean-machine installs (owner) |

## 5. The website (with the owner there)

Ignore the PR numbers step 14 prints (old ones). **Merge site PR #4** (gate and label colours
in the web simulator, `cedarlogic-site`) as part of this release, then in the site's main
checkout:

```bash
gh pr merge 4 -R leviholliday/cedarlogic-site --merge && git pull
python3 scripts/release_day.py --brew --scoop --dry-run
python3 scripts/release_day.py --brew --scoop
python3 scripts/build_pages.py
python3 scripts/check_links.py --remote
node scripts/check-part-colors.mjs
npm run test:release-switches && npm run test:installers
git add -A && git commit -m "CedarLogic $V" && git push origin main    # the site's origin is its own private repo
npm run deploy
```

- `release_day.py` needs v$V already a full, signed release (step 7).
- From a fresh site worktree, `netlify deploy` creates a **new** site: deploy from the main
  checkout, or pass `--site 4021c3de-8c03-48e0-80dc-90fcb5faf0c8`. Check the live `sim.js?v=`.
- If you run `scripts/sync_installers.sh`, the site's `install.ps1` must stay byte-identical
  to the app repo's (it once added a second `/CHANNEL=normal`).
- What's New shows only the release's **first 8 points**; the Windows and Linux update prompt
  the **first 4** before `## Install` (from the next update on: 4.1.1 has no such prompt).
- The web app's router is unchanged since 4.1.1: no rebuild needed (check again if
  `CircuitEdits.cpp`, the router or layout files change before release).

## 6. After

- Source repo pointer release: `docs/release-4.2-drafts/notes-CedarLogic-source.md`.
- `message.json`: nothing to add for 4.2, the apps say it themselves (`docs/release-4.2-drafts/whats-new.md`).
  Drop the expired `whats-new-4-1-1`.
- Check both repos' descriptions and READMEs.
- Moza's thank-you: `docs/release-4.2-drafts/moza-email.md` (owner decides when).
