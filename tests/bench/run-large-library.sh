#!/bin/sh
# Runs the large library benchmark (JOPL-0207): writes a generated Joplin sync folder into a new
# temporary directory, reads it once so the page cache is warm, runs tst_large_library.qml on it
# offscreen, and deletes the directory. The exit status is the benchmark's: nonzero when a
# budget fails.
#
#   run-large-library.sh BENCH_BINARY [SCALE [SEED]]
#
# SCALE 1 (the default) is 100,000 notes and 2 GB of Markdown; FARISTOL_BENCH_SCALE also sets it.
# FARISTOL_BENCH_STEP_LIMIT is the longest wait for one measured step, in seconds (default 1800).
set -eu

if [ $# -lt 1 ] || [ $# -gt 3 ]; then
    echo "usage: $0 BENCH_BINARY [SCALE [SEED]]" >&2
    exit 2
fi
bench=$1
scale=${2:-${FARISTOL_BENCH_SCALE:-1}}
seed=${3:-207}
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)

work=$(mktemp -d "${TMPDIR:-/tmp}/faristol-large-library.XXXXXX")
trap 'rm -rf "$work"' EXIT
trap 'exit 130' INT TERM

started=$(date +%s)
python3 -I "$here/generate_library.py" --scale "$scale" --seed "$seed" "$work/library"
echo "Generated in $(($(date +%s) - started)) s: $(du -sh "$work/library" | cut -f1)"
find "$work/library/sync" -type f -exec cat {} + >/dev/null

# A desktop-sized offscreen screen, so the window has its wide layout with the sidebar.
printf '%s\n' '{"screens": [{"name": "bench", "x": 0, "y": 0, "width": 1920, "height": 1080, "logicalDpi": 96, "logicalBaseDpi": 96, "dpr": 1}]}' >"$work/screen.json"

status=0
# TMPDIR keeps the harness settings in the work directory, so they go with it.
TMPDIR="$work" FARISTOL_BENCH_LIBRARY="$work/library" QT_QPA_PLATFORM="offscreen:configfile=$work/screen.json" \
    QT_QUICK_BACKEND=software \
    QT_QUICK_CONTROLS_STYLE=org.kde.desktop QSG_RENDER_LOOP=basic \
    "$bench" -input "$here/tst_large_library.qml" || status=$?
exit "$status"
