#!/usr/bin/env bash
# Sets up the KDE Craft root of the macOS build: Qt and the KDE Frameworks that Faristol needs,
# from KDE's binary cache.
#
#   craft.sh --root <dir>
#
#   --root  The CraftMaster directory. It holds craftmaster/ (CraftMaster at a pinned commit),
#           craft-clone/ (Craft), blueprints/ and the Craft root macos-clang-arm64/, the prefix
#           that ci-build.sh and make-dmg.sh take as --craft-root. A directory from an earlier run,
#           such as the one the CI cache restores, is brought up to date.
#
# 1. CraftMaster writes the Craft settings from packaging/macos/CraftSettings.ini and checks out
#    Craft at the revision there.
# 2. Craft checks out its blueprints at the revision there.
# 3. Craft installs each blueprint in packaging/macos/craft-packages.txt with its dependencies.
#    It skips the packages that are installed at the same version.
# 4. relink_leaf_names makes the libraries load each dependency that has a leaf install name
#    through @rpath, so that Qt's FFmpeg media plugin loads.
# 5. check_qt fails when the installed Qt is older than 6.10.
# 6. The downloaded archives are removed, so that a cache of the directory keeps only what is
#    installed.
#
# Needs git, Python 3.11 or later as python3, and the Xcode command line tools (otool,
# install_name_tool, codesign). The Craft root has absolute paths in it, so it works only at the
# path where it was set up.
#
# Sourcing the script defines its functions and runs nothing.
#
# Exit status: 0 the Craft root is ready, 1 a step failed, 2 usage error.
set -euo pipefail

here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
craftmaster_url=https://invent.kde.org/packaging/craftmaster.git
# CraftMaster 0.2.9 (2026-09-16).
craftmaster_revision=8a19d8fcab223b8b27126d98a46ed824b5948665
# The target section of CraftSettings.ini, which is also the name of the Craft root.
target=macos-clang-arm64

usage() { echo "usage: $0 --root <dir>"; }
fail() { echo "FAIL: $*" >&2; exit 1; }
pass() { echo "ok: $*"; }
# rows FILE: the non-comment, non-blank lines of FILE.
rows() { grep -v -e '^#' -e '^[[:space:]]*$' "$1"; }

# qt_version PREFIX: prints the version of the Qt installed in PREFIX, from qtpaths or qmake.
qt_version() {
    local prefix=$1 tool
    for tool in qtpaths6 qtpaths; do
        if [ -x "$prefix/bin/$tool" ]; then
            "$prefix/bin/$tool" --qt-query QT_VERSION
            return
        fi
    done
    for tool in qmake6 qmake; do
        if [ -x "$prefix/bin/$tool" ]; then
            "$prefix/bin/$tool" -query QT_VERSION
            return
        fi
    done
    echo "no qtpaths or qmake in $prefix/bin" >&2
    return 1
}

# check_qt PREFIX: fails unless PREFIX has Qt 6.10 or later, which CMakeLists.txt requires.
check_qt() {
    local version major minor pattern='^([0-9]+)\.([0-9]+)(\.[0-9]+)?$'
    version=$(qt_version "$1") || fail "cannot find the Qt version in $1"
    if [[ ! $version =~ $pattern ]]; then
        fail "'$version' from $1 is not a Qt version"
    fi
    major=${BASH_REMATCH[1]} minor=${BASH_REMATCH[2]}
    if [ "$major" -lt 6 ] || { [ "$major" -eq 6 ] && [ "$minor" -lt 10 ]; }; then
        fail "Qt $version in $1 is older than 6.10"
    fi
    pass "Qt $version in $1"
}

# relink_leaf_names PREFIX: changes each install name in the dylibs of PREFIX that is a file name
# without a directory, and names a library in PREFIX/lib, to @rpath/<name>. Craft's libvpx has the
# install name libvpx.12.dylib, and FFmpeg's libraries load it by that name. dyld looks for such a
# name only in the working directory and in /usr/local/lib and /usr/lib, so Qt's FFmpeg media
# plugin cannot load. Qt then uses its AVFoundation backend without a warning, which cannot play
# WebM. Craft relocates only the install names that start with its build prefix. Every Craft binary
# has PREFIX/lib as an rpath. A changed library is signed again ad hoc, as Apple silicon needs.
# Running it again changes nothing.
relink_leaf_names() {
    local prefix=$1 file id dep changed count=0
    while IFS= read -r -d '' file; do
        changed=0
        # otool -D prints the file name, then the install name of a library.
        id=$(otool -D "$file" | sed -n 2p) || fail "cannot read the install name of $file"
        if [ -n "$id" ] && [[ $id != */* ]]; then
            install_name_tool -id "@rpath/$id" "$file" || fail "cannot change the install name of $file"
            changed=1
        fi
        # otool -L prints the file name, then one line per install name: "<name> (compatibility ...)".
        while IFS= read -r dep; do
            if [[ $dep != */* ]] && [ -f "$prefix/lib/$dep" ]; then
                install_name_tool -change "$dep" "@rpath/$dep" "$file" || fail "cannot change $dep in $file"
                changed=1
            fi
        done < <(otool -L "$file" | sed -n -e '2,$s/^[[:space:]]*\(.*\) (compatibility.*$/\1/p')
        if [ "$changed" -eq 1 ]; then
            codesign --force --sign - "$file" >/dev/null 2>&1 || fail "cannot sign $file again"
            echo "relinked: $file"
            count=$((count + 1))
        fi
    done < <(find "$prefix/lib" "$prefix/plugins" -type f -name '*.dylib' -print0)
    pass "$count libraries in $prefix load their leaf-name dependencies through @rpath"
}

# fetch_craftmaster DIR: checks out CraftMaster at the pinned commit in DIR.
fetch_craftmaster() {
    local dir=$1
    [ -d "$dir/.git" ] || git clone --quiet "$craftmaster_url" "$dir" || fail "cannot clone $craftmaster_url"
    if ! git -C "$dir" -c advice.detachedHead=false checkout --quiet "$craftmaster_revision" 2>/dev/null; then
        git -C "$dir" fetch --quiet origin || fail "cannot fetch $craftmaster_url"
        git -C "$dir" -c advice.detachedHead=false checkout --quiet "$craftmaster_revision" \
            || fail "cannot check out CraftMaster $craftmaster_revision"
    fi
}

# craftmaster ROOT ARGS...: runs CraftMaster on the target of CraftSettings.ini in ROOT.
craftmaster() {
    local root=$1
    shift
    python3 "$root/craftmaster/CraftMaster.py" --config "$here/CraftSettings.ini" --variables "Root=$root" \
        --targets "$target" "$@"
}

main() {
    local root=''
    while [ $# -gt 0 ]; do
        case "$1" in
            --root)
                if [ $# -lt 2 ] || [ -z "$2" ]; then usage >&2; exit 2; fi
                root=$2
                shift 2 ;;
            -h|--help) usage; exit 0 ;;
            *) usage >&2; exit 2 ;;
        esac
    done
    [ -n "$root" ] || { usage >&2; exit 2; }
    mkdir -p -- "$root"
    root=$(cd -- "$root" && pwd)

    local packages=() package
    while IFS= read -r package; do
        packages+=("$package")
    done < <(rows "$here/craft-packages.txt")
    [ "${#packages[@]}" -gt 0 ] || fail "packaging/macos/craft-packages.txt lists no blueprint"

    fetch_craftmaster "$root/craftmaster"
    craftmaster "$root" --setup || fail "CraftMaster cannot set up $root"
    # The same bootstrap as the KDE CI: Craft and its blueprints, without the virtual packages.
    craftmaster "$root" -c -i --options virtual.ignored=True --update craft || fail "cannot set up Craft and its blueprints"
    craftmaster "$root" -c "${packages[@]}" || fail "cannot install ${packages[*]}"
    relink_leaf_names "$root/$target"
    check_qt "$root/$target"
    rm -rf -- "$root/downloads"
    pass "the Craft root $root/$target is ready"
}

if [ "${BASH_SOURCE[0]}" = "$0" ]; then
    main "$@"
fi
