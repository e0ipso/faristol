#!/usr/bin/env bash
# Tests tools/check-workflows.py: the real workflows pass and each broken rule fails.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
check=("python3" "$root/tools/check-workflows.py")
dir=$(mktemp -d)
trap 'rm -rf -- "$dir"' EXIT
failures=0

good() {
    cat <<'YAML'
name: Good
on: push
permissions: {}
jobs:
  test:
    runs-on: ubuntu-latest
    timeout-minutes: 10
    permissions:
      contents: read
    steps:
      - uses: actions/checkout@3d3c42e5aac5ba805825da76410c181273ba90b1 # v7.0.1
        with:
          persist-credentials: false
      - run: true
YAML
}

expect() { # pass|fail name file [message the failure must print]
    local status=0
    "${check[@]}" "$3" > "$dir/out" 2>&1 || status=$?
    if { [ "$1" = pass ] && [ "$status" -eq 0 ]; } ||
        { [ "$1" = fail ] && [ "$status" -eq 1 ] && grep -qF -- "$4" "$dir/out"; }; then
        echo "ok - $2"
    else
        echo "not ok - $2 (exit $status)"
        sed 's/^/    /' "$dir/out"
        failures=$((failures + 1))
    fi
}

case_file() { # name sed-expression message
    good | sed "$2" > "$dir/case.yml"
    expect fail "$1" "$dir/case.yml" "$3"
}

good > "$dir/good.yml"
expect pass 'a hardened workflow passes' "$dir/good.yml"
for workflow in "$root"/.github/workflows/*.yml; do
    expect pass "${workflow#"$root"/} passes" "$workflow"
done
case_file 'a tag instead of a SHA fails' 's/@3d3c42e5aac5ba805825da76410c181273ba90b1/@v7/' 'is not pinned to a full commit SHA'
case_file 'a short SHA fails' 's/@3d3c42e5aac5ba805825da76410c181273ba90b1/@3d3c42e/' 'is not pinned to a full commit SHA'
case_file 'a missing version comment fails' 's/ # v7.0.1//' 'has no version comment'
case_file 'workflow write permissions fail' 's/^permissions: {}/permissions: write-all/' 'does not set permissions: {}'
case_file 'missing workflow permissions fail' '/^permissions: {}/d' 'does not set permissions: {}'
case_file 'missing job permissions fail' '/^    permissions:/,/^      contents: read/d' 'does not state its own permissions'
case_file 'a missing job timeout fails' '/timeout-minutes/d' 'has no timeout-minutes'
case_file 'persisted checkout credentials fail' 's/persist-credentials: false/persist-credentials: true/' 'without persist-credentials: false'
case_file 'a checkout without persist-credentials fails' '/with:/,/persist-credentials/d' 'without persist-credentials: false'

[ "$failures" -eq 0 ] || { echo "$failures test(s) failed" >&2; exit 1; }
echo 'all workflow check tests passed'
