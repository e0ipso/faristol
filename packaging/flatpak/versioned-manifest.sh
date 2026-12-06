#!/usr/bin/env bash
# Writes a copy of the Flatpak manifest whose faristol module passes the release version to
# CMake, so the binary and the AppStream release name it (cmake/FaristolVersion.cmake).
#
#   versioned-manifest.sh <version> <input manifest> <output manifest>
#
# Exit status: 0 written, 1 the input has no faristol module or jq failed, 2 usage error.
set -euo pipefail

if [ $# -ne 3 ]; then
    echo "usage: $0 <version> <input manifest> <output manifest>" >&2
    exit 2
fi
command -v jq >/dev/null || { echo "Install jq before writing the manifest." >&2; exit 1; }

jq --arg flag "-DFARISTOL_VERSION=$1" '
    if any(.modules[]; .name == "faristol") | not then error("the manifest has no faristol module") end
    | (.modules[] | select(.name == "faristol") | ."config-opts") += [$flag]
' "$2" >"$3" || exit 1
