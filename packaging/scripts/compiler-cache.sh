# shellcheck shell=bash
# Optional ccache for container builds. Both callers run as the build user.
faristol_enable_compiler_cache() {
    local directory=${FARISTOL_COMPILER_CACHE_DIR:-} probe
    unset FARISTOL_CACHE_CMAKE_INCLUDE
    [ -n "$directory" ] || return 0
    if ! command -v ccache >/dev/null || ! probe=$(mktemp "$directory/.write.XXXXXXXX"); then
        echo "Compiler cache unavailable, compiling directly: $directory" >&2
        return 0
    fi
    rm -f -- "$probe"
    export CCACHE_DIR="$directory" CCACHE_CONFIGPATH=/dev/null
    export CCACHE_BASEDIR="$1" CCACHE_STATSLOG="$2"
    export CCACHE_COMPILERCHECK=content CCACHE_MAXSIZE=256M CCACHE_UMASK=002
    export FARISTOL_CACHE_CMAKE_INCLUDE
    FARISTOL_CACHE_CMAKE_INCLUDE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)/compiler-cache.cmake"
}

faristol_report_compiler_cache() {
    if [ -n "${FARISTOL_CACHE_CMAKE_INCLUDE:-}" ]; then
        ccache --show-log-stats || echo 'Compiler cache statistics unavailable' >&2
    fi
}
