# The kubuntu-deb row of packaging/formats.tsv. The build context is packaging/:
#   docker build -f packaging/ci/kubuntu-deb.Dockerfile --target target|build packaging
# packaging/scripts/container-check.sh builds both stages and runs them.

# A clean Kubuntu 26.04 for the install check: only the package checker's tools. Qt and KDE
# come from the package's own dependencies.
FROM ubuntu:26.04@sha256:f144425ff09be612d6d9ad965196e9cdc23dae1f42110a8a11a3e9a8198759f7 AS target
# A new refresh key (image-id.sh) installs current distribution packages.
ARG FARISTOL_PACKAGE_REFRESH=
ARG DEBIAN_FRONTEND=noninteractive
ENV LANG=C.UTF-8
RUN apt-get update -q \
    && apt-get install -y -q --no-install-recommends appstream desktop-file-utils util-linux \
        at-spi2-core dbus-daemon gir1.2-atspi-2.0 python3-gi xauth xdotool xvfb \
    && rm -rf /var/lib/apt/lists/*

# The build dependencies of debian/control, the package tools, the en_US.UTF-8 locale the sort
# order tests expect, and the unprivileged user that builds and tests.
FROM target AS build
COPY debian/control /opt/faristol/debian/control
RUN apt-get update -q \
    && apt-get install -y -q --no-install-recommends build-essential ccache debhelper dpkg-dev locales \
    && apt-get build-dep -y -q --no-install-recommends /opt/faristol \
    && rm -rf /var/lib/apt/lists/* \
    && sed -i 's/^# *\(en_US.UTF-8 UTF-8\)/\1/' /etc/locale.gen && locale-gen \
    && useradd --create-home --user-group builder
ENV LANG=en_US.UTF-8
