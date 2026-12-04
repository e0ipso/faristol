#!/usr/bin/env bash
# Tests Conventional Commits and the repository's message policy through
# .husky/commit-msg. Needs `npm ci` first.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
cd "$root"
dir=$(mktemp -d)
trap 'rm -rf -- "$dir"' EXIT
failures=0

expect() { # accept|reject name message [rule]
    local status=0 rule=${4:-}
    printf '%s\n' "$3" > "$dir/COMMIT_EDITMSG"
    sh .husky/commit-msg "$dir/COMMIT_EDITMSG" > "$dir/out" 2>&1 || status=$?
    if { [ "$1" = accept ] && [ "$status" -eq 0 ]; } || { [ "$1" = reject ] && [ "$status" -ne 0 ] &&
        grep -q 'found [1-9][0-9]* problems' "$dir/out" &&
        { [ -z "$rule" ] || grep -qF "[$rule]" "$dir/out"; }; }; then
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
expect reject 'a co-author trailer' $'fix: reopen the note\n\nCo-authored-by: Pat <pat@example.com>' no-ai-generated
expect reject 'an AI assistance trailer' $'fix: reopen the note\n\nAssisted-by: Claude' no-ai-generated
expect reject 'an AI sign-off' $'fix: reopen the note\n\nSigned-off-by: Copilot' no-ai-generated
expect reject 'a tool-specific trailer' $'fix: reopen the note\n\nCodex-Session: abc' no-ai-generated
expect reject 'a generated credit line' $'fix: reopen the note\n\nGenerated with Claude Code' no-ai-generated
expect accept 'a human sign-off' $'fix: reopen the note\n\nSigned-off-by: Pat <pat@example.com>'
expect accept 'a tool name inside another word' $'fix: reopen the note\n\nSigned-off-by: Ampère <pat@example.com>'
expect reject 'a ticket ID in the subject' 'fix: reopen the note (JOPL-0001)' no-ticket-references
expect reject 'a lowercase ticket ID in the body' $'fix: reopen the note\n\nSee jopl-0001.' no-ticket-references
expect reject 'a ticket ID in a trailer' $'fix: reopen the note\n\nRefs: JOPL-0001' no-ticket-references
expect accept 'a clean merge' "Merge branch 'topic'"
expect reject 'a merge with an AI trailer' $'Merge branch topic\n\nMade-with: Claude' no-ai-generated
expect reject 'a merge with a ticket ID' "Merge branch 'JOPL-0001-topic'" no-ticket-references
expect accept 'a clean revert' 'Revert "fix: reopen the note"'
expect reject 'a revert with an AI trailer' $'Revert "fix: reopen the note"\n\nGenerated-by: Codex' no-ai-generated
expect reject 'a revert with a ticket ID' 'Revert "fix: reopen the note (JOPL-0001)"' no-ticket-references
expect reject 'a fixup with a ticket ID' 'fixup! fix: reopen the note (JOPL-0001)' no-ticket-references
expect reject 'a merge line in an invalid message body' $'reopen the note\n\nMerge branch topic' type-empty

[ "$failures" -eq 0 ] || { echo "$failures test(s) failed" >&2; exit 1; }
echo 'all commit message tests passed'
