#!/usr/bin/env bash
# Builds one native package inside the "build" stage of its format's image. As the unprivileged
# user "builder", the distribution's own tool (dpkg-buildpackage, rpmbuild or makepkg)
# configures and builds Faristol with the release version, runs the full ctest in its check step
# (unless --skip-tests), installs it into its staging directory and packs the package from there.
#
#   build-package.sh --format <id> --version <semver> --source <dir> --output <dir> --probe <file>
#                    [--skip-tests]
#
# SOURCE is a read-only tree of the tracked files; OUTPUT receives the package named by the
# format's filename template, owned like OUTPUT itself. PROBE receives the QML import checker
# to run in the target container. container-check.sh runs this script as root.
# Environment: FARISTOL_PACKAGE_JOBS (build parallelism, default: the number of processors) and
# SOURCE_DATE_EPOCH.
#
# pkg-<family>.sh is the adapter of each package family. Sourcing it defines
#   pkg_extra                 prints an ERE of payload paths the distribution adds (documentation,
#                             metadata), allowed beyond packaging/installed-files.txt
#   pkg_build SOURCE VERSION STYLED FILENAME JOBS TESTS
#                             builds SOURCE (a writable copy), tests it when TESTS is "yes"
#                             (not when "no") and leaves FILENAME next to it; STYLED is VERSION
#                             in the format's version style
#   pkg_identity FILE         prints NAME|NATIVE-VERSION|ARCHITECTURE from the package itself
#   pkg_files FILE            prints the payload's files and links, without the leading /
#   pkg_install FILE          installs FILE and its dependencies, as root
set -euo pipefail

here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
source "$here/formats.sh"

usage() { echo "usage: $0 --format <id> --version <semver> --source <dir> --output <dir> --probe <file> [--skip-tests]"; }
format='' version='' source_dir='' output='' probe='' tests=yes
while [ $# -gt 0 ]; do
    case "$1" in
        --format|--version|--source|--output|--probe)
            [ $# -ge 2 ] || { usage >&2; exit 2; }
            case "$1" in
                --format) format=$2 ;; --version) version=$2 ;;
                --source) source_dir=$2 ;; --output) output=$2 ;; --probe) probe=$2 ;;
            esac
            shift 2 ;;
        --skip-tests) tests=no; shift ;;
        -h|--help) usage; exit 0 ;;
        *) usage >&2; exit 2 ;;
    esac
done
if [ -z "$format" ] || [ -z "$version" ] || [ ! -d "$source_dir" ] || [ ! -d "$output" ] || [ -z "$probe" ]; then
    usage >&2
    exit 2
fi
family=$(format_field "$format" family) || exit 2
styled=$("$here/native-version.sh" --style "$(format_field "$format" version_style)" "$version") || exit 2
filename=$(format_render "$format" filename "$version") || exit 2
jobs=${FARISTOL_PACKAGE_JOBS:-$(nproc)}
[[ "$jobs" =~ ^[1-9][0-9]*$ ]] || { echo "error: FARISTOL_PACKAGE_JOBS must be a positive number" >&2; exit 2; }

work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
cp -r -- "$source_dir" "$work/faristol"
chown -R builder:builder "$work"
builder_groups=(--init-groups)
if [ -n "${FARISTOL_COMPILER_CACHE_DIR:-}" ]; then
    # Cache extraction can mask group-write permissions on existing entries.
    # Keep the runner's group writable and inherited so both users can update the cache.
    if chmod -R g+rwX -- "$FARISTOL_COMPILER_CACHE_DIR" &&
        find "$FARISTOL_COMPILER_CACHE_DIR" -type d -exec chmod g+s -- {} + &&
        cache_gid=$(stat -c %g -- "$FARISTOL_COMPILER_CACHE_DIR"); then
        builder_groups=(--groups "builder,$cache_gid")
    else
        echo 'Compiler cache permissions unavailable, compiling directly' >&2
        unset FARISTOL_COMPILER_CACHE_DIR
    fi
fi
as_builder=(setpriv --reuid=builder --regid=builder "${builder_groups[@]}"
    env HOME="$(getent passwd builder | cut -d: -f6)")
export FARISTOL_COMPILER_CACHE_FORMAT="$format"
if [ "$tests" = yes ]; then
    echo "== $format: build, test and package $version as $styled"
else
    echo "== $format: build and package $version as $styled, without the tests"
fi
# shellcheck disable=SC2016 # the inner shell expands its own arguments
"${as_builder[@]}" bash -euc '
    source "$1/compiler-cache.sh"
    source "$1/pkg-$2.sh"
    work=$(dirname -- "$3")
    faristol_enable_compiler_cache "$work" "$work/ccache.log"
    trap faristol_report_compiler_cache EXIT
    pkg_build "${@:3}"
' bash "$here" "$family" \
    "$work/faristol" "$version" "$styled" "$filename" "$jobs" "$tests"
"${as_builder[@]}" cmake -S "$source_dir/packaging/smoke" -B "$work/probe" -DCMAKE_BUILD_TYPE=Release
"${as_builder[@]}" cmake --build "$work/probe" --parallel "$jobs"
cp -- "$work/probe/qml-import-check" "$probe"
cp -- "$work/$filename" "$output/$filename"
chown --reference="$output" "$output/$filename"
echo "== $format: built $filename"
