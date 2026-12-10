#!/usr/bin/env bash
# Builds, tests and checks the native packages in throwaway containers, so the host's packages
# are never touched. The CI workflow runs it once per format.
#
#   container-check.sh --version <semver> --output <dir> [--format <id>|all] [--skip-tests]
#
# packaging/formats.tsv lists the formats; the default is all of them. Per format:
#   images  build the "target" and "build" stages of its Dockerfile, unless images with the
#           identity of image-id.sh already exist (for example, loaded from the CI cache)
#   build   build-package.sh in the build image: the distribution's build, the full ctest, the
#           staging install and the package, from the files Git tracks. --skip-tests leaves out
#           the ctest; the CI runs the suite once, in its Kubuntu job, instead of once per format
#   check   check-package.sh in a clean target container: identity, payload, install,
#           metadata, run-time modules, an offscreen start and an HTTPS OAuth exchange
# A later stage of a format runs only after the earlier ones passed. OUTPUT receives the
# packages. Exit status: 0 every stage passed, 1 a stage failed, 2 usage error.
#
# Environment: CONTAINER_ENGINE (default docker), FARISTOL_PACKAGE_IMAGE (image name, default
# faristol-package), FARISTOL_PACKAGE_REFRESH (image refresh key), FARISTOL_CONTAINER_LIMITS (extra
# arguments for every container, such as "--cpus 2 --memory 3g"), FARISTOL_PACKAGE_JOBS (build
# parallelism), FARISTOL_COMPILER_CACHE (optional host directory for compiler results),
# CTEST_PARALLEL_LEVEL (test parallelism), SOURCE_DATE_EPOCH.
set -euo pipefail

here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
packaging=$(dirname -- "$here")
root=$(dirname -- "$packaging")
source "$here/formats.sh"

usage() { echo "usage: $0 --version <semver> --output <dir> [--format $(format_ids | paste -sd '|' -)|all] [--skip-tests]"; }
version='' output='' selected=all tests=()
while [ $# -gt 0 ]; do
    case "$1" in
        --version|--output|--format)
            [ $# -ge 2 ] || { usage >&2; exit 2; }
            case "$1" in --version) version=$2 ;; --output) output=$2 ;; --format) selected=$2 ;; esac
            shift 2 ;;
        --skip-tests) tests=(--skip-tests); shift ;;
        -h|--help) usage; exit 0 ;;
        *) usage >&2; exit 2 ;;
    esac
done
if [ -z "$version" ] || [ -z "$output" ]; then usage >&2; exit 2; fi
if [ "$selected" = all ]; then
    mapfile -t formats < <(format_ids)
else
    format_field "$selected" id >/dev/null || { usage >&2; exit 2; }
    formats=("$selected")
fi
"$here/native-version.sh" "$version" >/dev/null || exit 2

engine=${CONTAINER_ENGINE:-docker}
image=${FARISTOL_PACKAGE_IMAGE:-faristol-package}
label=com.canpicasoft.faristol.package-inputs
read -ra limits <<<"${FARISTOL_CONTAINER_LIMITS:-}"
environment=()
for name in FARISTOL_PACKAGE_JOBS CTEST_PARALLEL_LEVEL SOURCE_DATE_EPOCH; do
    [ -z "${!name:-}" ] || environment+=(-e "$name=${!name}")
done
mkdir -p -- "$output"
output=$(cd -- "$output" && pwd)

work=$(mktemp -d "${TMPDIR:-/tmp}/faristol-container-check.XXXXXX")
running=''
cleanup() {
    [ -z "$running" ] || "$engine" rm -f "$running" >/dev/null 2>&1 || true
    rm -rf -- "$work"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

# The packages build from the files Git tracks, as they are in the working tree, never from
# ignored build trees or caches. A tracked file deleted in the working tree is left out.
git -C "$root" ls-files -z | while IFS= read -r -d '' file; do
    if [ -e "$root/$file" ] || [ -L "$root/$file" ]; then printf '%s\0' "$file"; fi
done | tar -C "$root" --null -T - -cf - | { mkdir "$work/source" && tar -C "$work/source" -xf -; }

# run NAME ARGUMENTS...: one container, removed afterwards; interrupting the script removes it.
run() {
    running=faristol-package-$1-$$
    "$engine" run --rm --name "$running" "${limits[@]}" "${@:2}" || { local status=$?; running=''; return "$status"; }
    running=''
}

images_ready() {
    local stage
    for stage in target build; do
        [ "$("$engine" image inspect --format "{{ index .Config.Labels \"$label\" }}" "$image:$1-$stage" 2>/dev/null)" = "$2" ] \
            || return 1
    done
}

stage_images() {
    local format=$1 inputs stage
    inputs=$("$here/image-id.sh" "$format") || return 1
    if images_ready "$format" "$inputs"; then
        echo "== $format: images $image:$format-{target,build} are current ($inputs)"
        return 0
    fi
    echo "== $format: build images $image:$format-{target,build} ($inputs)"
    for stage in target build; do
        "$engine" build -f "$packaging/$(format_field "$format" dockerfile)" --target "$stage" \
            --build-arg "FARISTOL_PACKAGE_REFRESH=${FARISTOL_PACKAGE_REFRESH:-}" --label "$label=$inputs" \
            -t "$image:$format-$stage" "$packaging" || return 1
    done
}

stage_build() {
    local format=$1 image_id cache_dir
    local -a cache_args=()
    mkdir -p "$work/probe" || return
    if [ -n "${FARISTOL_COMPILER_CACHE:-}" ]; then
        image_id=$("$engine" image inspect --format '{{.Id}}' "$image:$format-build") || return
        cache_dir=$FARISTOL_COMPILER_CACHE/$format/${image_id#sha256:}
        if mkdir -p -- "$cache_dir" && cache_dir=$(cd -- "$cache_dir" && pwd); then
            cache_args=(-v "$cache_dir:/compiler-cache" -e FARISTOL_COMPILER_CACHE_DIR=/compiler-cache)
        else
            echo "Compiler cache directory unavailable, compiling directly" >&2
        fi
    fi
    run "$format-build" -v "$work/source:/src:ro" -v "$output:/out" -v "$work/probe:/probe" \
        "${environment[@]}" "${cache_args[@]}" "$image:$format-build" /src/packaging/scripts/build-package.sh \
        --format "$format" --version "$version" --source /src --output /out --probe /probe/qml-import-check \
        "${tests[@]}"
}

stage_check() {
    local format=$1 filename=$2
    run "$format-check" -v "$work/source/packaging:/packaging:ro" -v "$output/$filename:/packages/$filename:ro" \
        -v "$work/probe:/probe:ro" "$image:$format-target" /packaging/scripts/check-package.sh \
        --format "$format" --version "$version" --package "/packages/$filename" --probe /probe/qml-import-check
}

summary=()
failures=0
for format in "${formats[@]}"; do
    filename=$(format_render "$format" filename "$version")
    for stage in images build check; do
        started=$SECONDS
        case "$stage" in
            images) stage_images "$format" && status=0 || status=$? ;;
            build) rm -f -- "${output:?}/$filename"; stage_build "$format" && status=0 || status=$? ;;
            check) stage_check "$format" "$filename" && status=0 || status=$? ;;
        esac
        if [ "$status" -ne 0 ]; then
            summary+=("$format $stage: FAILED (exit $status) after $((SECONDS - started))s")
            failures=$((failures + 1))
            break
        fi
        summary+=("$format $stage: ok in $((SECONDS - started))s")
    done
done
echo "== summary"
printf '%s\n' "${summary[@]}"
[ "$failures" -eq 0 ]
