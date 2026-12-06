#!/usr/bin/env bash
# Prints the identity of a format's images: the SHA-256 of its Dockerfile (the dockerfile
# column of packaging/formats.tsv), every file the Dockerfile COPYs, and FARISTOL_PACKAGE_REFRESH.
# container-check.sh labels the images with it and rebuilds them when it changes; the CI
# workflow caches them under it, with the ISO week as the refresh key so that the distribution
# packages stay current.
#
#   image-id.sh <format>
set -euo pipefail
source "$(dirname -- "${BASH_SOURCE[0]}")/formats.sh"

[ $# -eq 1 ] || { echo "usage: $0 <format>" >&2; exit 2; }
dockerfile=$(format_field "$1" dockerfile) || exit 2
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
[ -f "$dockerfile" ] || { echo "error: $dockerfile is not a file" >&2; exit 1; }
sources=()
while read -r instruction rest; do
    [ "${instruction^^}" = COPY ] || continue
    read -ra words <<<"$rest"
    for source in "${words[@]:0:${#words[@]}-1}"; do
        case "$source" in
            -*|*'*'*|*'?'*|*'['*) echo "error: $dockerfile: COPY $source is not a plain file" >&2; exit 1 ;;
        esac
        [ -f "$source" ] || { echo "error: $dockerfile copies $source, which is not a file" >&2; exit 1; }
        sources+=("$source")
    done
done < "$dockerfile"
{
    printf 'refresh %s\n' "${FARISTOL_PACKAGE_REFRESH:-}"
    for file in "$dockerfile" "${sources[@]}"; do
        printf 'file %s %s\n' "$file" "$(sha256sum < "$file" | cut -d' ' -f1)"
    done
} | sha256sum | cut -d' ' -f1
