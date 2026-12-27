#!/bin/bash
# check_main_green (scripts/release-lib.sh) against made-up GitHub answers:
# CL_WAIVE_JOBS lets a release go ahead past a CI job GitHub never ran, and
# never past one that ran and failed. Runs `gh`'s --jq filters with the real
# jq on canned JSON, so the filters themselves are checked; nothing is asked
# of GitHub.
#
#   bash scripts/tests/waive-jobs-check.sh
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

# A stand-in for gh: `run list` answers $WORK/runs.json (or, with --workflow,
# a run id), `run view` answers $WORK/jobs.json; --jq goes through jq.
mkdir -p "$WORK/bin"
cat > "$WORK/bin/gh" <<'GH'
#!/bin/bash
filter="" workflow=""
args=("$@")
for ((i = 0; i < ${#args[@]}; i++)); do
	case "${args[$i]}" in
		--jq) filter="${args[$((i + 1))]}" ;;
		--workflow) workflow="${args[$((i + 1))]}" ;;
	esac
done
case "$1 $2" in
	"run list") if [ -n "$workflow" ]; then json='[{"databaseId": 42}]'; else json=$(cat "$GH_WORK/runs.json"); fi ;;
	"run view") json=$(cat "$GH_WORK/jobs.json") ;;
	*) echo "stand-in gh: not expected: $*" >&2; exit 1 ;;
esac
if [ -n "$filter" ]; then jq -r "$filter" <<<"$json"; else echo "$json"; fi
GH
chmod +x "$WORK/bin/gh"
export GH_WORK="$WORK" PATH="$WORK/bin:$PATH" ME=waive-check

# shellcheck source=scripts/release-lib.sh
source "$ROOT/scripts/release-lib.sh"

passed=0 failed=0
expect() {   # what want(0 green, 1 not) runs jobs waive
	echo "$3" > "$WORK/runs.json"
	echo "$4" > "$WORK/jobs.json"
	local got=0
	CL_WAIVE_JOBS="$5" check_main_green owner/repo abc123 2> "$WORK/log" || got=1
	if [ "$got" = "$2" ]; then passed=$((passed + 1)); echo "PASS $1"
	else failed=$((failed + 1)); echo "FAIL $1 (wanted $2, got $got)"; sed 's/^/    /' "$WORK/log"; fi
}

CI_FAILED='[{"workflowName": "CI", "status": "completed", "conclusion": "failure"},
            {"workflowName": "Core hardening", "status": "completed", "conclusion": "success"}]'
ALL_GREEN='[{"workflowName": "CI", "status": "completed", "conclusion": "success"},
            {"workflowName": "Core hardening", "status": "completed", "conclusion": "success"}]'
NEVER_RAN='{"jobs": [{"name": "skia / Skia (macos)", "conclusion": "failure", "steps": []},
                     {"name": "Linux", "conclusion": "success", "steps": [{"name": "Build", "conclusion": "success"}]}]}'
RAN_AND_FAILED='{"jobs": [{"name": "skia / Skia (macos)", "conclusion": "failure",
                           "steps": [{"name": "Set up job", "conclusion": "success"}, {"name": "Build", "conclusion": "failure"}]}]}'
OTHER_FAILED='{"jobs": [{"name": "skia / Skia (macos)", "conclusion": "failure", "steps": []},
                        {"name": "Linux", "conclusion": "failure", "steps": [{"name": "Test", "conclusion": "failure"}]}]}'
CANCELLED='{"jobs": [{"name": "skia / Skia (macos)", "conclusion": "cancelled", "steps": [{"name": "Set up job", "conclusion": "cancelled"}]}]}'

expect "every run green: green" 0 "$ALL_GREEN" '{"jobs": []}' ""
expect "CI failed, nothing waived: not green" 1 "$CI_FAILED" "$NEVER_RAN" ""
expect "the waived job never ran a step: green" 0 "$CI_FAILED" "$NEVER_RAN" "skia / Skia (macos)"
expect "the waived job was cancelled by GitHub: green" 0 "$CI_FAILED" "$CANCELLED" "skia / Skia (macos)"
expect "the waived job ran and failed a step: not green" 1 "$CI_FAILED" "$RAN_AND_FAILED" "skia / Skia (macos)"
expect "another job failed too: not green" 1 "$CI_FAILED" "$OTHER_FAILED" "skia / Skia (macos)"
expect "a name that only starts the same: not waived" 1 "$CI_FAILED" "$NEVER_RAN" "skia"
expect "one of several names: waived" 0 "$CI_FAILED" "$NEVER_RAN" "Windows;skia / Skia (macos)"
expect "another workflow failed: not green, waiver or not" 1 \
	'[{"workflowName": "CI", "status": "completed", "conclusion": "success"},
	  {"workflowName": "Core hardening", "status": "completed", "conclusion": "failure"}]' "$NEVER_RAN" "skia / Skia (macos)"
expect "still running: not green" 1 \
	'[{"workflowName": "CI", "status": "in_progress", "conclusion": null}]' "$NEVER_RAN" "skia / Skia (macos)"

echo "waive-jobs check: $passed passed, $failed failed"
[ "$failed" = 0 ]
