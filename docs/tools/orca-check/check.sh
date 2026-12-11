#!/usr/bin/env bash
# Run Orca against Faristol in a private X session and check what Orca speaks.
set -euo pipefail

orca_session() {
    local out=$1 app=$2 tools=$3 port pid
    app_pid='' orca_pid='' bus_pid='' wm_pid='' fixture_pid=''
    stop() {
        local pid=$1 i
        [[ -n "$pid" ]] || return 0
        kill "$pid" 2>/dev/null || return 0
        # Orca 46 can hang while it removes its key grabs on exit.
        for ((i = 0; i < 50; i++)); do
            kill -0 "$pid" 2>/dev/null || break
            sleep 0.2
        done
        kill -KILL "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
    }
    cleanup_session() {
        for pid in "$app_pid" "$orca_pid" "$fixture_pid"; do
            stop "$pid"
        done
        # Orca starts speech-dispatcher on this session's private socket. Stop only that one.
        pkill -f -- "--socket-path $XDG_RUNTIME_DIR/" 2>/dev/null || true
        for pid in "$bus_pid" "$wm_pid"; do
            stop "$pid"
        done
    }
    trap cleanup_session EXIT
    trap 'exit 130' INT
    trap 'exit 143' TERM

    mark() { printf '%s\t%s\n' "$(date +%H:%M:%S.%6N)" "$1" >> "$out/phases.tsv"; }
    # Give Orca time to present each key before the next one.
    press() { xte "$@"; sleep 0.8; }
    atspi() { python3 "$tools/atspi.py" "$@"; }

    coproc FIXTURE { exec python3 "$tools/fixture.py" 2> "$out/fixture.log"; }
    # shellcheck disable=SC2153 # coproc sets FIXTURE_PID.
    fixture_pid=$FIXTURE_PID
    read -r -t 10 port <&"${FIXTURE[0]}"
    printf 'Fixture port: %s\n' "$port"
    # Faristol reads the port of the last connection from its settings.
    mkdir -p "$XDG_CONFIG_HOME/Can Picasoft"
    printf '[Connection]\nport=%s\n' "$port" > "$XDG_CONFIG_HOME/Can Picasoft/Faristol.conf"

    kwin_x11 --no-kactivities > "$out/kwin.log" 2>&1 &
    wm_pid=$!
    /usr/libexec/at-spi-bus-launcher --launch-immediately > "$out/at-spi.log" 2>&1 &
    bus_pid=$!
    orca --debug-file="$out/orca-debug.log" --user-prefs="$HOME/orca" > "$out/orca.log" 2>&1 &
    orca_pid=$!
    # Orca connects to speech-dispatcher while it starts, before it speaks "Screen reader on".
    for ((i = 0; i < 100; i++)); do
        [[ -S "$XDG_RUNTIME_DIR/speech-dispatcher/speechd.sock" ]] && break
        kill -0 "$orca_pid"
        sleep 0.2
    done
    [[ -S "$XDG_RUNTIME_DIR/speech-dispatcher/speechd.sock" ]] || { printf 'Orca did not start speech-dispatcher.\n' >&2; return 1; }
    sleep 2

    "$app" > "$out/app.log" 2>&1 &
    app_pid=$!
    atspi wait-app 30
    sleep 2

    mark connect
    atspi press "Connect to Joplin service"
    atspi wait-name "Connect to local Joplin" 10
    sleep 1
    # Never send the token to a port other than the fixture's.
    [[ $(atspi value "Local port") == "$port" ]] || { printf 'The dialog does not show the fixture port.\n' >&2; return 1; }
    # A wrong token first, so the dialog shows its connection error.
    mark connection-error
    press 'str faristol-wrong'
    press 'key Return'
    atspi wait-name "Joplin rejected the request. Check the authorization token and try again." 10
    sleep 2
    press 'keydown Control_L' 'key a' 'keyup Control_L'
    press 'str faristol-orca'
    mark progress
    press 'key Return'
    atspi wait-gone "Connect to local Joplin" 20

    mark gate-search
    press 'keydown Control_L' 'key k' 'keyup Control_L'
    press 'str gate'
    atspi wait-name "Gate a release" 10
    atspi wait-gone "Loading note preview…" 10

    mark selection
    python3 "$tools/speech.py" drive-selection "$out/orca-debug.log"
    sleep 1

    press 'key Escape'
    press 'key Escape'
    atspi headings > "$out/headings.tsv"
    # Orca 49 and later cycle structural navigation off, document mode and GUI mode with Orca+Z.
    # Orca 46 has no structural navigation in Qt applications, so these keys only record what it speaks.
    mark structural-mode
    press 'keydown Insert' 'key z' 'keyup Insert'
    press 'keydown Insert' 'key z' 'keyup Insert'
    mark headings
    press 'key h'
    press 'key h'
    press 'keydown Shift_L' 'key h' 'keyup Shift_L'
    # Turn structural navigation off again, so the later phases type into the search field.
    mark structural-off
    press 'keydown Insert' 'key z' 'keyup Insert'
    mark flat-review
    press 'key KP_Up'
    press 'key KP_Home'
    press 'key KP_Home'
    press 'key KP_Home'
    sleep 1

    # The fixture fails the body of Publishing checklist, so its preview and the note both fail.
    mark preview
    press 'keydown Control_L' 'key k' 'keyup Control_L'
    press 'keydown Control_L' 'key a' 'keyup Control_L'
    press 'str checklist'
    atspi wait-name "Loading note preview…" 10
    atspi wait-name "Joplin returned HTTP 500. Check Joplin and try again." 20
    sleep 2

    mark note-open-error
    atspi wait-status-after-key "Opening note…" 10 Return > "$out/opening-event.tsv"
    atspi wait-name "Joplin returned HTTP 500. Check Joplin and try again." 20
    sleep 2

    # Fail the search request itself after the successful searches.
    mark search-error
    press 'keydown Control_L' 'key k' 'keyup Control_L'
    press 'keydown Control_L' 'key a' 'keyup Control_L'
    press 'str unavailable'
    atspi wait-name "Some note contents could not be loaded." 20
    sleep 2

    mark end
    # speech.py counts a status message spoken up to this long after its phase ends.
    sleep "$(python3 -B -c 'import sys; sys.path.insert(0, sys.argv[1]); import speech; print(speech.LATE_SPEECH_SECONDS)' "$tools")"
    cleanup_session
    trap - EXIT
}

if [[ $# != 1 ]]; then
    printf 'Usage: %s NEW_OUTPUT_DIRECTORY_OUTSIDE_CHECKOUT\n' "$0" >&2
    exit 2
fi
tools=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
root=$(cd "$tools/../../.." && pwd -P)
output=$(realpath -m "$1")
if [[ "$output" == "$root" || "$output" == "$root/"* ]]; then
    printf 'Choose an output directory outside %s.\n' "$root" >&2
    exit 2
fi
app="$root/build/dev/bin/faristol"
[[ -x "$app" ]] || { printf 'Build with the CMake dev preset first.\n' >&2; exit 2; }
for tool in orca speech-dispatcher xvfb-run dbus-run-session kwin_x11 xte python3 /usr/libexec/at-spi-bus-launcher; do
    command -v "$tool" > /dev/null || { printf 'Missing %s.\n' "$tool" >&2; exit 2; }
done
mkdir -m 700 "$output"
profile=$(mktemp -d)
trap 'rm -rf -- "$profile"' EXIT
mkdir -m 700 "$profile"/{config,data,cache,run,orca}
# Flush each Orca debug line so the selection driver can wait for speech.
cat > "$profile/orca/orca-customizations.py" <<'PY'
from orca import debug

debug.debugFile.reconfigure(line_buffering=True)
PY
# Send speech-dispatcher's audio to libao's null driver so the check stays silent
# and never touches the system's audio configuration.
cp -r /etc/speech-dispatcher "$profile/config/speech-dispatcher"
sed -i -e 's|^# *AudioOutputMethod .*|AudioOutputMethod "libao"|' \
    -e 's|^# *DefaultModule espeak-ng$|DefaultModule espeak-ng|' \
    -e "s|^LogDir .*|LogDir \"$output/speech-dispatcher\"|" "$profile/config/speech-dispatcher/speechd.conf"
mkdir "$output/speech-dispatcher"
printf 'default_driver=null\n' > "$profile/.libao"

{
    printf 'Commit: %s\n' "$(git -C "$root" rev-parse HEAD)"
    # Orca names the session type of this shell, not of the private X session, so leave it out.
    printf 'Orca: %s\n' "$(orca --version | sed 's/, Session: .*//')"
    printf 'Qt: %s\n' "$(qtpaths6 --qt-version)"
    printf 'speech-dispatcher: %s\n' "$(speech-dispatcher --version | head -n 1)"
    printf 'AT-SPI: %s\n' "$(dpkg-query -W -f '${Version}' at-spi2-core 2> /dev/null || printf unknown)"
    printf 'KWin: %s\n' "$(kwin_x11 --version 2> /dev/null)"
    sha256sum "$app" "$tools"/{check.sh,fixture.py,atspi.py,speech.py}
} > "$output/versions.txt"

status=0
env -i PATH="$PATH" HOME="$profile" XDG_CONFIG_HOME="$profile/config" \
    XDG_DATA_HOME="$profile/data" XDG_CACHE_HOME="$profile/cache" XDG_RUNTIME_DIR="$profile/run" \
    XDG_CURRENT_DESKTOP=KDE KDE_SESSION_VERSION=6 LANG=C.UTF-8 TZ=UTC \
    QT_QPA_PLATFORM=xcb QT_QPA_PLATFORMTHEME=kde QT_QUICK_CONTROLS_STYLE=org.kde.desktop \
    QT_LINUX_ACCESSIBILITY_ALWAYS_ON=1 \
    xvfb-run -a -s '-screen 0 1600x1000x24 -dpi 96 -nolisten tcp' \
    dbus-run-session -- bash -c "$(declare -f orca_session)"$'\n''set -euo pipefail
        orca_session "$@"' -- "$output" "$app" "$tools" > "$output/session.log" 2>&1 || status=$?
if [[ $status != 0 ]]; then
    printf 'The Orca session failed with status %s. See %s.\n' "$status" "$output/session.log" >&2
    exit 2
fi
python3 "$tools/speech.py" "$output"
