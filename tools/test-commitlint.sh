#!/usr/bin/env bash
# Tests the commit message check: .husky/commit-msg with commitlint.config.js accepts
# Conventional Commits and rejects other messages. Needs `npm ci` first.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
cd "$root"
dir=$(mktemp -d)
trap 'rm -rf -- "$dir"' EXIT
failures=0

expect() { # accept|reject name message
    local status=0
    printf '%s\n' "$3" > "$dir/COMMIT_EDITMSG"
    sh .husky/commit-msg "$dir/COMMIT_EDITMSG" > "$dir/out" 2>&1 || status=$?
    if { [ "$1" = accept ] && [ "$status" -eq 0 ]; } || { [ "$1" = reject ] && [ "$status" -ne 0 ] &&
        grep -q 'found [1-9][0-9]* problems' "$dir/out"; }; then
        echo "ok - $2"
    else
        echo "not ok - $2 (exit $status)"
        sed 's/^/    /' "$dir/out"
        failures=$((failures + 1))
    fi
}

expect accept 'a feature' 'feat: open notes from the command line'
expect accept 'a scoped fix with a body' $'fix(search): keep the query after a sync\n\nThe index reloads in place.'
expect accept 'a breaking change' 'feat!: drop the Qt 6.5 build'
expect reject 'no type' 'open notes from the command line'
expect reject 'an unknown type' 'feature: open notes from the command line'
expect reject 'an empty subject' 'fix: '
expect reject 'an upper-case type' 'Fix: keep the query after a sync'
expect reject 'a header over 100 characters' "fix: $(printf 'x%.0s' {1..100})"

[ "$failures" -eq 0 ] || { echo "$failures test(s) failed" >&2; exit 1; }
echo 'all commit message tests passed'
