# shellcheck shell=bash
# The Arch Linux adapter of build-package.sh and check-package.sh. Sourcing defines the pkg_*
# functions that packaging/scripts/build-package.sh describes, and runs nothing.

# pkg_extra: the payload paths the distribution adds, as an ERE.
pkg_extra() { echo '^\.(BUILDINFO|MTREE|PKGINFO)$'; }

# pkg_build SOURCE VERSION STYLED FILENAME JOBS TESTS
pkg_build() {
    local source=$1 version=$2 styled=$3 filename=$4 jobs=$5 work
    local -a check=()
    [ "$6" = yes ] || check=(--nocheck)
    work=$(dirname -- "$source")/arch
    mkdir -p "$work"
    cp -- "$source/packaging/arch/PKGBUILD" "$work/"
    tar -C "$(dirname -- "$source")" --transform "s|^$(basename -- "$source")|faristol|" \
        -czf "$work/faristol.tar.gz" "$(basename -- "$source")" || return
    (cd "$work" && FARISTOL_VERSION=$version FARISTOL_PKGVER=$styled \
        FARISTOL_SOURCE_SHA256=$(sha256sum faristol.tar.gz | cut -d' ' -f1) \
        CMAKE_BUILD_PARALLEL_LEVEL=$jobs PKGDEST=$(dirname -- "$source") makepkg --noconfirm "${check[@]}") || return
    [ -f "$(dirname -- "$source")/$filename" ]
}

# pkg_identity FILE: NAME|VERSION|ARCHITECTURE from the package's own metadata.
pkg_identity() {
    bsdtar -xOf "$1" .PKGINFO | awk -F ' = ' '
        $1 == "pkgname" { name = $2 } $1 == "pkgver" { version = $2 } $1 == "arch" { arch = $2 }
        END { if (name == "" || version == "" || arch == "") exit 1; printf "%s|%s|%s", name, version, arch }'
}

# pkg_files FILE: the payload's files and links, without the leading /.
pkg_files() { bsdtar -tf "$1" | sed -n '/[^/]$/p'; }

# pkg_install FILE: installs FILE and the dependencies it names from the sync repositories.
pkg_install() { pacman -Syu --noconfirm && pacman -U --noconfirm "$(realpath -- "$1")"; }
