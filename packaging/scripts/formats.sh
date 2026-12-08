#!/usr/bin/env bash
# Reads packaging/formats.tsv, the table of native package formats. It is the one reader of
# that table: the other packaging scripts source it, and the CI workflow and
# packaging/ci/*.mjs run it. Needs Bash and awk only, so every container can run it.
#
#   formats.sh ids                     every format id, one per line
#   formats.sh field ID FIELD          one column of the row of ID
#   formats.sh render ID FIELD VERSION a template column with {version} filled in for the
#                                      release VERSION, in the row's version style
#   formats.sh info ID VERSION         the package identity as one JSON object: format,
#                                      version, nativeVersion, filename, architecture, label
#   formats.sh matrix                  the CI matrix as JSON: {"include":[{"format","target"}]}
#
# Exit status: 0, or 2 with one "error: ..." line on stderr for a usage error, an unknown
# format or field, or a version that cannot be packaged.
#
# Sourcing defines format_ids, format_field, format_render, format_info and format_matrix,
# which take the same arguments, and runs nothing; it sets no shell options.

_formats_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)

# _formats_read MODE KEY COLUMN: comment and blank lines are skipped, the first other line
# names the columns, and every row has a unique, non-empty key and no empty value.
_formats_read() {
    local table=$_formats_dir/../formats.tsv mode=$1 key=$2 column=$3 status=0
    [ -r "$table" ] || { echo "error: cannot read $table" >&2; return 2; }
    awk -F '\t' -v mode="$mode" -v key="$key" -v name="$column" '
        /^#/ || !NF { next }
        !header { header = NF; for (i = 1; i <= NF; i++) {
            if ($i == "" || columns[$i]++) invalid = 1; if ($i == name) want = i
        } next }
        NF != header || seen[$1]++ { invalid = 1; next }
        { for (i = 1; i <= NF; i++) if ($i == "") invalid = 1; keys[++count] = $1; if (want) values[$1] = $want }
        END {
            if (!header || !count || invalid) exit 5
            if (mode == "keys") { for (i = 1; i <= count; i++) print keys[i]; exit 0 }
            if (!want) exit 3
            if (!(key in values)) exit 4
            print values[key]
        }' "$table" || status=$?
    case "$status" in
        0) return 0 ;;
        3) echo "error: formats.tsv has no column '$column'" >&2 ;;
        4) echo "error: formats.tsv has no format '$key'; use one of: $(format_ids | paste -sd ' ' -)" >&2 ;;
        *) echo "error: formats.tsv is malformed or empty" >&2 ;;
    esac
    return 2
}

format_ids() { _formats_read keys '' ''; }

format_field() { _formats_read field "${1-}" "${2-}"; }

format_render() {
    local template style native
    template=$(format_field "${1-}" "${2-}") || return 2
    style=$(format_field "$1" version_style) || return 2
    native=$("$_formats_dir/native-version.sh" --style "$style" "${3-}") || return 2
    printf '%s\n' "${template//\{version\}/$native}"
}

# _format_json VALUE: VALUE as a JSON string.
_format_json() { local value=${1//\\/\\\\}; printf '"%s"' "${value//\"/\\\"}"; }

format_info() {
    local id=${1-} version=${2-} native filename architecture label
    native=$(format_render "$id" native_version "$version") || return 2
    filename=$(format_render "$id" filename "$version") || return 2
    architecture=$(format_field "$id" architecture) || return 2
    label=$(format_field "$id" label) || return 2
    printf '{"format":%s,"version":%s,"nativeVersion":%s,"filename":%s,"architecture":%s,"label":%s}\n' \
        "$(_format_json "$id")" "$(_format_json "$version")" "$(_format_json "$native")" \
        "$(_format_json "$filename")" "$(_format_json "$architecture")" "$(_format_json "$label")"
}

format_matrix() {
    local id target ids separator=''
    ids=$(format_ids) || return 2
    printf '{"include":['
    while IFS= read -r id; do
        target=$(format_field "$id" target) || return 2
        printf '%s{"format":%s,"target":%s}' "$separator" "$(_format_json "$id")" "$(_format_json "$target")"
        separator=,
    done <<<"$ids"
    printf ']}\n'
}

_formats_usage() { echo "usage: formats.sh ids | field ID FIELD | render ID FIELD VERSION | info ID VERSION | matrix"; }

_formats_main() {
    case "${1-}:$#" in
        ids:1) format_ids ;;
        field:3) format_field "$2" "$3" ;;
        render:4) format_render "$2" "$3" "$4" ;;
        info:3) format_info "$2" "$3" ;;
        matrix:1) format_matrix ;;
        -h:1|--help:1) _formats_usage ;;
        *) _formats_usage >&2; return 2 ;;
    esac
}

if [ "${BASH_SOURCE[0]}" = "$0" ]; then
    set -euo pipefail
    _formats_main "$@"
fi
