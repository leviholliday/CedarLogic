#!/bin/bash
# Push a CedarLogic for Mac update to testers' apps: they get it from inside
# the app (CedarLogic > Check for Updates..., in the app menu, or the
# automatic daily check). No reinstalling.
#
#   scripts/publish-update.sh beta   4.0.1 --native APP   beta testers only
#   scripts/publish-update.sh normal 4.0.1 --native APP   everyone (beta testers too)
#   scripts/publish-update.sh promote 4.0.1   a beta that's settled -> everyone,
#                                             same files, nothing rebuilt
#
# Options (before or after the version):
#   --native APP      the Mac app (e.g. "<abs>/mac/build/CedarLogic.app");
#                     needed for beta and normal
#   --notes FILE      what's new, in Markdown (shown in the update window)
#   --no-ci           accepted and ignored (nothing is downloaded from CI any
#                     more; release-day.sh still passes it)
#   --dry-run         build the feeds and show them, publish nothing
#
# The Windows and Linux apps don't update from these feeds: they take the
# signed files on the GitHub release (scripts/release-assets.sh, release-day
# step 4). The old wx app's builds (its DMG, Windows installer and Linux
# AppImages) aren't published or signed here any more: its feed,
# appcast.xml, never had an item, and the wx app is retired.
#
# What it does:
#   1. zips the app into dist/<version>/CedarLogic-Native-<version>-mac.zip
#   2. signs the zip with the update key in your keychain (Sparkle's
#      sign_update, account "cedarlogic")
#   3. makes (or adds to) the GitHub release v<version> in the releases repo,
#      a pre-release when it's a beta
#   4. adds the build to the feeds there and pushes:
#        appcast-native.xml / appcast-native-beta.xml
#      Beta feeds carry everything; normal feeds only what's been released
#      to everyone.
#
# Every build must be newer than what testers have (the build number is the
# commit count), so commit first, build the Mac app, then run this.

set -euo pipefail

REPO="${RELEASES_REPO:-leviholliday/CedarLogic-Releases}"
KEY_ACCOUNT="${KEY_ACCOUNT:-cedarlogic}"

die() { echo "publish-update: $*" >&2; exit 1; }
usage() { sed -n '2,19p' "$0" | sed 's/^# \{0,1\}//'; exit 1; }

MODE="${1:-}"; shift || true
case "$MODE" in beta|normal|promote) ;; *) usage ;; esac

VERSION="" NOTES="" NATIVE="" DRY=0
while [ $# -gt 0 ]; do
    case "$1" in
        --notes) NOTES="$2"; shift 2 ;;
        --native) NATIVE="$2"; shift 2 ;;
        --no-ci) shift ;;   # (nothing comes from CI any more)
        --dry-run) DRY=1; shift ;;
        -h|--help) usage ;;
        -*) die "unknown option $1" ;;
        *) [ -z "$VERSION" ] || die "two versions given"; VERSION="${1#v}"; shift ;;
    esac
done
[[ "$VERSION" =~ ^[0-9]+(\.[0-9]+){1,3}$ ]] || die "give a version like 4.0.1 (numbers only; the channel says whether it's a beta)"
TAG="v$VERSION"
# Only the Mac app is published here (see the top): beta and normal need it.
[ "$MODE" = promote ] || [ -n "$NATIVE" ] || die "give the Mac app: --native \"<abs>/mac/build/CedarLogic.app\" (the old wx builds aren't published any more)"

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

# ---- the releases repo, where the feeds live ---------------------------------
gh repo clone "$REPO" "$WORK/releases" -- --depth 1 -q || die "could not clone $REPO"

if [ "$MODE" = promote ]; then
    python3 "$ROOT/scripts/appcast.py" promote "$WORK/releases" "$VERSION"
    if [ "$DRY" = 1 ]; then
        (cd "$WORK/releases" && git --no-pager diff); exit 0
    fi
    gh release edit "$TAG" -R "$REPO" --prerelease=false --latest \
        --title "CedarLogic $VERSION" >/dev/null
    (cd "$WORK/releases" && git add -A && git commit -qm "Release $VERSION to everyone" && git push -q)
    echo "CedarLogic $VERSION is now offered to everyone."
    exit 0
fi

# ---- 1. collect ----------------------------------------------------------------
DIST="$ROOT/dist/$VERSION"
mkdir -p "$DIST"

CHECK_MENU="CedarLogic > Check for Updates…"

[ -d "$NATIVE" ] || die "no app at $NATIVE"
# The app counts its own builds (CFBundleVersion = commit count, set by
# mac/build.sh); Sparkle compares that, so it goes in the feed.
NATIVE_BUILD=$(/usr/libexec/PlistBuddy -c "Print CFBundleVersion" "$NATIVE/Contents/Info.plist")
NATIVE_SHORT=$(/usr/libexec/PlistBuddy -c "Print CFBundleShortVersionString" "$NATIVE/Contents/Info.plist")
NATIVE_ZIP="$DIST/CedarLogic-Native-$VERSION-mac.zip"
rm -f "$NATIVE_ZIP"
ditto -c -k --sequesterRsrc --keepParent "$NATIVE" "$NATIVE_ZIP"

# Only the zip just made is signed and published: anything else in
# dist/<version> (an old wx DMG or installer left there) is left alone.
for f in "$DIST"/*; do
    [ "$f" = "$NATIVE_ZIP" ] || echo "note: ignoring $(basename "$f") (only the Mac app's zip is published)"
done
FILES=("$NATIVE_ZIP")

# ---- 2. sign ---------------------------------------------------------------------
SIGN=""
for c in "$ROOT/build/_deps/sparkle-src/bin/sign_update" \
         "$ROOT/../../../build/_deps/sparkle-src/bin/sign_update" \
         "$(command -v sign_update || true)"; do
    [ -x "$c" ] && { SIGN="$c"; break; }
done
[ -n "$SIGN" ] || die "Sparkle's sign_update not found (put Sparkle's bin folder on PATH, or run from a worktree under .claude/worktrees/ of a checkout whose build/_deps has it)"

MANIFEST="$WORK/manifest.tsv"   # file  os  arch  signature  sha256  length  version  shortVersion
: > "$MANIFEST"
for f in "${FILES[@]}"; do
    name=$(basename "$f"); len=$(stat -f%z "$f"); os=native arch="" sha=""
    out=$("$SIGN" --account "$KEY_ACCOUNT" "$f") || die "signing $name failed (is the key in your keychain?)"
    sig=$(echo "$out" | sed -n 's/.*sparkle:edSignature="\([^"]*\)".*/\1/p')
    [ -n "$sig" ] || die "no signature for $name: $out"
    fv="$NATIVE_BUILD" fs="$NATIVE_SHORT (build $NATIVE_BUILD)"
    printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$name" "$os" "$arch" "$sig" "$sha" "$len" "$fv" "$fs" >> "$MANIFEST"
    echo "ready: $name ($os${arch:+ $arch})"
done

# ---- 4. feeds (built before uploading, so a mistake stops everything) -----------
python3 "$ROOT/scripts/appcast.py" add "$WORK/releases" "$VERSION" "$MODE" \
    "https://github.com/$REPO/releases/download/$TAG" "$MANIFEST" "${NOTES:-}"

if [ "$DRY" = 1 ]; then
    (cd "$WORK/releases" && git --no-pager diff --stat && git --no-pager diff)
    echo "dry run: nothing published"
    exit 0
fi

# ---- 3. release ---------------------------------------------------------------------
if gh release view "$TAG" -R "$REPO" >/dev/null 2>&1; then
    echo "adding to existing release $TAG"
else
    TITLE="CedarLogic $VERSION"; FLAGS=()
    if [ "$MODE" = beta ]; then TITLE="$TITLE beta"; FLAGS+=(--prerelease); fi
    if [ -n "$NOTES" ]; then FLAGS+=(--notes-file "$NOTES"); else FLAGS+=(--notes "Update $VERSION. Get it from inside CedarLogic: $CHECK_MENU."); fi
    gh release create "$TAG" -R "$REPO" --title "$TITLE" "${FLAGS[@]}"
fi
UPLOAD=()
while IFS=$'\t' read -r name _; do UPLOAD+=("$DIST/$name"); done < "$MANIFEST"
gh release upload "$TAG" -R "$REPO" --clobber "${UPLOAD[@]}"

(cd "$WORK/releases" && git add -A && git commit -qm "Publish $VERSION ($MODE)" && git push -q)
echo
echo "Published CedarLogic $VERSION to $( [ "$MODE" = beta ] && echo "beta testers" || echo everyone )."
echo "Testers get it at their next check (daily), or right away with $CHECK_MENU."
