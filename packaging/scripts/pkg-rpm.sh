# shellcheck shell=bash
# The RPM adapter of build-package.sh and check-package.sh. Sourcing defines the pkg_*
# functions that packaging/scripts/build-package.sh describes, and runs nothing.

# pkg_extra: the payload paths the distribution adds, as an ERE.
pkg_extra() { echo '^usr/lib/\.build-id/'; }

# pkg_build SOURCE VERSION STYLED FILENAME JOBS TESTS
pkg_build() {
    local source=$1 version=$2 styled=$3 filename=$4 jobs=$5 top
    local -a check=()
    [ "$6" = yes ] || check=(--nocheck)
    top=$(dirname -- "$source")/rpmbuild
    mkdir -p "$top/SOURCES"
    tar -C "$(dirname -- "$source")" --transform "s|^$(basename -- "$source")|faristol-$styled|" \
        -czf "$top/SOURCES/faristol-$styled.tar.gz" "$(basename -- "$source")" || return
    rpmbuild -bb "${check[@]}" --define "_topdir $top" --define "_smp_ncpus_max $jobs" \
        --define "faristol_version $version" --define "faristol_rpm_version $styled" \
        "$source/packaging/rpm/faristol.spec" || return
    mv -- "$top/RPMS/x86_64/$filename" "$(dirname -- "$source")/$filename"
}

# pkg_identity FILE: NAME|VERSION|ARCHITECTURE from the package's own metadata.
pkg_identity() { rpm -qp --nosignature --queryformat '%{NAME}|%{VERSION}-%{RELEASE}|%{ARCH}' "$1"; }

# pkg_files FILE: the payload's files and links, without the leading /.
pkg_files() {
    rpm -qp --nosignature --queryformat '[%{FILEMODES:perms} %{FILENAMES}\n]' "$1" \
        | sed -n 's|^[^d][^ ]* /||p'
}

# pkg_install FILE: installs FILE and its dependencies, without weak dependencies.
pkg_install() { dnf install -y --setopt=install_weak_deps=False "$(realpath -- "$1")"; }
