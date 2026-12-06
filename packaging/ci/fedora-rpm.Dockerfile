# The fedora-rpm row of packaging/formats.tsv. The build context is packaging/:
#   docker build -f packaging/ci/fedora-rpm.Dockerfile --target target|build packaging
# packaging/scripts/container-check.sh builds both stages and runs them.

# A clean Fedora 44 for the install check: only the package checker's tools. Qt and KDE come
# from the package's own dependencies.
FROM fedora:44@sha256:43b29f65a41eb9c35e1cd5323e3bdf3b655c2357a9f4f1ff2f9c2798e5045d80 AS target
# A new refresh key (image-id.sh) installs current distribution packages.
ARG FARISTOL_PACKAGE_REFRESH=
ENV LANG=C.UTF-8
RUN dnf install -y --setopt=install_weak_deps=False appstream desktop-file-utils findutils util-linux \
        at-spi2-core dbus-daemon gobject-introspection python3-gobject-base \
        xdotool xorg-x11-server-Xvfb xorg-x11-xauth \
    && dnf clean all

# The build dependencies of the spec, the package tools and the unprivileged user that builds
# and tests.
FROM target AS build
COPY rpm/faristol.spec /opt/faristol/rpm/faristol.spec
RUN dnf install -y --setopt=install_weak_deps=False ccache rpm-build shadow-utils \
    && dnf builddep -y --setopt=install_weak_deps=False -D 'faristol_version 0.0.0' \
        -D 'faristol_rpm_version 0.0.0' /opt/faristol/rpm/faristol.spec \
    && dnf clean all \
    && useradd --create-home --user-group builder
ENV LANG=en_US.UTF-8
