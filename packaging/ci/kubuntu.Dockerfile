# Kubuntu 26.04 LTS image with the Qt 6 and KDE Frameworks 6 stack that Faristol builds and tests
# against. The build context is tools/, for the pinned clang-format and shellcheck lists:
#   docker build -f packaging/ci/kubuntu.Dockerfile -t faristol-ci tools
# packaging/ci/check.sh runs the checks in it; .github/workflows/ci.yml shows the full command.

FROM ubuntu:26.04@sha256:f144425ff09be612d6d9ad965196e9cdc23dae1f42110a8a11a3e9a8198759f7
ARG DEBIAN_FRONTEND=noninteractive

# Build: ECM, Qt 6, Kirigami, KSyntaxHighlighting, KDBusAddons and QtKeychain development files,
# and the SQLite driver for the search index.
# Tests: the QML modules the app imports, the org.kde.desktop style, plasma-integration and
# dbus-run-session for faristol.color-scheme, and the metainfo and desktop entry validators.
# The sort order and text layout tests expect a real locale (title collation) and the Noto Sans
# and DejaVu Sans Mono fonts of a Plasma desktop.
# Checks: PyYAML for tools/check-workflows.py.
RUN apt-get update -q \
    && apt-get install -y -q --no-install-recommends \
        build-essential ccache cmake extra-cmake-modules git \
        qt6-base-dev qt6-declarative-dev qt6-declarative-dev-tools qt6-httpserver-dev qt6-websockets-dev \
        libkirigami-dev libkf6syntaxhighlighting-dev libkf6dbusaddons-dev qtkeychain-qt6-dev libqt6sql6-sqlite libssl-dev libssl3t64 \
        qml6-module-org-kde-kirigami qml6-module-org-kde-kirigamiaddons-formcard \
        qml6-module-org-kde-desktop qml6-module-qtmultimedia \
        qml6-module-qtqml-models qml6-module-qtqml-workerscript qml6-module-qtquick \
        qml6-module-qtquick-controls qml6-module-qtquick-dialogs qml6-module-qtquick-layouts \
        qml6-module-qtquick-templates qml6-module-qtquick-window qml6-module-qttest \
        qt6-svg-plugins qt6-image-formats-plugins kde-style-breeze kf6-breeze-icon-theme hicolor-icon-theme \
        plasma-integration dbus-daemon \
        appstream desktop-file-utils \
        locales fonts-noto-core fonts-dejavu-core \
        python3 python3-venv python3-yaml \
    && rm -rf /var/lib/apt/lists/* \
    && sed -i 's/^# *\(en_US.UTF-8 UTF-8\)/\1/' /etc/locale.gen && locale-gen
ENV LANG=en_US.UTF-8

# The pinned formatter and shell linter, the same versions developers install. Only the two
# commands go on PATH, so python3 stays the system one with PyYAML.
COPY clang-format.txt shellcheck.txt /opt/faristol-tools/
RUN python3 -m venv /opt/faristol-tools/venv \
    && /opt/faristol-tools/venv/bin/pip install --no-cache-dir --require-hashes \
        -r /opt/faristol-tools/clang-format.txt -r /opt/faristol-tools/shellcheck.txt \
    && ln -s /opt/faristol-tools/venv/bin/clang-format /opt/faristol-tools/venv/bin/shellcheck /usr/local/bin/
