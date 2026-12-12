#!/bin/zsh
# Back up all of CedarLogic (app repo + every worktree, website repo + its worktrees,
# uncommitted work, notes, Claude memory, straighten-vote) to an external drive.
#
#   scripts/backup-to-drive.sh                      list drives, ask which
#   scripts/backup-to-drive.sh "<Volume Name>"      use that drive (and remember it)
#   scripts/backup-to-drive.sh --remembered         use the drive from last time if it's plugged in, else ask
#   scripts/backup-to-drive.sh --auto               nightly run: no questions (see below)
#   scripts/backup-to-drive.sh --remember-password  save the image password in this Mac's keychain
#   scripts/backup-to-drive.sh --forget-password    remove it from the keychain
#   scripts/backup-to-drive.sh --install-reminder   daily nudge via ntfy if the last backup is >14 days old
#   scripts/backup-to-drive.sh --remove-reminder    remove that nudge
#
# The drive holds ONE encrypted disk image, "CedarLogic Backups.sparsebundle" (AES-256).
# Its password opens the backup on any Mac. Keep it in Proton Pass. It is never written to a
# file or passed as an argument; it can also be saved in the login keychain (item "CedarLogic
# Backups"), which is what lets --auto open the image. --auto uses the drive from the last
# backup (by volume UUID), quietly does nothing if it isn't plugged in, and sends one ntfy
# message if the backup fails. ~/Coding Projects/backups/ runs a copy of this script nightly
# (installed in ~/Library/Application Support/CedarLogic Backups/); see its README.md.
# A copy outside the repo backs up $CEDARLOGIC_BACKUP_APP_DIR, else ~/Coding Projects/2026/Cedarlogic.
# See "Backing up to an external drive" in docs/Building.md.

set -euo pipefail
setopt null_glob extended_glob

KEEP=8
REMIND_DAYS=14
IMAGE_NAME="CedarLogic Backups"
IMAGE_FILE="$IMAGE_NAME.sparsebundle"
SUPPORT_DIR="$HOME/Library/Application Support/CedarLogic Backups"
LAST_FILE="$SUPPORT_DIR/last-backup"
AGENT_LABEL="com.leviholliday.cedarlogic-backup-reminder"
AGENT_PLIST="$HOME/Library/LaunchAgents/$AGENT_LABEL.plist"
CHECK_SCRIPT="$SUPPORT_DIR/reminder-check.sh"
NTFY_URL="https://ntfy.sh/messageLevi"
STAMP_RE='^[0-9]{4}-[0-9]{2}-[0-9]{2} [0-9]{4}(-[0-9]+)?$'
APP_URL="https://github.com/leviholliday/CedarLogic.git"
UPSTREAM_URL="https://github.com/taciturnaxolotl/CedarLogic.git"
SITE_URL="https://github.com/leviholliday/cedarlogic-site.git"

# Test-only settings. Never set them for real use.
#   CEDARLOGIC_BACKUP_TEST_PASS          fed to hdiutil with -stdinpass; every question is skipped, and the
#                                 drive may be given as an absolute path (a scratch folder or test volume)
#   CEDARLOGIC_BACKUP_TEST_SUPPORT_DIR   use this folder instead of the support folder above (remembered
#                                 drive, last-backup, log, lock)
#   CEDARLOGIC_BACKUP_TEST_KEYCHAIN      keychain file to use instead of the login keychain
#   CEDARLOGIC_BACKUP_TEST_NTFY_OUT      append ntfy messages to this file instead of sending them
#   CEDARLOGIC_BACKUP_TEST_REMINDER_DIR  --install-reminder writes its files there and leaves launchd alone
TEST_PASS="${CEDARLOGIC_BACKUP_TEST_PASS-}"
TEST_KC="${CEDARLOGIC_BACKUP_TEST_KEYCHAIN-}"
TEST_NTFY="${CEDARLOGIC_BACKUP_TEST_NTFY_OUT-}"
if [[ -n "${CEDARLOGIC_BACKUP_TEST_SUPPORT_DIR-}" ]]; then
  SUPPORT_DIR="$CEDARLOGIC_BACKUP_TEST_SUPPORT_DIR"
  LAST_FILE="$SUPPORT_DIR/last-backup"
fi
DRIVE_FILE="$SUPPORT_DIR/drive"                  # the drive last used: volume UUID, then its name
LOG_FILE="$SUPPORT_DIR/nightly.log"              # what --auto runs printed (trimmed)
RESULT_FILE="$SUPPORT_DIR/last-nightly-result"   # one line: when the last --auto run ended, and how
LOCK_DIR="$SUPPORT_DIR/running.lock"
NUDGE_FILE="$SUPPORT_DIR/setup-nudge-sent"       # day of the last "can't run, run it by hand" nudge
KC_SERVICE="$IMAGE_NAME"                         # login keychain item holding the image password
KC_ACCOUNT="backup-image"
NIGHTLY_LABEL="com.leviholliday.nightly-backups"

MODE=interactive     # interactive | auto | remember
USE_REMEMBERED=0
FAIL_REASON=""
RESULT=""
PW=""
PW_FROM=""           # keychain | typed | test
HD_ERR=""
HAVE_LOCK=0
MP=""                # where the image is mounted (set once attached)
ATTACHED=0
TMPW=""

say() { print -r -- "$*"; }
die() {
  FAIL_REASON="$*"
  print -u2 -r -- "Error: $*"
  exit 1
}

# ---------- run history (read by ~/Coding Projects/backups/dashboard) ----------
# Every backup attempt (by hand or nightly) appends one JSON line to history.jsonl: when, how it
# went, the drive, the dated folder, what each repo looked like. No passwords, no file contents.
# Recording it can never change how the backup itself ends.
HISTORY_FILE="$SUPPORT_DIR/history.jsonl"
STATE_FILE="$SUPPORT_DIR/last-success-state"    # per repo: HEAD, refs hash, uncommitted-work hash
H_ON=0               # 1 for a backup attempt (not --remember-password and friends)
H_STARTED=$(date +%s)
H_PREV_LAST="$(cat "$LAST_FILE" 2>/dev/null || true)"
H_PREV_RESULT="$(cat "$RESULT_FILE" 2>/dev/null || true)"
H_PREV_DRIVE_UUID="$(sed -n 1p "$DRIVE_FILE" 2>/dev/null || true)"
H_PREV_DRIVE_NAME="$(sed -n 2p "$DRIVE_FILE" 2>/dev/null || true)"
H_RESULT=""          # success | skipped-drive-missing | skipped-no-password | skipped-not-set-up | skipped-already-running | failed
H_REASON=""
H_DRIVE_NAME=""; H_DRIVE_UUID=""
H_FOLDER=""; H_PREV_FOLDER=""; H_BYTES=""; H_FOLDER_BYTES=""; H_IMAGE_BYTES=""; H_PRUNED=""
H_KEPT=(); H_KEPT_DONE=0

hj() {  # $1 as a JSON string
  local s="$1"
  s="${s//\\/\\\\}"; s="${s//\"/\\\"}"; s="${s//$'\n'/\\n}"; s="${s//$'\t'/\\t}"
  s="${s//[[:cntrl:]]/}"
  print -rn -- "\"$s\""
}
hjn() { if [[ -n "$1" ]]; then hj "$1"; else print -rn null; fi; }       # string, or null if empty
hn() { if [[ "$1" == <-> ]]; then print -rn -- "$1"; else print -rn null; fi; }   # number, or null

# The dated folders now inside the mounted image, oldest first.
h_list_kept() {
  local d
  H_KEPT=()
  for d in "$MP"/*(N/on); do
    [[ "${d:h}" == "$MP" && "${d:t}" =~ $STAMP_RE ]] && H_KEPT+=("${d:t}")
  done
  H_KEPT_DONE=1
}

# JSON for one repo: branch, HEAD commit, version, branch count, uncommitted files per checkout, and
# whether anything changed since the last successful backup. $1 repo, $2 name, $3 version,
# $4 "all" to include every worktree (else just the repo folder). Appends the JSON to H_REPOS,
# "name head refs work" to H_STATE, and true/false to H_CHANGED.
h_repo() {
  local repo="$1" name="$2" ver="$3" scope="$4" line wt label b n sha short subj cdate nb tag
  local refs_h work_h cos="" sep="" ch="null" p_head p_refs p_work
  local -a wts used
  if [[ "$scope" == all ]]; then
    while IFS= read -r line; do
      [[ "$line" == "worktree "* && -d "${line#worktree }" ]] && wts+=("${line#worktree }")
    done < <(git -C "$repo" worktree list --porcelain 2>/dev/null)
  fi
  (( ${#wts} )) || wts=("$repo")
  for wt in "${wts[@]}"; do
    if [[ "$wt" == "$repo" ]]; then label="main-checkout"; else label="${wt:t}"; fi
    while (( ${used[(Ie)$label]} )); do label="$label-x"; done
    used+=("$label")
    b="$(git -C "$wt" symbolic-ref --short -q HEAD 2>/dev/null || print -r -- "(detached $(git -C "$wt" rev-parse --short HEAD 2>/dev/null))")"
    n="$(git -C "$wt" status --porcelain 2>/dev/null | wc -l | tr -d ' ')"
    cos+="$sep{\"label\":$(hj "$label"),\"path\":$(hj "$wt"),\"branch\":$(hj "$b"),\"uncommitted\":$(hn "$n")}"
    sep=","
  done
  sha="$(git -C "$repo" rev-parse HEAD 2>/dev/null)"
  short="$(git -C "$repo" rev-parse --short HEAD 2>/dev/null)"
  subj="$(git -C "$repo" log -1 --format=%s HEAD 2>/dev/null)"
  cdate="$(git -C "$repo" log -1 --format=%cI HEAD 2>/dev/null)"
  b="$(git -C "$repo" symbolic-ref --short -q HEAD 2>/dev/null || print -r -- '(detached HEAD)')"
  nb="$(git -C "$repo" for-each-ref refs/heads 2>/dev/null | wc -l | tr -d ' ')"
  tag="$(git -C "$repo" for-each-ref --sort=-creatordate --count=1 --format='%(refname:short)' 'refs/tags/v*' 2>/dev/null)"
  # Fingerprints: every ref and checkout HEAD; every checkout's uncommitted changes and new files.
  refs_h="$( { git -C "$repo" for-each-ref --format='%(objectname) %(refname)'; for wt in "${wts[@]}"; do git -C "$wt" rev-parse HEAD; done; } 2>/dev/null | shasum -a 256 | cut -c1-16)"
  work_h="$( for wt in "${wts[@]}"; do print -r -- "== $wt"; git -C "$wt" status --porcelain -z; git -C "$wt" diff HEAD --binary; done 2>/dev/null | shasum -a 256 | cut -c1-16)"
  H_STATE+=("$name $sha $refs_h $work_h")
  line="$(awk -v n="$name" '$1==n' "$STATE_FILE" 2>/dev/null | tail -1)"
  if [[ -n "$line" ]]; then
    p_head="${${(s: :)line}[2]}"; p_refs="${${(s: :)line}[3]}"; p_work="${${(s: :)line}[4]}"
    local ch_head=false ch_refs=false ch_work=false
    [[ "$p_head" != "$sha" ]] && ch_head=true
    [[ "$p_refs" != "$refs_h" ]] && ch_refs=true
    [[ "$p_work" != "$work_h" ]] && ch_work=true
    ch="{\"head\":$ch_head,\"refs\":$ch_refs,\"uncommitted\":$ch_work}"
    [[ "$ch" == *true* ]] && H_CHANGED+=(true) || H_CHANGED+=(false)
  fi
  [[ -n "$H_REPOS" ]] && H_REPOS+=","
  H_REPOS+="{\"name\":$(hj "$name"),\"path\":$(hj "$repo"),\"branch\":$(hj "$b"),\"head\":{\"sha\":$(hjn "$short"),\"subject\":$(hjn "$subj"),\"date\":$(hjn "$cdate")},\"version\":$(hjn "$ver"),\"latest_tag\":$(hjn "$tag"),\"branches\":$(hn "$nb"),\"checkouts\":[$cos],\"changed_since_last_success\":$ch}"
}

# A backup made before history.jsonl existed: one entry from last-backup and the nightly result.
h_backfill() {
  local res mode=manual folder="" when
  [[ "$H_PREV_LAST" == <-> && ! -e "$HISTORY_FILE" ]] || return 0
  res="$H_PREV_RESULT"
  when="$(date -r "$H_PREV_LAST" '+%Y-%m-%d %H:%M' 2>/dev/null)"
  if [[ "$res" == *"backed up to"* && "${res[1,16]}" == "$when" ]]; then
    mode=nightly
    [[ "$res" =~ '\(([^()]*)\)$' ]] && folder="$match[1]"
  fi
  print -r -- "{\"v\":1,\"project\":\"cedarlogic\",\"from_logs\":true,\"started\":null,\"finished\":$H_PREV_LAST,\"duration_s\":null,\"mode\":\"$mode\",\"result\":\"success\",\"reason\":null,\"drive\":{\"name\":$(hjn "$H_PREV_DRIVE_NAME"),\"uuid\":$(hjn "$H_PREV_DRIVE_UUID"),\"free_bytes\":null},\"folder\":$(hjn "$folder"),\"kept\":null,\"repos\":[],\"note\":\"Made before the history was kept: only the time and drive are known.\"}" >> "$HISTORY_FILE"
}

record_history() {
  local rc="$1" fin sep="" k kept="null" free="" info changed="null" H_REPOS=""
  local -a H_STATE H_CHANGED
  fin=$(date +%s)
  if [[ "$H_RESULT" != success ]] && (( rc != 0 )); then
    H_RESULT=failed
    if [[ -n "$FAIL_REASON" ]]; then H_REASON="$FAIL_REASON"
    elif (( rc == 130 || rc == 143 )); then H_REASON="stopped before it finished (cancelled)"
    else H_REASON="stopped with code $rc"
    fi
  fi
  [[ -n "$H_RESULT" ]] || { H_RESULT=failed; H_REASON="ended without saying how"; }
  if [[ -n "${DRIVE-}" && -d "${DRIVE-}" ]]; then
    if [[ -z "$H_DRIVE_UUID" ]]; then
      info="$(diskutil info -plist "$DRIVE" 2>/dev/null)"
      [[ "$(plist_get "$info" MountPoint)" == "$DRIVE" ]] && H_DRIVE_UUID="$(plist_get "$info" VolumeUUID)"
    fi
    [[ -n "$H_DRIVE_NAME" ]] || H_DRIVE_NAME="${DRIVE:t}"
    free="$(df -k "$DRIVE" 2>/dev/null | awk 'NR==2{print $4}')"
    [[ "$free" == <-> ]] && free=$(( free * 1024 ))
  fi
  if [[ "$H_RESULT" == success || "$H_RESULT" == failed ]]; then
    h_repos
    if (( ${H_CHANGED[(Ie)true]} )); then changed=true
    elif (( ${#H_CHANGED} )); then changed=false
    fi
    [[ "$H_RESULT" == success ]] && (( ${#H_STATE} )) && print -rl -- "${H_STATE[@]}" > "$STATE_FILE"
  fi
  if (( H_KEPT_DONE )); then
    kept="["; sep=""
    for k in "${H_KEPT[@]}"; do kept+="$sep$(hj "$k")"; sep=","; done
    kept+="]"
  fi
  mkdir -p "$SUPPORT_DIR"
  h_backfill
  if [[ -f "$HISTORY_FILE" ]] && (( $(wc -l < "$HISTORY_FILE") > 4000 )); then
    tail -n 3000 "$HISTORY_FILE" > "$HISTORY_FILE.tmp" && mv -f "$HISTORY_FILE.tmp" "$HISTORY_FILE"
  fi
  print -r -- "{\"v\":1,\"project\":\"cedarlogic\",\"from_logs\":false,\"test\":$([[ -n "$TEST_PASS" ]] && print -n true || print -n false),\"started\":$H_STARTED,\"finished\":$fin,\"duration_s\":$(( fin - H_STARTED )),\"mode\":\"$([[ "$MODE" == auto ]] && print -n nightly || print -n manual)\",\"result\":$(hj "$H_RESULT"),\"reason\":$(hjn "$H_REASON"),\"drive\":{\"name\":$(hjn "$H_DRIVE_NAME"),\"uuid\":$(hjn "$H_DRIVE_UUID"),\"free_bytes\":$(hn "$free")},\"folder\":$(hjn "$H_FOLDER"),\"previous_folder\":$(hjn "$H_PREV_FOLDER"),\"bytes_added\":$(hn "$H_BYTES"),\"folder_bytes\":$(hn "$H_FOLDER_BYTES"),\"image_bytes\":$(hn "$H_IMAGE_BYTES"),\"kept\":$kept,\"pruned\":$(hn "$H_PRUNED"),\"changed_since_last_success\":$changed,\"repos\":[$H_REPOS]}" >> "$HISTORY_FILE"
}

# After a successful backup, while the image is still open: sizes and the folders now kept.
h_success() {
  local kb
  H_RESULT=success
  H_FOLDER="${final:t}"; H_PREV_FOLDER="$prev_name"; H_PRUNED="$pruned"
  h_list_kept
  kb="$(du -sk "$final" 2>/dev/null | awk '{print $1}')"
  [[ "$kb" == <-> ]] && H_FOLDER_BYTES=$(( kb * 1024 ))
  # du counts a hard-linked file once, under the first folder named: so this is what's new.
  if [[ -n "$prev_dir" && -d "$prev_dir" ]]; then
    kb="$(du -sk "$prev_dir" "$final" 2>/dev/null | awk 'END{print $1}')"
    [[ "$kb" == <-> ]] && H_BYTES=$(( kb * 1024 ))
  else
    H_BYTES="$H_FOLDER_BYTES"
  fi
  kb="$(du -sk "$IMAGE" 2>/dev/null | awk '{print $1}')"
  [[ "$kb" == <-> ]] && H_IMAGE_BYTES=$(( kb * 1024 ))
  return 0
}

# The app's version, as committed in the main checkout: the Mac app's Info.plist (what the
# releases ship), else CMakeLists.txt's project VERSION.
h_version() {
  local v
  v="$(git -C "$APP" show HEAD:mac/App/Info.plist 2>/dev/null | plutil -extract CFBundleShortVersionString raw -o - - 2>/dev/null)"
  [[ -n "$v" ]] || v="$(git -C "$APP" show HEAD:CMakeLists.txt 2>/dev/null | sed -n 's/^project(CedarLogic VERSION \([0-9.]*\).*/\1/p' | head -1)"
  print -rn -- "$v"
  return 0
}
h_repos() {
  [[ -n "${APP-}" && -d "$APP/.git" ]] || return 0
  h_repo "$APP" app "$(h_version)" all
  [[ -n "${SITE-}" && -d "$SITE/.git" ]] && h_repo "$SITE" site "" all
  return 0
}

# ---------- keychain, notifications, lock ----------

# security(1) on the login keychain, or on the test keychain (a keychain name goes last).
kc() { if [[ -n "$TEST_KC" ]]; then security "$@" "$TEST_KC"; else security "$@"; fi; }
kc_has() { kc find-generic-password -s "$KC_SERVICE" -a "$KC_ACCOUNT" >/dev/null 2>&1; }
kc_get() { kc find-generic-password -s "$KC_SERVICE" -a "$KC_ACCOUNT" -w 2>/dev/null; }
kc_forget() { kc delete-generic-password -s "$KC_SERVICE" -a "$KC_ACCOUNT" >/dev/null 2>&1; }

# Save $1 as the image password. It reaches security(1) on its standard input (its -i mode), so
# it is never a command-line argument and never in a file. Read back afterwards to check.
kc_store() {
  local pw="$1" esc kcq=""
  if [[ -z "$pw" || -n "${pw//[ -~]/}" ]]; then
    say "This password has characters other than plain letters, digits and symbols, which the keychain can't hand back reliably, so it wasn't saved."
    return 1
  fi
  esc="${pw//\\/\\\\}"; esc="${esc//\"/\\\"}"
  [[ -n "$TEST_KC" ]] && kcq=" \"$TEST_KC\""
  printf 'add-generic-password -U -s "%s" -a "%s" -l "%s" -j "%s" -w "%s"%s\n' \
    "$KC_SERVICE" "$KC_ACCOUNT" "$KC_SERVICE" "Opens the encrypted backup image; used by the nightly backup" "$esc" "$kcq" \
    | security -i >/dev/null 2>&1 || true
  esc=""
  [[ "$(kc_get)" == "$pw" ]] && return 0
  kc_forget || true
  return 1
}

notify() {
  if [[ -n "$TEST_NTFY" ]]; then
    print -r -- "$1" >> "$TEST_NTFY"     # test only: no network
  else
    curl -fsS -m 20 -d "$1" "$NTFY_URL" >/dev/null 2>&1 || say "(couldn't send the ntfy message)"
  fi
}

# One run at a time (nightly and by hand). A lock left by a run that was killed is cleared.
take_lock() {
  local pid
  mkdir -p "$SUPPORT_DIR"
  if ! mkdir "$LOCK_DIR" 2>/dev/null; then
    pid="$(cat "$LOCK_DIR/pid" 2>/dev/null || true)"
    [[ "$pid" == <-> ]] && kill -0 "$pid" 2>/dev/null && return 1
    # No pid yet: a run that started this instant. Leave it alone unless the lock is old.
    [[ -z "$pid" && -n "$(find "$LOCK_DIR" -maxdepth 0 -mmin -2 2>/dev/null)" ]] && return 1
    rm -rf -- "$LOCK_DIR"
    mkdir "$LOCK_DIR" 2>/dev/null || return 1
  fi
  print $$ > "$LOCK_DIR/pid"
  HAVE_LOCK=1
}

# --auto can't go on until someone runs a backup by hand: log it, nudge at most once a day, exit 0.
needs_setup() {
  local today
  if [[ "$1" == *password* ]]; then H_RESULT=skipped-no-password; else H_RESULT=skipped-not-set-up; fi
  H_REASON="$1"
  RESULT="can't run: $1"
  say "Can't back up: $1. Run backup-now.sh in ~/Coding Projects/backups once by hand."
  today="$(date +%Y-%m-%d)"
  if [[ "$(cat "$NUDGE_FILE" 2>/dev/null || true)" != "$today" ]]; then
    print -r -- "$today" > "$NUDGE_FILE"
    notify "The nightly CedarLogic backup can't run: $1. Run backup-now.sh (in Coding Projects/backups) once by hand."
  fi
  exit 0
}

# ---------- always detach, unlock, and (nightly) report ----------

cleanup() {
  local rc=$?
  trap - EXIT ZERR
  set +e
  (( H_ON && ATTACHED && ! H_KEPT_DONE )) && [[ -n "$MP" ]] && h_list_kept 2>/dev/null
  if (( ATTACHED )) && [[ -n "$MP" ]]; then
    local n
    for n in 1 2 3 4 5; do
      hdiutil detach "$MP" -quiet 2>/dev/null && { ATTACHED=0; break; }
      sleep 1
    done
    (( ATTACHED )) && hdiutil detach "$MP" -force -quiet 2>/dev/null && ATTACHED=0
    (( ATTACHED )) && print -u2 "Warning: could not detach the backup image; eject \"$IMAGE_NAME\" in Finder before unplugging the drive."
  fi
  [[ -n "$MP" && -d "$MP" ]] && rmdir "$MP" 2>/dev/null
  [[ -n "$TMPW" && -d "$TMPW" ]] && rm -rf -- "$TMPW"
  PW=""
  if [[ "$MODE" == auto ]]; then
    if (( rc != 0 )); then
      [[ -n "$FAIL_REASON" ]] || FAIL_REASON="it stopped on an unexpected error (code $rc)"
      RESULT="FAILED: $FAIL_REASON"
      notify "The nightly CedarLogic backup failed: $FAIL_REASON. Details: ~/Library/Application Support/CedarLogic Backups/nightly.log"
    fi
    print -r -- "$(date '+%Y-%m-%d %H:%M') ${RESULT:-done}" > "$RESULT_FILE"
    say "--- $(date '+%H:%M:%S') ${RESULT:-done}"
  fi
  (( H_ON )) && ( record_history "$rc" ) >/dev/null 2>&1
  (( HAVE_LOCK )) && rm -rf -- "$LOCK_DIR"
  exit $rc
}
# zsh doesn't run the EXIT trap when set -e stops the script, so ZERR needs it too.
trap cleanup EXIT
trap cleanup ZERR
trap 'exit 130' INT
trap 'exit 143' TERM HUP

# ---------- reminder (LaunchAgent) ----------

write_reminder_files() {
  local plist_path="$1" check_path="$2" dir="$3"
  mkdir -p "${plist_path:h}" "${check_path:h}"
  # The check lives outside the repo so the reminder still works if the repo or a worktree moves.
  # launchd runs it once a day at 10:00, so it nudges at most once a day.
  cat > "$check_path" <<EOF
#!/bin/zsh
# Sends one ntfy nudge if the last CedarLogic backup is more than $REMIND_DAYS days old.
dir="$dir"
if [[ -r "\$dir/last-backup" ]]; then
  last=\$(<"\$dir/last-backup")
elif [[ -r "\$dir/reminder-installed" ]]; then
  last=\$(<"\$dir/reminder-installed")   # never backed up: count from the day the reminder was set up
else
  exit 0
fi
[[ "\$last" == <-> ]] || exit 0
days=\$(( (\$(date +%s) - last) / 86400 ))
if (( days > $REMIND_DAYS )); then
  msg="It's been \$days days since your CedarLogic backup. Plug in your backup drive and run ~/Coding Projects/backups/backup-now.sh"
  if [[ -n "\${CEDARLOGIC_BACKUP_TEST_NTFY_OUT-}" ]]; then
    print -r -- "\$msg" >> "\$CEDARLOGIC_BACKUP_TEST_NTFY_OUT"   # test only: no network
  else
    curl -fsS -m 20 -d "\$msg" $NTFY_URL >/dev/null || true
  fi
fi
EOF
  chmod 755 "$check_path"
  cat > "$plist_path" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>Label</key><string>$AGENT_LABEL</string>
  <key>ProgramArguments</key>
  <array>
    <string>/bin/zsh</string>
    <string>$check_path</string>
  </array>
  <key>EnvironmentVariables</key>
  <dict><key>PATH</key><string>/usr/bin:/bin:/usr/sbin:/sbin</string></dict>
  <key>StartCalendarInterval</key>
  <dict><key>Hour</key><integer>10</integer><key>Minute</key><integer>0</integer></dict>
  <key>RunAtLoad</key><false/>
</dict>
</plist>
EOF
  plutil -lint "$plist_path" >/dev/null
}

install_reminder() {
  if [[ -n "${CEDARLOGIC_BACKUP_TEST_REMINDER_DIR-}" ]]; then
    local t="$CEDARLOGIC_BACKUP_TEST_REMINDER_DIR"
    mkdir -p "$t"
    [[ -e "$t/reminder-installed" ]] || date +%s > "$t/reminder-installed"
    write_reminder_files "$t/$AGENT_LABEL.plist" "$t/reminder-check.sh" "$t"
    say "Test mode: wrote files to $t (launchd untouched)."
    return
  fi
  mkdir -p "$SUPPORT_DIR"
  [[ -e "$SUPPORT_DIR/reminder-installed" ]] || date +%s > "$SUPPORT_DIR/reminder-installed"
  write_reminder_files "$AGENT_PLIST" "$CHECK_SCRIPT" "$SUPPORT_DIR"
  local domain="gui/$(id -u)"
  launchctl bootout "$domain/$AGENT_LABEL" 2>/dev/null || true
  launchctl bootstrap "$domain" "$AGENT_PLIST"
  say "Reminder installed: every day at 10:00 it checks, and sends a nudge to your phone if the last backup is over $REMIND_DAYS days old."
  say "Remove it with: scripts/backup-to-drive.sh --remove-reminder"
}

remove_reminder() {
  launchctl bootout "gui/$(id -u)/$AGENT_LABEL" 2>/dev/null || true
  rm -f "$AGENT_PLIST" "$CHECK_SCRIPT" "$SUPPORT_DIR/reminder-installed"
  say "Reminder removed."
}

case "${1-}" in
  --install-reminder) install_reminder; exit 0 ;;
  --remove-reminder) remove_reminder; exit 0 ;;
  --forget-password)
    if kc_forget; then
      say "Forgot the CedarLogic backup password on this Mac. The nightly backup will skip CedarLogic until you save it again (--remember-password). Proton Pass still has it."
    else
      say "No CedarLogic backup password was saved in this Mac's keychain."
    fi
    exit 0 ;;
  --remember-password) MODE=remember; USE_REMEMBERED=1; shift ;;
  --auto) MODE=auto; shift ;;
  --remembered) USE_REMEMBERED=1; shift ;;
  -h|--help) sed -n "2,22p" "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
  --*) die "unknown option $1" ;;
esac
(( $# <= 1 )) || die "give at most one drive name (put it in quotes if it has spaces)"
[[ "$MODE" == auto ]] && (( $# )) && die "--auto takes no drive name; it uses the drive from the last backup"
[[ "$MODE" == remember ]] || H_ON=1

if [[ "$MODE" == auto ]]; then
  # Nightly: no questions, everything goes to the log.
  mkdir -p "$SUPPORT_DIR"
  if [[ -f "$LOG_FILE" ]] && (( $(wc -l < "$LOG_FILE") > 3000 )); then
    tail -n 1500 "$LOG_FILE" > "$LOG_FILE.tmp" && mv -f "$LOG_FILE.tmp" "$LOG_FILE"
  fi
  exec </dev/null >>"$LOG_FILE" 2>&1
  say ""
  say "=== $(date '+%Y-%m-%d %H:%M:%S') nightly CedarLogic backup ==="
fi
if ! take_lock; then
  if [[ "$MODE" == auto ]]; then
    RESULT="skipped: another CedarLogic backup was already running"
    H_RESULT=skipped-already-running; H_REASON="another CedarLogic backup was already running"
    say "$RESULT"
    exit 0
  fi
  die "another CedarLogic backup is running right now. Try again when it has finished."
fi

# ---------- find what to back up ----------

SCRIPT_DIR="${0:A:h}"
if [[ -n "${CEDARLOGIC_BACKUP_APP_DIR-}" ]]; then
  APP="${CEDARLOGIC_BACKUP_APP_DIR:A}"
elif common="$(git -C "$SCRIPT_DIR" rev-parse --path-format=absolute --git-common-dir 2>/dev/null)"; then
  APP="${common:h}"               # the main checkout, even when run from a worktree
else
  APP="$HOME/Coding Projects/2026/Cedarlogic"   # an installed copy (the nightly one) lives outside the repo
fi
[[ -d "$APP/.git" ]] || die "couldn't find the main CedarLogic checkout (looked at $APP)."
ROOT="${APP:h}"                   # ~/Coding Projects/2026
SITE="$ROOT/cedarlogic-site"
STRAIGHTEN="$ROOT/straighten-vote"
NOTES_FILE="$ROOT/CedarLogic-Project-Notes.md"

# ---------- remind if the last backup is old ----------

now=$(date +%s)
if [[ "$MODE" == interactive ]]; then
  if [[ -r "$LAST_FILE" ]]; then
    last=$(<"$LAST_FILE")
    if [[ "$last" == <-> ]] && (( (now - last) / 86400 > REMIND_DAYS )); then
      say "Reminder: your previous backup was $(( (now - last) / 86400 )) days ago."
    fi
  elif [[ -z "$TEST_PASS" ]]; then
    say "Note: no earlier backup is recorded on this Mac."
  fi
fi

# ---------- pick the drive ----------

plist_get() { plutil -extract "$2" raw -o - - <<<"$1" 2>/dev/null || true; }

list_drives() {
  local v info
  for v in /Volumes/*; do
    [[ -d "$v" && ! -L "$v" ]] || continue
    info="$(diskutil info -plist "$v" 2>/dev/null)" || continue
    [[ "$(plist_get "$info" BusProtocol)" == "Disk Image" ]] && continue
    [[ "$(plist_get "$info" Internal)" == "true" ]] && continue
    [[ "$(plist_get "$info" WritableVolume)" == "false" ]] && continue
    print -r -- "$v"
  done
}

# Where the volume with this UUID is mounted; fails if it isn't.
mount_of_uuid() {
  local info mp
  [[ -n "$1" ]] || return 1
  info="$(diskutil info -plist "$1" 2>/dev/null)" || return 1
  mp="$(plist_get "$info" MountPoint)"
  [[ -n "$mp" && -d "$mp" ]] || return 1
  print -r -- "$mp"
}

# Remember this drive (by volume UUID, so a renamed drive is still found) for --auto and --remembered.
record_drive() {
  local info uuid
  info="$(diskutil info -plist "$DRIVE" 2>/dev/null || true)"
  [[ "$(plist_get "$info" MountPoint)" == "$DRIVE" ]] || return 0   # a plain folder (tests): nothing to remember
  uuid="$(plist_get "$info" VolumeUUID)"
  [[ -n "$uuid" ]] || return 0
  mkdir -p "$SUPPORT_DIR"
  printf '%s\n%s\n' "$uuid" "${DRIVE:t}" > "$DRIVE_FILE"
}

rem_uuid=""; rem_name=""
if [[ -r "$DRIVE_FILE" ]]; then
  rem_uuid="$(sed -n 1p "$DRIVE_FILE")"
  rem_name="$(sed -n 2p "$DRIVE_FILE")"
fi

if [[ "$MODE" == auto ]]; then
  [[ -n "$rem_uuid" ]] || needs_setup "no backup drive has been chosen on this Mac yet"
  if ! DRIVE="$(mount_of_uuid "$rem_uuid")"; then
    RESULT="skipped: the drive \"$rem_name\" isn't plugged in"
    H_RESULT=skipped-drive-missing; H_REASON="the drive \"$rem_name\" isn't plugged in"
    H_DRIVE_NAME="$rem_name"; H_DRIVE_UUID="$rem_uuid"
    say "$RESULT"
    exit 0
  fi
  # macOS (privacy settings) can block a background job from an external drive: say so plainly.
  ls "$DRIVE" >/dev/null 2>&1 || die "macOS didn't let the nightly backup use the drive \"${DRIVE:t}\". Allow \"Nightly Backups\" in System Settings > Privacy & Security > Files and Folders (Removable Volumes), or add it under Full Disk Access"
  [[ -e "$DRIVE/$IMAGE_FILE" ]] || needs_setup "there's no $IMAGE_FILE on \"${DRIVE:t}\" yet"
  kc_has || needs_setup "the backup password isn't saved in this Mac's keychain"
  [[ -w "$DRIVE" ]] || die "the drive \"${DRIVE:t}\" is read-only."
elif (( $# == 1 )); then
  if [[ -n "$TEST_PASS" && "$1" == /* ]]; then
    DRIVE="$1"                    # test only: a scratch folder or test volume stands in for the drive
  else
    DRIVE="/Volumes/$1"
  fi
  [[ -d "$DRIVE" ]] || die "no drive named \"$1\" is mounted. Mounted: $(ls /Volumes | tr '\n' ',' | sed 's/,$//')"
  [[ ! -L "$DRIVE" ]] || die "\"$1\" is the system volume, not an external drive."
  [[ -w "$DRIVE" ]] || die "\"$1\" is read-only or not writable."
elif (( USE_REMEMBERED )) && DRIVE="$(mount_of_uuid "$rem_uuid")"; then
  say "Using the same drive as last time."
else
  (( USE_REMEMBERED )) && [[ -n "$rem_name" ]] && say "The drive used last time (\"$rem_name\") isn't plugged in."
  drives=("${(@f)$(list_drives)}")
  drives=(${drives:#})
  (( ${#drives} > 0 )) || die "no external drives are mounted. Plug one in and run this again."
  say "External drives:"
  i=1
  for d in "${drives[@]}"; do
    fs="$(plist_get "$(diskutil info -plist "$d")" FilesystemName)"
    free="$(df -h "$d" | awk 'NR==2{print $4}')"
    say "  $i) ${d:t}   (${fs:-?}, $free free)"
    i=$((i+1))
  done
  [[ -t 0 ]] || die "run this in a terminal, or give the drive name: backup-to-drive.sh \"<Volume Name>\""
  read -r "choice?Which one? [1-${#drives}] "
  [[ "$choice" == <-> ]] && (( choice >= 1 && choice <= ${#drives} )) || die "not a choice."
  DRIVE="${drives[choice]}"
fi
say "Drive: ${DRIVE:t}"

IMAGE="$DRIVE/$IMAGE_FILE"

# hdiutil with the password from the test variable (test only) or from its own prompt.
hd() {
  if [[ -n "$TEST_PASS" ]]; then
    printf '%s' "$TEST_PASS" | hdiutil "$@" -stdinpass
  else
    hdiutil "$@"
  fi
}

# Attach the image with password $1, given on stdin. On failure HD_ERR says why.
try_attach() {
  HD_ERR="$( { printf '%s' "$1" | hdiutil attach "$IMAGE" -stdinpass -nobrowse -mountpoint "$MP" -quiet >/dev/null; } 2>&1 )" && return 0
  HD_ERR="${${HD_ERR//$'\n'/ }:-wrong password, or the image is already open}"
  return 1
}

# Open the image: test password, else the keychain's (except for --remember-password), else ask.
open_image() {
  local try
  if [[ -n "$TEST_PASS" && "$MODE" != auto ]]; then
    try_attach "$TEST_PASS" && { PW="$TEST_PASS"; PW_FROM=test; return 0; }
    die "couldn't open $IMAGE_FILE: $HD_ERR"
  fi
  if [[ "$MODE" != remember ]] && kc_has; then
    PW="$(kc_get || true)"
    if [[ -n "$PW" ]] && try_attach "$PW"; then PW_FROM=keychain; return 0; fi
    [[ "$MODE" == auto ]] && die "the password saved in the keychain didn't open $IMAGE_FILE on \"${DRIVE:t}\" ($HD_ERR)"
    say "The password saved in this Mac's keychain didn't open the backup ($HD_ERR)."
  fi
  [[ "$MODE" == auto ]] && die "no saved password for $IMAGE_FILE"
  [[ -t 0 ]] || die "run this in a terminal: it needs the backup password."
  for try in 1 2 3; do
    PW=""
    read -rs "PW?Password for $IMAGE_FILE (it's in Proton Pass): " || true
    print
    if [[ -n "$PW" ]] && try_attach "$PW"; then PW_FROM=typed; return 0; fi
    say "That didn't open it ($HD_ERR)."
  done
  die "couldn't open $IMAGE_FILE (wrong password, or it is already open elsewhere)."
}

# ---------- create or attach the image ----------

MP="$(mktemp -d "${TMPDIR:-/tmp}/cedarlogic-backup.XXXXXX")"

if [[ ! -e "$IMAGE" ]]; then
  [[ "$MODE" == remember ]] && die "there's no $IMAGE_FILE on \"${DRIVE:t}\" yet. Run a backup first; at the end it offers to save the password."
  [[ -n "$TEST_PASS" || -t 0 ]] || die "run this in a terminal: the first backup on a drive needs you to choose a password."
  say ""
  say "First run on this drive. You're about to choose a password for the backup. It opens the backup on any Mac and must be saved in Proton Pass: without it the backup can't be opened."
  say "You'll type it three times: choose it, confirm it, then once more to open the new backup."
  # Size: up to 90% of the drive's free space, at most 500 GB (a sparse image only uses what it holds).
  free_kb="$(df -k "$DRIVE" | awk 'NR==2{print $4}')"
  size_gb=$(( free_kb * 9 / 10 / 1024 / 1024 ))
  (( size_gb > 500 )) && size_gb=500
  (( size_gb >= 4 )) || die "the drive has less than 4 GB free."
  hd create -size "${size_gb}g" -type SPARSEBUNDLE -fs APFS -volname "$IMAGE_NAME" -encryption AES-256 "$IMAGE" >/dev/null
  say "Created $IMAGE_FILE."
fi

open_image
ATTACHED=1

if [[ "$MODE" == remember ]]; then
  kc_store "$PW" || die "couldn't save the password in the keychain."
  record_drive
  say "Saved. The nightly backup can now open the CedarLogic backup on \"${DRIVE:t}\" by itself."
  exit 0
fi

[[ -w "$MP" ]] || die "the backup image is mounted read-only."

TMPW="$(mktemp -d "${TMPDIR:-/tmp}/cedarlogic-backup-tmp.XXXXXX")"

# ---------- clear any half-finished run, find the previous one ----------

for p in "$MP"/*.partial(N/); do
  [[ "${p:h}" == "$MP" && "${p:t}" == *.partial ]] && rm -rf -- "$p"
done

existing=()
for d in "$MP"/*(N/on); do
  [[ "${d:t}" =~ $STAMP_RE ]] && existing+=("$d")
done
prev_dir=""
(( ${#existing} )) && prev_dir="${existing[-1]}"
prev_name=""; [[ -n "$prev_dir" ]] && prev_name="${prev_dir:t}"

# ---------- write this run ----------

stamp="$(date '+%Y-%m-%d %H%M')"
final="$MP/$stamp"; n=2
while [[ -e "$final" ]]; do final="$MP/$stamp-$n"; n=$((n+1)); done
work="$final.partial"
mkdir -p "$work/not-in-git"
SKIPLOG="$work/skipped-for-safety.txt"
BUILDLOG="$work/skipped-build-output.txt"
: > "$SKIPLOG"; : > "$BUILDLOG"

# Never copied: secrets (they live in Proton Pass / the Keychain) and regenerable build output.
skip_path() {
  local p="$1" c
  for c in "${(@s:/:)p}"; do
    case "$c" in
      node_modules|.netlify|.build|DerivedData|__pycache__|.cache|.git|.release-work|.wrangler) return 0 ;;
    esac
  done
  [[ "${p:t}" == (#i)(.env|.env.*|*.p12|*.pfx|*.p8|*.pem|*.key|*.cer|*.crt|*.der|*.mobileprovision|*.provisionprofile|*secret*|*token*|*credential*|settings.local.json|.dev.vars|*.keychain|*.keychain-db|notarytool*|*notary*profile*|id_rsa*|id_ed25519*|.admin-setup-code.txt|.DS_Store|*.sparsebundle) ]] && return 0
  return 1
}
# Built apps and installers (dist/ release output, downloaded test installers): rebuildable, and big.
build_output() {
  local p="$1" c
  for c in "${(@s:/:)p}"; do
    [[ "$c" == (dist|*.app|*.xcarchive|*.dSYM) ]] && return 0
  done
  [[ "${p:t}" == (#i)(*.dmg|*.exe|*.msi|*.msix|*.appx|*.appimage|*.deb|*.rpm|*.pkg|*.o|*.a|*.dylib) ]] && return 0
  return 1
}
RSYNC_EX=()
for e in node_modules .netlify .build DerivedData __pycache__ .cache .git .release-work .wrangler \
         .DS_Store .env '.env.*' '*.p12' '*.pfx' '*.p8' '*.pem' '*.key' '*.cer' '*.crt' '*.der' \
         '*.mobileprovision' '*.provisionprofile' '*[sS]ecret*' '*SECRET*' '*[tT]oken*' '*TOKEN*' \
         '*[cC]redential*' settings.local.json .dev.vars '*.keychain' '*.keychain-db' 'notarytool*' \
         'id_rsa*' 'id_ed25519*' .admin-setup-code.txt; do
  RSYNC_EX+=(--exclude "$e")
done

# Tar the NUL-separated paths in file $3 (relative to $1) into $2, minus anything skip_path refuses.
tar_list() {
  local dir="$1" out="$2" list="$3" p kept=0
  local filtered="$TMPW/filtered"
  : > "$filtered"
  while IFS= read -r -d '' p; do
    [[ -n "$p" ]] || continue
    if skip_path "$p"; then
      print -r -- "${dir:t}/$p" >> "$SKIPLOG"
    elif build_output "$p"; then
      print -r -- "${dir:t}/$p" >> "$BUILDLOG"
    elif [[ -e "$dir/$p" || -L "$dir/$p" ]]; then
      print -rn -- "$p"$'\0' >> "$filtered"; kept=$((kept+1))
    fi
  done < "$list"
  (( kept )) || return 0
  tar -C "$dir" -cf "$out" --null -T "$filtered"
}

# Save one checkout's state: branch, HEAD, uncommitted changes, untracked files, and gitignored
# notes worth keeping (HANDOFF*.md, .claude/plans). $1 checkout path, $2 output folder.
save_checkout() {
  local wt="$1" out="$2"
  mkdir -p "$out"
  local branch head
  branch="$(git -C "$wt" symbolic-ref --short -q HEAD || echo '(detached HEAD)')"
  head="$(git -C "$wt" rev-parse HEAD)"
  {
    print -r -- "Path:    $wt"
    print -r -- "Branch:  $branch"
    print -r -- "HEAD:    $head"
  } > "$out/info.txt"
  # A detached HEAD that no branch or tag contains isn't in the main bundle: save it on its own.
  if [[ "$branch" == "(detached HEAD)" && -z "$(git -C "$wt" for-each-ref --count=1 --contains "$head" 2>/dev/null)" ]]; then
    git -C "$wt" bundle create "$out/head.bundle" HEAD >/dev/null 2>&1
    print -r -- "Note:    this HEAD is on no branch; it is saved in head.bundle" >> "$out/info.txt"
  fi
  git -C "$wt" diff HEAD --binary > "$out/working-changes.patch"
  [[ -s "$out/working-changes.patch" ]] || rm -f "$out/working-changes.patch"
  local l="$TMPW/list"
  git -C "$wt" ls-files -z --others --exclude-standard > "$l"
  [[ -s "$l" ]] && tar_list "$wt" "$out/untracked-files.tar" "$l"
  : > "$l"
  local f
  for f in "$wt"/HANDOFF*.md(N.) "$wt"/.claude/plans(N/); do
    if [[ -d "$f" ]]; then
      (cd "$wt" && find .claude/plans -type f -print0) >> "$l"
    else
      git -C "$wt" ls-files --error-unmatch -- "${f:t}" >/dev/null 2>&1 || print -rn -- "${f:t}"$'\0' >> "$l"
    fi
  done
  [[ -s "$l" ]] && tar_list "$wt" "$out/ignored-notes.tar" "$l"
  return 0
}

# Back up one repo: a bundle of everything, then every checkout (main + worktrees).
# $1 repo path, $2 short name, $3 bundle file name
backup_repo() {
  local repo="$1" name="$2" bname="$3" out="$work/$2"
  mkdir -p "$out/worktrees"
  say "Bundling $name (every branch, tag and all history)..."
  git -C "$repo" for-each-ref --format='%(objectname) %(refname)' > "$out/refs.txt"
  if [[ -n "$prev_dir" && -f "$prev_dir/$name/$bname" && -f "$prev_dir/$name/refs.txt" ]] && cmp -s "$prev_dir/$name/refs.txt" "$out/refs.txt"; then
    ln "$prev_dir/$name/$bname" "$out/$bname"     # nothing changed since last time: reuse it
    say "  (no new commits since the previous backup; reused its bundle)"
  else
    git -C "$repo" bundle create "$out/$bname" --all >/dev/null 2>&1
  fi
  git -C "$repo" bundle verify "$out/$bname" >/dev/null 2>&1 || die "the $name bundle failed verification, so the backup was discarded."

  say "Saving uncommitted work in $name and its worktrees..."
  local line wt label b extra n=0 dirty=0
  local -a used
  : > "$out/worktrees.txt"
  while IFS= read -r line; do
    [[ "$line" == "worktree "* ]] || continue
    wt="${line#worktree }"
    [[ -d "$wt" ]] || continue
    if [[ "$wt" == "$repo" ]]; then label="main-checkout"; else label="${wt:t}"; fi
    while (( ${used[(Ie)$label]} )); do label="$label-x"; done
    used+=("$label")
    save_checkout "$wt" "$out/worktrees/$label"
    b="$(git -C "$wt" symbolic-ref --short -q HEAD || echo "(detached $(git -C "$wt" rev-parse --short HEAD))")"
    extra=""
    [[ -f "$out/worktrees/$label/working-changes.patch" ]] && extra+=" +changes"
    [[ -f "$out/worktrees/$label/untracked-files.tar" ]] && extra+=" +untracked"
    [[ -f "$out/worktrees/$label/ignored-notes.tar" ]] && extra+=" +notes"
    [[ -n "$extra" ]] && dirty=$((dirty+1))
    printf '%-40s %-45s %s%s\n' "$label" "$b" "$wt" "$extra" >> "$out/worktrees.txt"
    n=$((n+1))
  done < <(git -C "$repo" worktree list --porcelain)
  say "  $n checkouts, $dirty with uncommitted or untracked work"
}

backup_repo "$APP" app cedarlogic.bundle
if [[ -d "$SITE/.git" ]]; then
  backup_repo "$SITE" site cedarlogic-site.bundle
else
  say "  (no website repo at $SITE; skipped)"
fi

# Copy a folder, hard-linking files that haven't changed since the previous backup (saves space).
copy_dir() {
  local src="$1" name="$2" dst="$work/not-in-git/$2"; shift 2
  local link=()
  [[ -n "$prev_dir" && -d "$prev_dir/not-in-git/$name" ]] && link=(--link-dest="$prev_dir/not-in-git/$name")
  mkdir -p "$dst"
  rsync -a "${RSYNC_EX[@]}" "$@" "${link[@]}" "$src/" "$dst/"
}

say "Copying notes, Claude memory and straighten-vote..."
for m in "$HOME"/.claude/projects/(#i)*cedarlogic*/memory(N/); do
  copy_dir "$m" "claude-memory/${m:h:t}"
done
if [[ -f "$NOTES_FILE" ]]; then
  mkdir -p "$TMPW/notes" && cp -p "$NOTES_FILE" "$TMPW/notes/"
  copy_dir "$TMPW/notes" notes
else
  say "  (no $NOTES_FILE)"
fi
if [[ -d "$STRAIGHTEN" ]]; then
  copy_dir "$STRAIGHTEN" straighten-vote
else
  say "  (no $STRAIGHTEN)"
fi

# Small files identical to the previous backup's become hard links too.
if [[ -n "$prev_dir" ]]; then
  for f in "$work"/(^not-in-git)/**/*(N.); do
    rel="${f#$work/}"
    [[ -f "$prev_dir/$rel" ]] && cmp -s "$prev_dir/$rel" "$f" && ln -f "$prev_dir/$rel" "$f"
  done
fi
[[ -s "$SKIPLOG" ]] || rm -f "$SKIPLOG"
[[ -s "$BUILDLOG" ]] || rm -f "$BUILDLOG"

app_branch="$(git -C "$APP" symbolic-ref --short -q HEAD || echo '(detached HEAD)')"
app_head="$(git -C "$APP" rev-parse HEAD)"
nbranches="$(git -C "$APP" for-each-ref refs/heads | wc -l | tr -d ' ')"
ntags="$(git -C "$APP" for-each-ref refs/tags | wc -l | tr -d ' ')"
{
  print "Backed up:  $(date '+%Y-%m-%d %H:%M')"
  print "App repo:   $APP"
  print "  Branch:   $app_branch   HEAD: $app_head"
  print "  Branches: $nbranches   Tags: $ntags"
  print "  Remotes:"; git -C "$APP" remote -v | { grep '(fetch)' || true; } | sed 's/^/    /'
  print ""
  print "App checkouts (folder in app/worktrees, branch, path, what was saved):"
  sed 's/^/  /' "$work/app/worktrees.txt"
  if [[ -d "$work/site" ]]; then
    print ""
    print "Website repo: $SITE"
    print "  Branches: $(git -C "$SITE" for-each-ref refs/heads | wc -l | tr -d ' ')"
    print "  Remotes:"; git -C "$SITE" remote -v | { grep '(fetch)' || true; } | sed 's/^/    /'
    print ""
    print "Website checkouts (folder in site/worktrees, branch, path, what was saved):"
    sed 's/^/  /' "$work/site/worktrees.txt"
  fi
} > "$work/repo-state.txt"

cat > "$work/RESTORE.txt" <<EOF
HOW TO GET CEDARLOGIC BACK ON A NEW MAC
Backup made $(date '+%Y-%m-%d %H:%M'). The app's main checkout was on "$app_branch" (commit ${app_head[1,10]}).
repo-state.txt lists every checkout and worktree that was backed up.

1. Plug in the drive. Double-click "$IMAGE_FILE" on it.
2. Type the backup password (it's in Proton Pass). A disk called "$IMAGE_NAME" appears.
3. Open Terminal and point B at this dated folder:

     B="/Volumes/$IMAGE_NAME/${final:t}"
     mkdir -p ~/"Coding Projects/2026"

4. The app repo (every branch, tag and all history):

     git clone "\$B/app/cedarlogic.bundle" ~/"Coding Projects/2026/Cedarlogic"
     cd ~/"Coding Projects/2026/Cedarlogic"
     for r in \$(git for-each-ref --format='%(refname)' refs/remotes/origin | grep -v '^refs/remotes/origin/HEAD\$'); do git branch --track "\${r#refs/remotes/origin/}" "\$r" 2>/dev/null; done
     git remote rename origin bundle
     git remote add private $APP_URL
     git remote add origin $UPSTREAM_URL     # someone else's upstream: NEVER push to it
     git remote set-url --push origin DO-NOT-PUSH
     git fetch private

5. The website repo:

     git clone "\$B/site/cedarlogic-site.bundle" ~/"Coding Projects/2026/cedarlogic-site"
     cd ~/"Coding Projects/2026/cedarlogic-site"
     for r in \$(git for-each-ref --format='%(refname)' refs/remotes/origin | grep -v '^refs/remotes/origin/HEAD\$'); do git branch --track "\${r#refs/remotes/origin/}" "\$r" 2>/dev/null; done
     git remote set-url origin $SITE_URL
     git fetch origin
     npm install                     # node_modules isn't backed up; run "netlify link" again too

6. Uncommitted work. Every checkout has a folder under app/worktrees/ (or site/worktrees/).
   "main-checkout" is the repo folder itself; the others are worktrees. Its info.txt gives the old
   path, branch and commit. Only folders with working-changes.patch, untracked-files.tar or
   ignored-notes.tar hold anything to restore (repo-state.txt marks them +changes, +untracked, +notes).

   The main checkout:
     cd ~/"Coding Projects/2026/Cedarlogic"
     git checkout <branch from info.txt>
     git apply "\$B/app/worktrees/main-checkout/working-changes.patch"    # if that file is there
     tar -xf "\$B/app/worktrees/main-checkout/untracked-files.tar"        # if that file is there
     tar -xf "\$B/app/worktrees/main-checkout/ignored-notes.tar"          # HANDOFF.md etc., if there

   A worktree (W = its folder name, e.g. mac-usage; P = the path in its info.txt):
     cd ~/"Coding Projects/2026/Cedarlogic"
     git worktree add "P" <branch from info.txt>       # or the HEAD commit if it was detached
     cd "P"
     git apply "\$B/app/worktrees/W/working-changes.patch"
     tar -xf "\$B/app/worktrees/W/untracked-files.tar"
   If info.txt says the HEAD is on no branch, first run:  git fetch "\$B/app/worktrees/W/head.bundle" HEAD
   The website's worktrees (cedarlogic-site-* folders) work the same way from cedarlogic-site.

7. Claude's memory (one folder per project path):

     for d in "\$B/not-in-git/claude-memory/"*; do mkdir -p ~/.claude/projects/"\${d##*/}"; cp -R "\$d/" ~/.claude/projects/"\${d##*/}"/memory; done

   (If the repo path changed, rename the folder to match: it is the repo path with every character
   that isn't a letter or digit turned into "-".)

8. Project notes and the Tidy test material:

     cp "\$B/not-in-git/notes/CedarLogic-Project-Notes.md" ~/"Coding Projects/2026/"
     cp -R "\$B/not-in-git/straighten-vote" ~/"Coding Projects/2026/straighten-vote"

9. Eject the disk "$IMAGE_NAME" when done.

NOT ON THIS DRIVE ON PURPOSE: the backup password itself (Proton Pass). The Mac update-signing keys
(Sparkle EdDSA, and the Windows/Linux preview key) have their own encrypted backup in iCloud Drive,
folder "CedarLogic Keys"; restore them with
     bash ~/Library/Mobile\ Documents/com~apple~CloudDocs/CedarLogic\ Keys/signing-keys.sh restore
Also left out: the Apple Developer ID certificate and notarytool profile, Netlify / Cloudflare / GitHub
tokens, any .env file, .p12 / .p8 / .pem / .key files, .claude/settings.local.json, node_modules,
.netlify, .release-work scratch folders and build output (dist/ folders, built apps, .dmg/.exe/.AppImage
installers: rebuild them, or download them from GitHub Releases). Sign in again and re-create the rest
from Proton Pass. skipped-for-safety.txt, if present, lists files left out because their names looked
secret; skipped-build-output.txt lists the build output left out.
EOF

mv "$work" "$final"

# ---------- keep the newest $KEEP, only inside the image ----------

all=()
for d in "$MP"/*(N/on); do
  [[ "${d:h}" == "$MP" && "${d:t}" =~ $STAMP_RE ]] && all+=("$d")
done
pruned=0
if (( ${#all} > KEEP )); then
  for d in "${all[@]:0:$(( ${#all} - KEEP ))}"; do
    [[ "$d" == "$MP"/* && "${d:t}" =~ $STAMP_RE ]] && rm -rf -- "$d" && pruned=$((pruned+1))
  done
fi

# ---------- record and summarize ----------

mkdir -p "$SUPPORT_DIR"
date +%s > "$LAST_FILE"
size_folder="$(du -sh "$final" | awk '{print $1}')"
size_image="$(du -sh "$IMAGE" 2>/dev/null | awk '{print $1}')"
kept=$(( ${#all} - pruned ))
h_success || true

say ""
say "Backup done."
say "  Drive:      ${DRIVE:t}"
say "  Folder:     ${final:t}  ($size_folder counted on its own; the whole image is now $size_image on the drive)"
say "  Backed up:  app ($nbranches branches, $ntags tags, all history, every worktree's uncommitted work),"
say "              website, Claude memory, project notes, straighten-vote"
say "  Kept:       $kept dated folders (newest $KEEP are kept)"
say "  Last backup on this drive: ${prev_name:-none before this one}"
say "  Password:   it's in Proton Pass, right? Without it this backup can't be opened."

record_drive
if [[ "$MODE" == auto ]]; then
  RESULT="backed up to \"${DRIVE:t}\" (${final:t})"
  exit 0
fi

# Offer to save the password so the nightly backup can open the image by itself.
if [[ -z "$TEST_PASS" && -t 0 && "$PW_FROM" == typed ]]; then
  say ""
  if kc_has; then
    q="The password saved in this Mac's keychain is out of date. Save the one you just typed, so the nightly backup works? [Y/n] "
  else
    q="Let it back up automatically each night? This saves the password in this Mac's keychain [Y/n] "
  fi
  ans=""
  read -r "ans?$q" || ans=n
  if [[ "$ans" != [nN]* ]]; then
    if kc_store "$PW"; then
      say "Saved in this Mac's keychain. (Keep the Proton Pass copy: it's the one that opens the backup on another Mac.)"
    else
      say "Couldn't save it. Try later with --remember-password."
    fi
  else
    say "Not saved. The nightly backup will skip CedarLogic. Save it later with --remember-password."
  fi
fi
if [[ -z "$TEST_PASS" ]] && kc_has && ! launchctl print "gui/$(id -u)/$NIGHTLY_LABEL" >/dev/null 2>&1; then
  say "Nightly backups are off. Turn them on with:  ~/\"Coding Projects/backups/install-nightly.sh\""
fi
