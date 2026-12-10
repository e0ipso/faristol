# shellcheck shell=bash
# The DEB adapter of build-package.sh and check-package.sh. Sourcing defines the pkg_*
# functions that packaging/scripts/build-package.sh describes, and runs nothing.

# pkg_extra: the payload paths the distribution adds, as an ERE.
pkg_extra() { echo '^usr/share/doc/faristol/'; }

# pkg_build SOURCE VERSION STYLED FILENAME JOBS TESTS
pkg_build() {
    local source=$1 version=$2 styled=$3 filename=$4 jobs=$5 options date
    local -a profiles=()
    options="parallel=$jobs"
    # Without the tests, the nocheck option and build profile skip override_dh_auto_test and
    # the <!nocheck> build dependencies.
    [ "$6" = yes ] || { options+=' nocheck'; profiles=(-Pnocheck); }
    cp -r -- "$source/packaging/debian" "$source/debian"
    date=$(date -R -u ${SOURCE_DATE_EPOCH:+-d "@$SOURCE_DATE_EPOCH"})
    printf '%s\n' "faristol ($styled) unstable; urgency=medium" '' "  * Release $version." '' \
        " -- Faristol contributors <contributors@example.invalid>  $date" > "$source/debian/changelog"
    (cd "$source" && FARISTOL_VERSION=$version DEB_BUILD_OPTIONS=$options dpkg-buildpackage -b -us -uc "${profiles[@]}") || return
    mv -- "$source/../faristol_${styled}_amd64.deb" "$source/../$filename"
}

# pkg_identity FILE: NAME|VERSION|ARCHITECTURE from the package's own metadata.
# shellcheck disable=SC2016 # dpkg-deb expands the fields
pkg_identity() { dpkg-deb --show --showformat='${Package}|${Version}|${Architecture}' "$1"; }

# pkg_files FILE: the payload's files and links, without the leading /.
pkg_files() { dpkg-deb --fsys-tarfile "$1" | tar -t | sed -n 's|^\./||; /[^/]$/p'; }

# pkg_install FILE: installs FILE and its dependencies, without recommended packages.
pkg_install() {
    DEBIAN_FRONTEND=noninteractive apt-get -o Acquire::Retries=3 update -q \
        && DEBIAN_FRONTEND=noninteractive apt-get -o Acquire::Retries=3 install -y -q \
            --no-install-recommends "$(realpath -- "$1")"
}
