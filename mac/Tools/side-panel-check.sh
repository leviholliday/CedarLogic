#!/bin/bash
# The Mac side panel's options (View > Side Panel), checked and pictured off
# screen (App/RenderSidePanel.swift): sorts, category order, the panel on the
# right, Settings > Appearance, NAND only and NOR only.
#
#   mac/build.sh && mac/Tools/side-panel-check.sh [folder for the pictures]
#
# Runs a copy of mac/build/CedarLogic.app with its own bundle id and home
# folder, as session-check.sh does, so your settings and Your Circuits are
# never touched.
set -uo pipefail
OUT=${1:-}
[ -z "$OUT" ] || { mkdir -p "$OUT" && OUT=$(cd "$OUT" && pwd); }
cd "$(dirname "$0")/../.."
SRC=mac/build/CedarLogic.app
[ -d "$SRC" ] || { echo "Build first: mac/build.sh"; exit 1; }
WORK=$(mktemp -d "${TMPDIR:-/tmp}/cl-side-panel-check.XXXXXX")
# The real path: with a home folder reached through a link (/var), macOS's Open
# and Save Panel helper climbs its path forever, 10 GB in 30 seconds.
WORK=$(cd "$WORK" && pwd -P)
APP="$WORK/CedarLogicSidePanelCheck.app"
ID=com.leviholliday.cedarlogic.native.sidepanelcheck
ditto "$SRC" "$APP"
P="$APP/Contents/Info.plist"
/usr/libexec/PlistBuddy -c "Set CFBundleIdentifier $ID" "$P"
/usr/libexec/PlistBuddy -c "Delete SUPublicEDKey" "$P" 2>/dev/null
/usr/libexec/PlistBuddy -c "Delete SentryDSN" "$P" 2>/dev/null
/usr/libexec/PlistBuddy -c "Delete CFBundleURLTypes" "$P" 2>/dev/null
/usr/libexec/PlistBuddy -c "Delete CFBundleDocumentTypes" "$P" 2>/dev/null
mac/sign-app.sh "$APP" || exit 1
mkdir -p "$WORK/home"
defaults delete $ID >/dev/null 2>&1
log="$WORK/side-panel.log"
CFFIXED_USER_HOME="$WORK/home" CL_CLASSROOM=0 "$APP/Contents/MacOS/CedarLogic" --render-side-panel "${OUT:-$WORK/pictures}" >"$log" 2>&1
code=$?
defaults delete $ID >/dev/null 2>&1
cat "$log"
# The last line says it got to the end with every check ok.
if [ $code = 0 ] && grep -q "^side panel check: all passed" "$log"; then
	rm -rf "$WORK"
else
	echo "side panel check: FAILED (exit $code); kept $WORK"
	exit 1
fi
