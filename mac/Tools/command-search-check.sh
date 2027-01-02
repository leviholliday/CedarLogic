#!/bin/bash
# Help > Search Commands on the Mac (App/CommandSearch.swift), checked and
# pictured off screen (App/CommandSearchCheck.swift): nothing shows and the
# keyboard isn't taken.
#
#   mac/build.sh && mac/Tools/command-search-check.sh [folder for the pictures]
#
# LIVE=1 also launches it for real: a circuit window on screen, ⌘K and typing
# through its event queue, with the app's real menus (listed in the folder's
# commands.txt). That takes the screen and the keyboard, so it's what CI runs
# (.github/workflows/mac-native.yml), not a Mac someone is using.
#
# Runs a copy of mac/build/CedarLogic.app with its own bundle id and home
# folder, as side-panel-check.sh does, so your settings and Your Circuits are
# never touched.
set -uo pipefail
OUT=${1:-}
[ -z "$OUT" ] || { mkdir -p "$OUT" && OUT=$(cd "$OUT" && pwd); }
cd "$(dirname "$0")/../.."
SRC=mac/build/CedarLogic.app
[ -d "$SRC" ] || { echo "Build first: mac/build.sh"; exit 1; }
WORK=$(mktemp -d "${TMPDIR:-/tmp}/cl-command-search-check.XXXXXX")
# The real path: with a home folder reached through a link (/var), macOS's Open
# and Save Panel helper climbs its path forever, 10 GB in 30 seconds.
WORK=$(cd "$WORK" && pwd -P)
APP="$WORK/CedarLogicCommandSearchCheck.app"
ID=com.leviholliday.cedarlogic.native.commandsearchcheck
ditto "$SRC" "$APP"
P="$APP/Contents/Info.plist"
/usr/libexec/PlistBuddy -c "Set CFBundleIdentifier $ID" "$P"
/usr/libexec/PlistBuddy -c "Delete SUPublicEDKey" "$P" 2>/dev/null
/usr/libexec/PlistBuddy -c "Delete SentryDSN" "$P" 2>/dev/null
/usr/libexec/PlistBuddy -c "Delete CFBundleURLTypes" "$P" 2>/dev/null
/usr/libexec/PlistBuddy -c "Delete CFBundleDocumentTypes" "$P" 2>/dev/null
mac/sign-app.sh "$APP" || exit 1
mkdir -p "$WORK/home"
export CFFIXED_USER_HOME="$WORK/home" CEDARLOGIC_HOME="$WORK/home" CL_CLASSROOM=0
fail=0
off="$WORK/off-screen.log"
defaults delete $ID >/dev/null 2>&1
"$APP/Contents/MacOS/CedarLogic" --command-search-check ${OUT:+"$OUT"} >"$off" 2>&1
code=$?
cat "$off"
# The last line says it got to the end with every check ok.
[ $code = 0 ] && grep -q "^command search check: all passed" "$off" || { echo "command search check: FAILED (exit $code)"; fail=1; }
if [ "${LIVE:-0}" = 1 ]; then
	live="$WORK/live.log"
	defaults delete $ID >/dev/null 2>&1
	: >"$live"
	# Through Launch Services, so it's brought forward as a click in the Dock would.
	open -n -W --stdout "$live" --stderr "$live" --env CFFIXED_USER_HOME="$WORK/home" --env CL_CLASSROOM=0 \
		--env CL_COMMAND_SEARCH_LIVE="${OUT:-$WORK/pictures}" "$APP" &
	opener=$!
	( sleep 120; pkill -9 -f "$APP/Contents/MacOS/CedarLogic" 2>/dev/null ) &
	killer=$!
	wait $opener
	kill $killer 2>/dev/null; wait $killer 2>/dev/null
	cat "$live"
	grep -q "^command search live check: all passed" "$live" || { echo "command search live check: FAILED"; fail=1; }
fi
defaults delete $ID >/dev/null 2>&1
if [ $fail = 0 ]; then rm -rf "$WORK"; else echo "kept $WORK"; fi
exit $fail
