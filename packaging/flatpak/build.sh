#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 2 ]]; then
    printf 'Usage: %s <full Git commit> <output directory>\n' "${0##*/}" >&2
    exit 2
fi

source_commit=$1
if [[ ! $source_commit =~ ^[0-9a-f]{40}$ ]]; then
    printf 'Pass a full Git commit as 40 lowercase hexadecimal digits.\n' >&2
    exit 2
fi

package_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
repo_root=$(git -C "$package_dir" rev-parse --show-toplevel)
if [[ $(git --no-replace-objects -C "$repo_root" cat-file -t "$source_commit" 2>/dev/null) != commit ]]; then
    printf '%s does not name a Git commit in this checkout.\n' "$source_commit" >&2
    exit 2
fi

for tool in flatpak flatpak-builder; do
    if ! command -v "$tool" >/dev/null; then
        printf 'Install %s before building the bundle.\n' "$tool" >&2
        exit 1
    fi
done

mkdir -p -- "$2"
output_dir=$(cd -- "$2" && pwd)
work_dir=$(mktemp -d "$output_dir/.flatpak-build.XXXXXXXX")
trap 'rm -rf -- "$work_dir"' EXIT

app_id=com.canpicasoft.faristol
manifest="$work_dir/$app_id.json"
cp -- "$package_dir/$app_id.json" "$manifest"
git --no-replace-objects -C "$repo_root" archive --format=tar.gz --prefix=faristol/ "$source_commit" >"$work_dir/faristol-source.tar.gz"

builder_args=(
    --arch=x86_64
    --disable-rofiles-fuse
    --state-dir="$work_dir/state"
)

flatpak-builder "${builder_args[@]}" --download-only "$work_dir/app" "$manifest"
flatpak-builder "${builder_args[@]}" --sandbox --disable-download --repo="$work_dir/repository" \
    --subject="Faristol source commit $source_commit" "$work_dir/app" "$manifest"

bundle="faristol-$source_commit-x86_64.flatpak"
flatpak build-bundle --arch=x86_64 --runtime-repo=https://dl.flathub.org/repo/flathub.flatpakrepo \
    "$work_dir/repository" "$work_dir/$bundle" "$app_id" stable
mv -fT -- "$work_dir/$bundle" "$output_dir/$bundle"
printf 'Bundle: %s\n' "$output_dir/$bundle"
