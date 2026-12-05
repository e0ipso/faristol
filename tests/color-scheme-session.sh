#!/bin/sh
# Runs a test command with the KDE platform theme in a private D-Bus session and a disposable
# XDG_CONFIG_HOME, so the harness can switch kdeglobals between colour schemes while Faristol is
# open. The user's kdeglobals and session bus are never touched.
set -eu
config=$(mktemp -d)
trap 'rm -rf -- "$config"' EXIT
# A bus without service directories, so nothing is activated on it. Activated services such as
# xdg-desktop-portal-kde would outlive the session and keep the test's output open.
cat > "$config/bus.conf" <<'BUS'
<busconfig>
  <type>session</type>
  <listen>unix:tmpdir=/tmp</listen>
  <policy context="default">
    <allow send_destination="*"/>
    <allow receive_sender="*"/>
    <allow own="*"/>
  </policy>
</busconfig>
BUS
XDG_CONFIG_HOME=$config XDG_CURRENT_DESKTOP=KDE KDE_SESSION_VERSION=6 QT_QPA_PLATFORMTHEME=kde \
    dbus-run-session --config-file="$config/bus.conf" -- "$@"
