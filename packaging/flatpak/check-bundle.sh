#!/usr/bin/env bash
# Checks one built Faristol Flatpak bundle in a new, temporary Flatpak installation. It sets
# HOME, XDG_RUNTIME_DIR, FLATPAK_USER_DIR and FLATPAK_SYSTEM_DIR to temporary directories, so
# it does not read or change the Flatpak installations of the host. It installs the KDE
# runtime that the manifest names from Flathub into the temporary installation.
#
#   check-bundle.sh --version <semver> --bundle <file>
#
# 1. The bundle installs, and flatpak info names the app, branch stable and arch x86_64.
# 2. The app's permissions are the finish-args of com.canpicasoft.faristol.json plus the
#    defaults that the KDE runtime adds to every app built on it.
# 3. The installed AppStream file names the release version.
# 4. The app starts offscreen and is still running after FARISTOL_START_SECONDS (default 30),
#    with no load errors in its log.
#
# Requires flatpak, jq, dbus-run-session and timeout, and network access to Flathub.
#
# Exit status: 0 every check passed, 1 a check failed, 2 usage error.
set -euo pipefail

here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
app_id=com.canpicasoft.faristol
manifest="$here/$app_id.json"
seconds=${FARISTOL_START_SECONDS:-30}

usage() { echo "usage: $0 --version <semver> --bundle <file>"; }
version='' bundle=''
while [ $# -gt 0 ]; do
    case "$1" in
        --version|--bundle)
            [ $# -ge 2 ] || { usage >&2; exit 2; }
            case "$1" in --version) version=$2 ;; --bundle) bundle=$2 ;; esac
            shift 2 ;;
        -h|--help) usage; exit 0 ;;
        *) usage >&2; exit 2 ;;
    esac
done
if [ -z "$version" ] || [ ! -f "$bundle" ]; then usage >&2; exit 2; fi
# native-version.sh treats an option such as --help as a request, not a version.
[[ $version != -* ]] || { printf '%s is not a version.\n' "$version" >&2; exit 2; }
"$here/../scripts/native-version.sh" "$version" >/dev/null || exit 2
bundle=$(realpath -- "$bundle")

fail() { echo "FAIL: $*" >&2; exit 1; }
pass() { echo "ok: $*"; }

for tool in flatpak jq dbus-run-session timeout; do
    command -v "$tool" >/dev/null || fail "install $tool before checking the bundle"
done

# expected_permissions: the finish-args of the manifest as sorted "section/key=value" lines.
expected_permissions() {
    jq -r '."finish-args"[]' "$manifest" | while IFS= read -r arg; do
        option=${arg%%=*} value=${arg#*=}
        case "$option" in
            --share) echo "Context/shared=$value" ;;
            --socket) echo "Context/sockets=$value" ;;
            --device) echo "Context/devices=$value" ;;
            --filesystem) echo "Context/filesystems=$value" ;;
            --persist) echo "Context/persistent=$value" ;;
            --talk-name) echo "Session Bus Policy/$value=talk" ;;
            --own-name) echo "Session Bus Policy/$value=own" ;;
            --system-talk-name) echo "System Bus Policy/$value=talk" ;;
            --system-own-name) echo "System Bus Policy/$value=own" ;;
            *) echo "unsupported finish-arg $arg" >&2; return 1 ;;
        esac
    done | LC_ALL=C sort
}

# metadata_permissions <ref>: the permission sections of the installed metadata of <ref> as
# "section/key=value" lines, one line per item of a ";" list in [Context].
metadata_permissions() {
    flatpak info --user --show-metadata "$1" | awk '
        /^\[.*\]$/ { section = substr($0, 2, length($0) - 2); next }
        section !~ /^(Context|Session Bus Policy|System Bus Policy)$/ { next }
        /=/ {
            key = substr($0, 1, index($0, "=") - 1); value = substr($0, index($0, "=") + 1)
            sub(/ +$/, "", key); sub(/^ +/, "", value)
            if (section != "Context") { print section "/" key "=" value; next }
            n = split(value, items, ";")
            for (i = 1; i <= n; i++) if (items[i] != "") print section "/" key "=" items[i]
        }'
}

# fold_fallback_x11: Flatpak 1.16 stores --socket=fallback-x11 as the x11 and fallback-x11
# sockets, and Flatpak 1.18 as fallback-x11 only. In a set of "section/key=value" lines that
# has fallback-x11, x11 is dropped, so both forms compare equal.
fold_fallback_x11() {
    awk '{ line[NR] = $0 } $0 == "Context/sockets=fallback-x11" { fallback = 1 }
        END { for (i = 1; i <= NR; i++) if (!fallback || line[i] != "Context/sockets=x11") print line[i] }'
}

# cleanup: on a desktop host, flatpak run starts xdg-document-portal, which mounts its FUSE file
# system at $XDG_RUNTIME_DIR/doc and can keep it after the run. Unmount it before removing the
# temporary directory, and never let the cleanup change the exit status of the checks.
cleanup() {
    local doc="$work/runtime/doc"
    if mountpoint -q -- "$doc" 2>/dev/null; then
        fusermount3 -uz -- "$doc" 2>/dev/null || fusermount -uz -- "$doc" 2>/dev/null || true
    fi
    rm -rf -- "$work" 2>/dev/null || echo "warning: cannot remove $work" >&2
}
work=$(mktemp -d)
trap cleanup EXIT
mkdir -p -- "$work/home" "$work/runtime" "$work/user" "$work/system"
chmod 0700 "$work/runtime"
export HOME="$work/home" XDG_RUNTIME_DIR="$work/runtime"
export FLATPAK_USER_DIR="$work/user" FLATPAK_SYSTEM_DIR="$work/system"
unset XDG_DATA_HOME XDG_CONFIG_HOME XDG_CACHE_HOME XDG_STATE_HOME DBUS_SESSION_BUS_ADDRESS
log="$work/faristol.log"

runtime=$(jq -r '"\(.runtime)/x86_64/\(."runtime-version")"' "$manifest")
flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo \
    || fail "cannot add the Flathub remote"
flatpak install --user --noninteractive flathub "$runtime" || fail "cannot install $runtime"
flatpak install --user --noninteractive --bundle "$bundle" || fail "cannot install $bundle"

ref=$(flatpak info --user --show-ref "$app_id") || fail "flatpak info cannot find $app_id"
[ "$ref" = "app/$app_id/x86_64/stable" ] || fail "the installed ref is $ref, expected app/$app_id/x86_64/stable"
pass "metadata $app_id/x86_64/stable"

expected=$(expected_permissions) || fail "cannot read the finish-args of $manifest"
defaults=$(metadata_permissions "$runtime") || fail "cannot read the metadata of $runtime"
expected=$(printf '%s\n' "$expected" "$defaults" | grep -v '^$' | fold_fallback_x11 | LC_ALL=C sort -u)
actual=$(metadata_permissions "$app_id" | fold_fallback_x11 | LC_ALL=C sort -u) \
    || fail "cannot read the metadata of $app_id"
if [ "$actual" != "$expected" ]; then
    diff <(printf '%s\n' "$expected") <(printf '%s\n' "$actual") >&2 || true
    fail "the permissions differ from the manifest finish-args and runtime defaults (< expected, > installed)"
fi
pass "permissions match the manifest finish-args and the $runtime defaults"

metainfo="$(flatpak info --user --show-location "$app_id")/files/share/metainfo/$app_id.metainfo.xml"
grep -qF "<release version=\"$version\"" "$metainfo" || fail "the AppStream file does not name release $version"
pass "metainfo names release $version"

status=0
timeout --kill-after=10 "$seconds" dbus-run-session -- flatpak run --user \
    --env=QT_QPA_PLATFORM=offscreen --env=QT_QUICK_BACKEND=software "$app_id" >"$log" 2>&1 || status=$?
if [ "$status" -ne 124 ]; then
    cat "$log" >&2
    fail "faristol exited with status $status within ${seconds}s"
fi
problems=$(grep -E 'is not installed|is not a type|Cannot start the window|Cannot load library|failed to load|module .* plugin .* not found|QQmlApplicationEngine failed' "$log" || true)
[ -z "$problems" ] || { printf '%s\n' "$problems" >&2; fail "faristol reported load errors"; }
pass "faristol started offscreen"
