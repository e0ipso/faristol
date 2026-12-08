#!/usr/bin/env bash
# Builds Faristol for macOS with the Qt and KDE Frameworks of a KDE Craft root, and runs its tests.
# The macos CI job runs it after packaging/macos/craft.sh. packaging/ci/check.sh is the Linux
# counterpart.
#
#   ci-build.sh --craft-root <dir> --version <semver> --build-dir <dir>
#
#   --craft-root  The Craft root that craft.sh set up: <root>/macos-clang-arm64.
#   --version     The release version, which CMake gets as FARISTOL_VERSION.
#   --build-dir   The build directory. The app bundle is <build-dir>/bin/Faristol.app.
#
# 1. It refuses to run as root, since the read-only and failed-write tests cannot fail for root.
# 2. It loads the Craft environment (craft/craftenv.sh in the Craft root). That puts the Craft tools
#    first on PATH and sets the Qt plugin and QML import paths that the tests use.
# 3. packaging/macos/breeze-icons.sh gets the Breeze icon theme that the app compiles in.
# 4. It configures a Release build with the tests, builds it, and runs ctest without the
#    "benchmark" label, like ctest --preset dev.
#
# FARISTOL_CI_JOBS sets the build parallelism (default: the number of processors). ctest reads
# CTEST_PARALLEL_LEVEL.
#
# Exit status: 0 the build and the tests pass, 1 a step failed, 2 usage error.
set -euo pipefail

here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
repo=$(cd -- "$here/../.." && pwd)

usage() { echo "usage: $0 --craft-root <dir> --version <semver> --build-dir <dir>"; }
fail() { echo "FAIL: $*" >&2; exit 1; }
step() { printf '\n::group::%s\n' "$*"; }
end() { printf '::endgroup::\n'; }

# load_craft_env CRAFT_ROOT: exports the Craft environment into this shell. craftenv.sh reads
# variables that may be unset and changes to the Craft root, so both are undone here.
load_craft_env() {
    local env_script=$1/craft/craftenv.sh
    [ -f "$env_script" ] || fail "$env_script does not exist; set up the Craft root with packaging/macos/craft.sh"
    set +u
    # shellcheck source=/dev/null
    source "$env_script" >/dev/null || { set -u; fail "cannot load $env_script"; }
    set -u
    cd -- "$repo"
}

main() {
    local craft='' version='' build=''
    while [ $# -gt 0 ]; do
        case "$1" in
            --craft-root|--version|--build-dir)
                if [ $# -lt 2 ] || [ -z "$2" ]; then usage >&2; exit 2; fi
                case "$1" in
                    --craft-root) craft=$2 ;; --version) version=$2 ;; --build-dir) build=$2 ;;
                esac
                shift 2 ;;
            -h|--help) usage; exit 0 ;;
            *) usage >&2; exit 2 ;;
        esac
    done
    if [ -z "$craft" ] || [ -z "$version" ] || [ -z "$build" ] || [ ! -d "$craft" ]; then
        usage >&2; exit 2
    fi
    [ "$(id -u)" -ne 0 ] || fail "run as a user other than root: the permission tests cannot fail for root"
    craft=$(cd -- "$craft" && pwd)
    mkdir -p -- "$build"
    build=$(cd -- "$build" && pwd)
    local jobs=${FARISTOL_CI_JOBS:-$(sysctl -n hw.ncpu)}

    step 'Load the Craft environment'
    load_craft_env "$craft"
    end

    step 'Get the Breeze icon theme'
    local breeze
    breeze=$("$here/breeze-icons.sh" "$build/breeze-icons") || fail "cannot get the Breeze icon theme"
    echo "$breeze"
    end

    step 'Configure'
    cmake -S "$repo" -B "$build" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DCMAKE_PREFIX_PATH="$craft" \
        -DFARISTOL_VERSION="$version" -DFARISTOL_BREEZE_ICONS_DIR="$breeze"
    end

    step 'Build'
    cmake --build "$build" --parallel "$jobs" -- -k
    end

    step 'Test'
    ctest --test-dir "$build" --output-on-failure --label-exclude benchmark
    end
}

if [ "${BASH_SOURCE[0]}" = "$0" ]; then
    main "$@"
fi
