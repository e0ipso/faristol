# The arch-pkg row of packaging/formats.tsv. The build context is packaging/:
#   docker build -f packaging/ci/arch-pkg.Dockerfile --target target|build packaging
# packaging/scripts/container-check.sh builds both stages and runs them.

# A clean, fully upgraded Arch Linux for the install check: only the package checker's tools.
# Qt and KDE come from the package's own dependencies.
FROM archlinux:base@sha256:dfc5be7be44cf1acf3d9b3b902e3e9c8a29f97ed41e35631823cdc9c97e5d4f0 AS target
# A new refresh key (image-id.sh) installs current distribution packages.
ARG FARISTOL_PACKAGE_REFRESH=
ENV LANG=C.UTF-8
RUN pacman -Syu --noconfirm --needed archlinux-keyring appstream desktop-file-utils \
        at-spi2-core dbus python-gobject xdotool xorg-server-xvfb xorg-xauth \
    && pacman -Scc --noconfirm

# The depends, makedepends and checkdepends of the PKGBUILD, the package tools, the
# en_US.UTF-8 locale the sort order tests expect, and the unprivileged user that builds and
# tests (makepkg refuses root).
FROM target AS build
COPY arch/PKGBUILD /opt/faristol/arch/PKGBUILD
RUN pacman -S --noconfirm --needed base-devel ccache \
    && pacman -S --noconfirm --needed $(FARISTOL_PKGVER=0 FARISTOL_VERSION=0 FARISTOL_SOURCE_SHA256=SKIP bash -c \
        'source /opt/faristol/arch/PKGBUILD && printf "%s\n" "${depends[@]}" "${makedepends[@]}" "${checkdepends[@]}"' \
        | sed 's/[<>=].*//') \
    && pacman -Scc --noconfirm \
    && sed -i 's/^#\(en_US.UTF-8 UTF-8\)/\1/' /etc/locale.gen && locale-gen \
    && useradd --create-home --user-group builder
ENV LANG=en_US.UTF-8
