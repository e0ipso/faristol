#!/usr/bin/env bash
# Prints the native package version for a Faristol release version.
#
#   native-version.sh [--style tilde|plain] <version>
#
# Packages accept the semantic versions that dpkg, RPM and Arch's vercmp order the same way
# as SemVer:
#
#   MAJOR.MINOR.PATCH                     1.2.0       -> 1.2.0
#   MAJOR.MINOR.PATCH-<letters>           1.2.0-rc    -> 1.2.0~rc
#   MAJOR.MINOR.PATCH-<letters>.<number>  1.2.0-rc.1  -> 1.2.0~rc1
#
# <letters> is one or more ASCII letters, and <number> has no leading zero and is not 0. "~"
# sorts a pre-release before its release. The dot is dropped, since dpkg sorts "." after
# letters. The tilde style is the DEB and RPM form; the plain style (1.2.0rc1) is the Arch
# form, since a pkgver cannot hold "~" and vercmp sorts "rc" before the release anyway.
# Other versions (build metadata, digits or more identifiers in the pre-release) exit 2.
#
# The CMake build accepts any semantic version (cmake/FaristolVersion.cmake), so a development
# build can use a version that cannot be packaged.
set -euo pipefail

usage() { echo "usage: $0 [--style tilde|plain] <version>"; }
style=tilde
case "${1-}" in
    -h|--help) usage; exit 0 ;;
    --style)
        case "${2-}" in tilde|plain) style=$2 ;; *) usage >&2; exit 2 ;; esac
        shift 2 ;;
esac
if [ $# -ne 1 ]; then
    usage >&2
    exit 2
fi

pattern='^((0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*))(-([A-Za-z]+)(\.([1-9][0-9]*))?)?$'
if ! [[ "$1" =~ $pattern ]]; then
    echo "error: \"$1\" cannot be packaged. Use MAJOR.MINOR.PATCH, optionally with" \
        "-<letters> or -<letters>.<number>, for example 1.2.0 or 1.2.0-rc.1." >&2
    exit 2
fi

core=${BASH_REMATCH[1]}
letters=${BASH_REMATCH[6]}
number=${BASH_REMATCH[8]}
if [ -z "$letters" ]; then
    echo "$core"
elif [ "$style" = plain ]; then
    echo "$core$letters$number"
else
    echo "$core~$letters$number"
fi
