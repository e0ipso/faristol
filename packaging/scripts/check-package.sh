#!/usr/bin/env bash
# Checks one built package in a clean system of its distribution: the "target" stage of its
# format's image, as root. It must not run on a developer's machine, since it installs the
# package there.
#
#   check-package.sh --format <id> --version <semver> --package <file> --probe <file>
#
# 1. The package's own metadata names joplin-folio, the native version and the architecture.
# 2. Its payload is packaging/installed-files.txt plus any package-specific license
#    files and what pkg_extra allows.
# 3. It installs with its declared dependencies only.
# 4. appstreamcli and desktop-file-validate accept the installed metadata, and the AppStream
#    file names the release version.
# 5. Every row of packaging/runtime-modules.txt is installed and the probe imports each QML
#    module with the installed Qt runtime.
# 6. The installed app starts offscreen as an unprivileged user and is still running after
#    FOLIO_START_SECONDS (default 30).
# 7. The installed app exports its connection settings and issues an OAuth token over
#    certificate-verified loopback HTTPS using the distribution's Qt TLS backend.
#
# Exit status: 0 every check passed, 1 a check failed, 2 usage error.
set -euo pipefail

here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
packaging=$(dirname -- "$here")
source "$here/formats.sh"

usage() { echo "usage: $0 --format <id> --version <semver> --package <file> --probe <file>"; }
format='' version='' package='' probe=''
while [ $# -gt 0 ]; do
    case "$1" in
        --format|--version|--package|--probe)
            [ $# -ge 2 ] || { usage >&2; exit 2; }
            case "$1" in
                --format) format=$2 ;; --version) version=$2 ;; --package) package=$2 ;; --probe) probe=$2 ;;
            esac
            shift 2 ;;
        -h|--help) usage; exit 0 ;;
        *) usage >&2; exit 2 ;;
    esac
done
if [ -z "$format" ] || [ -z "$version" ] || [ ! -f "$package" ] || [ ! -x "$probe" ]; then usage >&2; exit 2; fi
family=$(format_field "$format" family) || exit 2
native=$(format_render "$format" native_version "$version") || exit 2
architecture=$(format_field "$format" architecture) || exit 2
qml_dir=$(format_field "$format" qml_dir) || exit 2
plugin_dir=$(format_field "$format" plugin_dir) || exit 2
# shellcheck source=pkg-deb.sh
source "$here/pkg-$family.sh"
app_id=com.canpicasoft.joplin-folio
seconds=${FOLIO_START_SECONDS:-30}

fail() { echo "FAIL: $*" >&2; exit 1; }
pass() { echo "ok: $*"; }
# rows FILE: the non-comment, non-blank lines of FILE.
rows() { grep -v -e '^#' -e '^[[:space:]]*$' "$1"; }

identity=$(pkg_identity "$package") || fail "cannot read the identity of $package"
[ "$identity" = "joplin-folio|$native|$architecture" ] \
    || fail "$package is $identity, expected joplin-folio|$native|$architecture"
pass "identity $identity"

expected=$(
    {
        rows "$packaging/installed-files.txt" | sed 's|^|usr/|'
        case "$family" in
            rpm|arch) echo 'usr/share/licenses/joplin-folio/LICENSE' ;;
        esac
    } | LC_ALL=C sort
)
payload=$(pkg_files "$package") || fail "cannot list the payload of $package"
actual=$(grep -Ev "$(pkg_extra)" <<<"$payload" | LC_ALL=C sort || true)
if [ "$actual" != "$expected" ]; then
    diff <(printf '%s\n' "$expected") <(printf '%s\n' "$actual") >&2 || true
    fail "the payload differs from the expected files (< expected, > packaged)"
fi
pass "payload matches packaging/installed-files.txt"

pkg_install "$package" || fail "cannot install $package"
while IFS= read -r file; do
    [ -f "/usr/$file" ] || fail "/usr/$file is not installed"
done < <(rows "$packaging/installed-files.txt")
pass "installed $(basename -- "$package")"

appstreamcli validate --no-net "/usr/share/metainfo/$app_id.metainfo.xml" || fail "appstreamcli validate"
grep -q "<release version=\"$version\"" "/usr/share/metainfo/$app_id.metainfo.xml" \
    || fail "the AppStream file does not name release $version"
desktop-file-validate "/usr/share/applications/$app_id.desktop" || fail "desktop-file-validate"
pass "metadata validates and names release $version"

modules=()
while IFS=$'\t' read -r kind path; do
    case "$kind" in
        qml) modules+=("$path"); [ -f "$qml_dir/${path//.//}/qmldir" ] || fail "QML module $path is not installed in $qml_dir" ;;
        plugin) [ -f "$plugin_dir/$path" ] || fail "Qt plugin $path is not installed in $plugin_dir" ;;
        *) fail "packaging/runtime-modules.txt: unknown kind '$kind'" ;;
    esac
done < <(rows "$packaging/runtime-modules.txt")
pass "every row of packaging/runtime-modules.txt is installed"

# Run the checks as an unprivileged user with a disposable profile and software rendering.
home=$(mktemp -d)
runtime=$(mktemp -d)
log=$(mktemp)
trap 'rm -rf -- "$home" "$runtime" "$log"' EXIT
chmod 0700 "$runtime"
chown 65534:65534 "$home" "$runtime"
unprivileged=(setpriv --reuid=65534 --regid=65534 --clear-groups env -i PATH=/usr/bin:/bin HOME="$home"
    XDG_RUNTIME_DIR="$runtime" LANG=C.UTF-8 QT_QUICK_BACKEND=software)
offscreen=("${unprivileged[@]}" QT_QPA_PLATFORM=offscreen)
"${offscreen[@]}" timeout --kill-after=10 "$seconds" "$probe" "${modules[@]}" || fail "cannot import the installed QML modules"
pass "imported every QML module of packaging/runtime-modules.txt"

status=0
"${offscreen[@]}" timeout --kill-after=10 "$seconds" /usr/bin/joplin-folio > "$log" 2>&1 || status=$?
if [ "$status" -ne 124 ]; then
    cat "$log" >&2
    fail "joplin-folio exited with status $status within ${seconds}s"
fi
problems=$(grep -E 'is not installed|is not a type|Cannot start the window|Cannot load library|failed to load|module .* plugin .* not found|QQmlApplicationEngine failed' "$log" || true)
[ -z "$problems" ] || { printf '%s\n' "$problems" >&2; fail "joplin-folio reported load errors"; }
pass "joplin-folio started offscreen"

# Xvfb and a private accessibility bus let the checker drive the ordinary API settings UI.
"${unprivileged[@]}" QT_QPA_PLATFORM=xcb timeout --kill-after=10 120 \
    xvfb-run -a dbus-run-session -- python3 -u "$packaging/smoke/https-oauth-check.py" "$plugin_dir" \
    || fail "installed HTTPS and OAuth smoke check"
