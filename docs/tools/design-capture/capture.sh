#!/usr/bin/env bash
set -euo pipefail

capture_session() {
    local capture_dir=$1 faristol_binary=$2 tools_path=$3 window port desktop_weight fixed_weight
    local settings="$XDG_CONFIG_HOME/Can Picasoft/Faristol.conf"
    app_pid='' fixture_pid=''
    kwin_x11 --no-kactivities > "$capture_dir/kwin.log" 2>&1 &
    wm_pid=$!
    # The script finds the first-run page's Connect to Joplin service action by its accessible name, not by its position.
    /usr/libexec/at-spi-bus-launcher --launch-immediately > "$capture_dir/at-spi.log" 2>&1 &
    bus_pid=$!
    cleanup_session() {
        local pid
        for pid in "${app_pid:-}" "${fixture_pid:-}" "$wm_pid" "$bus_pid"; do
            if [[ -n "$pid" ]]; then
                kill "$pid" 2>/dev/null || true
                wait "$pid" 2>/dev/null || true
            fi
        done
    }
    trap cleanup_session EXIT
    trap 'exit 130' INT
    trap 'exit 143' TERM

    apply_theme() {
        local scheme=$1 font=$2 fixed=$3
        cp "/usr/share/color-schemes/$scheme.colors" "$XDG_CONFIG_HOME/kdeglobals"
        kwriteconfig6 --file kdeglobals --group General --key ColorScheme "$scheme"
        # Qt 6 reads a 10-field string as the Qt 5 format, where weight 400 becomes Black.
        kwriteconfig6 --file kdeglobals --group General --key font "DejaVu Sans,$font,-1,5,400,0,0,0,0,0,0,0,0,0,0,1"
        kwriteconfig6 --file kdeglobals --group General --key fixed "DejaVu Sans Mono,$fixed,-1,5,400,0,0,0,0,0,0,0,0,0,0,1"
        kwriteconfig6 --file kdeglobals --group Icons --key Theme breeze
        read_font_weights
        printf '%s\t%s\t%s\t%s\t%s\n' "$scheme" "$font" "$fixed" "$desktop_weight" "$fixed_weight" > "$XDG_RUNTIME_DIR/theme.tsv"
    }

    read_font_weights() {
        local probe
        probe=$("$(qtpaths6 --query QT_INSTALL_BINS)/qmltestrunner" -platform offscreen \
            -input "$tools_path/font-weight.qml" 2>&1) || {
            printf 'Font weight probe failed.\n%s\n' "$probe" >&2
            return 1
        }
        read -r desktop_weight fixed_weight < <(awk -F '\t' '$1 ~ /font-weights$/ {print $2, $3}' <<< "$probe") || true
        printf 'Effective font weights: desktop %s, fixed %s\n' "${desktop_weight:-unknown}" "${fixed_weight:-unknown}"
        if [[ "${desktop_weight:-}" != 400 || "${fixed_weight:-}" != 400 ]]; then
            printf 'Expected regular (400) desktop and fixed font weights.\n%s\n' "$probe" >&2
            return 1
        fi
    }

    launch() {
        local name=$1 i candidate
        "$faristol_binary" > "$capture_dir/$name-app.log" 2>&1 &
        app_pid=$!
        # Faristol first shows a startup progress window and then replaces it with the main
        # window (JOPL-0229). Only the main window's title ends in " — Faristol".
        for ((i=0; i<100; i++)); do
            for candidate in $(xprop -root _NET_CLIENT_LIST | awk -F '[ ,]+' '{for (i=1; i<=NF; i++) if ($i ~ /^0x[0-9a-f]+$/) print $i}'); do
                if [[ $(xprop -id "$candidate" _NET_WM_PID 2>/dev/null) == "_NET_WM_PID(CARDINAL) = $app_pid" &&
                      $(xprop -id "$candidate" _NET_WM_NAME 2>/dev/null) == *' — Faristol"' ]]; then
                    window=$candidate
                    return
                fi
            done
            kill -0 "$app_pid"
            sleep 0.1
        done
        xwininfo -root -tree
        printf 'Faristol window did not appear. See %s.\n' "$capture_dir/$name-app.log" >&2
        return 1
    }

    close_app() {
        kill "$app_pid"
        wait "$app_pid" 2>/dev/null || true
        app_pid=
        window=
    }

    type_keys() {
        xte "$@"
        sleep 0.35
    }

    screenshot() {
        local label=$1 expected_size=$2 state=$3 size
        xte 'mousemove 1500 900'
        sleep 0.35
        # Every capture shows a fixture library. Stop if Faristol shows its first-run page instead.
        if ! atspi wait-gone 'Open your Joplin notes' 5; then
            import -window "$window" "$capture_dir/$label-first-run.png"
            printf '%s shows the first-run page instead of the fixture library.\n' "$label" >&2
            return 1
        fi
        import -window "$window" "$capture_dir/$label.png"
        size=$(identify -format '%wx%h' "$capture_dir/$label.png")
        if [[ "$size" != "$expected_size" ]]; then
            printf '%s has content size %s, expected %s.\n' "$label" "$size" "$expected_size" >&2
            return 1
        fi
        printf '%s\t%s\t%s\t%s\t%s\n' \
            "$label.png" "$(cat "$XDG_RUNTIME_DIR/theme.tsv")" "$size" "1" "$state" >> "$capture_dir/native-states.tsv"
        printf '%s %s %s\n' "$label" "$size" "$state"
    }

    # The first-run page, captured before connect_fixture connects (README screenshot).
    screenshot_first_run() {
        local label=$1
        xte 'mousemove 1500 900'
        sleep 0.5
        import -window "$window" "$capture_dir/$label.png"
        printf '%s\t%s\t%s\t%s\t%s\n' "$label.png" "$(cat "$XDG_RUNTIME_DIR/theme.tsv")" \
            "$(identify -format '%wx%h' "$capture_dir/$label.png")" 1 'Fresh profile · first-run page' >> "$capture_dir/native-states.tsv"
        printf '%s first-run\n' "$label"
    }

    atspi() { python3 "$tools_path/../orca-check/atspi.py" "$@"; }

    click_client() {
        local x y
        read -r x y < <(xwininfo -id "$window" | awk '/Absolute upper-left X:/{x=$NF} /Absolute upper-left Y:/{print x, $NF}')
        type_keys "mousemove $((x + $1)) $((y + $2))" 'mouseclick 1'
    }

    start_fixture() {
        local mode=$1
        coproc LOOPBACK { exec python3 "$tools_path/fixture.py" "$mode" 2> "$capture_dir/fixture-$mode.log"; }
        fixture_pid=$LOOPBACK_PID
        read -r -t 10 port <&"${LOOPBACK[0]}"
        printf 'Fixture %s port: %s\n' "$mode" "$port"
    }

    stop_fixture() {
        kill "$fixture_pid"
        wait "$fixture_pid" 2>/dev/null || true
        fixture_pid=
    }

    connect_fixture() {
        local shown_port
        # A fresh profile opens on the first-run page. Seeing it here proves that the
        # screenshot check for that page can find it.
        if ! atspi wait-app 30 || ! atspi wait-name 'Open your Joplin notes' 30 > /dev/null; then
            printf 'Faristol did not open on its first-run page.\n' >&2
            import -window "$window" "$capture_dir/connection-diagnostic.png"
            return 1
        fi
        if [[ -n ${first_run_label:-} ]]; then
            screenshot_first_run "$first_run_label"
            first_run_label=
        fi
        # Press the action through AT-SPI, so a new toolbar action cannot move the target.
        if ! atspi press 'Connect to Joplin service' \
            || ! atspi wait-name 'Connect to local Joplin' 10 > /dev/null; then
            printf 'The connection dialog did not open from the Connect to Joplin service action.\n' >&2
            import -window "$window" "$capture_dir/connection-diagnostic.png"
            return 1
        fi
        # The dialog moves focus to the token field when it has opened.
        sleep 0.5
        type_keys 'str faristol-capture' 'key Tab' 'keydown Control_L' 'key a' 'keyup Control_L' "str $port"
        type_keys 'key Tab' 'key Tab'
        # Confirm the typed port before submitting so a failed replay cannot use
        # the dialog's default Joplin port.
        shown_port=$(atspi value 'Local port') || shown_port=''
        if [[ "$shown_port" != "$port" ]]; then
            printf 'Could not confirm fixture port %s in the connection dialog; it shows %s.\n' \
                "$port" "${shown_port:-no port}" >&2
            import -window "$window" "$capture_dir/connection-diagnostic.png"
            return 1
        fi
        type_keys 'key space'
        if ! atspi wait-gone 'Open your Joplin notes' 10; then
            printf 'Faristol did not open the fixture library on port %s.\n' "$port" >&2
            import -window "$window" "$capture_dir/connection-diagnostic.png"
            return 1
        fi
        sleep 0.5
    }

    # Opens Configure Faristol with its shortcut, Ctrl+Shift+comma, and captures the FormCard page (JOPL-0168).
    # The action is in the application menu, so the toolbar has no button for it.
    capture_configure() {
        local label=$1 state=$2
        type_keys 'keydown Control_L' 'keydown Shift_L' 'key comma' 'keyup Shift_L' 'keyup Control_L'
        if ! atspi wait-name 'Web Clipper port' 10 > /dev/null; then
            printf 'The Configure Faristol dialog did not open.\n' >&2
            import -window "$window" "$capture_dir/$label-diagnostic.png"
            return 1
        fi
        # The dialog moves focus to the port field when it has opened.
        sleep 0.5
        screenshot "$label" 1240x812 "$state"
        type_keys 'key Escape'
        atspi wait-gone 'Web Clipper port' 10
    }

    # The import wizard (JOPL-0169): open it with Ctrl+I, choose a copy of gate-a-video.md by typing
    # its path in the file dialog, and capture each step. Escape closes it without importing. $1 is
    # added to each image name, such as -dark for the dark colour scheme.
    capture_import_wizard() {
        local suffix=${1:-}
        type_keys 'keydown Control_L' 'key i' 'keyup Control_L'
        if ! atspi wait-name 'Step 1 of 3: Choose the file' 10 > /dev/null; then
            printf 'The import wizard did not open with Ctrl+I.\n' >&2
            import -window "$window" "$capture_dir/import-diagnostic.png"
            return 1
        fi
        screenshot "import-file$suffix" 1240x812 'Library fixture · Import wizard · step 1, placeholder with Choose File…'
        atspi press 'Choose File…'
        if ! atspi wait-name 'Choose a Markdown file to import' 10 > /dev/null; then
            printf 'The file dialog did not open from Choose File.\n' >&2
            import -window "$window" "$capture_dir/import-diagnostic.png"
            return 1
        fi
        sleep 0.5
        # Import a copy in the private profile, so the summary shows no path from this machine.
        mkdir -p "$HOME/Documents"
        cp "$tools_path/gate-a-video.md" "$HOME/Documents/"
        type_keys "str $HOME/Documents/gate-a-video.md" 'key Return'
        if ! atspi wait-name 'gate-a-video.md' 10 > /dev/null; then
            printf 'The import wizard did not read gate-a-video.md.\n' >&2
            import -window "$window" "$capture_dir/import-diagnostic.png"
            return 1
        fi
        screenshot "import-file-chosen$suffix" 1240x812 'Library fixture · Import wizard · step 1, gate-a-video.md summary, detected as Markdown'
        atspi press 'Next'
        atspi wait-name 'Step 2 of 3: Choose the notebook' 10 > /dev/null
        screenshot "import-notebook$suffix" 1240x812 'Library fixture · Import wizard · step 2, framed notebook tree with a filter'
        atspi press 'Next'
        atspi wait-name 'Step 3 of 3: Review the note' 10 > /dev/null
        screenshot "import-review$suffix" 1240x812 'Library fixture · Import wizard · step 3, title and destination form, framed preview'
        type_keys 'key Escape'
        atspi wait-gone 'Step 3 of 3: Review the note' 10
    }

    # Ctrl+K after a note opened from a search returns to that search with its text, so select
    # the text before typing over it.
    find_text() {
        type_keys 'keydown Control_L' 'key k' 'key a' 'keyup Control_L' "str $1"
    }

    # Search for $1 and open the result called $2. Service searches answer after a short delay
    # (JOPL-0213), and an Escape before the results arrive cancels the open, so wait for the row.
    open_found() {
        find_text "$1"
        atspi wait-name "$2" 10 > /dev/null
        type_keys 'key Return' 'key Escape'
    }

    printf 'image\tscheme\tdesktop_font_pt\tfixed_font_pt\tdesktop_font_weight\tfixed_font_weight\tcontent_size_px\tscale\tstate\n' > "$capture_dir/native-states.tsv"
    xdpyinfo | awk '/dimensions:|resolution:/{print}'
    fc-match 'DejaVu Sans'
    fc-match 'DejaVu Sans Mono'
    qtpaths6 --qt-version
    kwin_x11 --version
    printf 'Private profile: %s\n' "$HOME"

    # The library captures read src/Sample.js through the loopback library fixture. Its covers
    # are stored per-notebook cover choices in the private profile, as the cover picker stores them.
    mkdir -p "${settings%/*}"
    python3 "$tools_path/fixture.py" covers > "$settings"
    start_fixture library

    apply_theme BreezeLight 10 10
    launch light
    first_run_label=first-run
    connect_fixture
    open_found 'console' 'Gate a video'
    click_client 1085 128
    screenshot reader 1240x812 'Library fixture · Work › Bravo › Procedures · Gate a video'
    type_keys 'key F2'
    screenshot editor 1240x812 'Library fixture · Procedures · Gate a video · unchanged Markdown draft'
    type_keys 'key Escape' 'keydown Alt_L' 'key Up' 'keyup Alt_L'
    screenshot bravo 1240x812 'Library fixture · Work › Bravo · Procedures, Tickets and Project handoff'
    type_keys 'key Escape'
    screenshot shelf-light 1240x812 'Library fixture · six covers · Resume Gate a video'
    capture_configure configure-light 'Configure Faristol · Library and Display groups'
    capture_import_wizard
    # README states outside the Work notebooks: an image note, its draft, a note with file
    # attachments and a search.
    open_found 'planning session' 'Whiteboard photo'
    click_client 1085 128
    screenshot image-note 1240x812 'Library fixture · Digital Setup · Whiteboard photo'
    type_keys 'key F2'
    screenshot image-editor 1240x812 'Library fixture · Digital Setup · Whiteboard photo · unchanged Markdown draft'
    type_keys 'key Escape'
    open_found 'Keep these together' 'Warranty papers'
    click_client 1085 128
    screenshot attachments 1240x812 'Library fixture · Personal · Warranty papers · PDF and OpenDocument attachments'
    find_text panel
    atspi wait-name 'Desktop tour recording' 10 > /dev/null
    screenshot search 1240x812 'Library fixture · panel · Desktop tour recording with its video'
    close_app

    apply_theme BreezeDark 10 10
    launch dark
    connect_fixture
    open_found 'console' 'Gate a video'
    click_client 1085 128
    type_keys 'keydown Alt_L' 'key Up' 'keyup Alt_L'
    screenshot bravo-dark 1240x812 'Library fixture · Work › Bravo · dark sidebar with Procedures, Tickets and Project handoff'
    type_keys 'key Escape'
    screenshot shelf-dark 1240x812 'Library fixture · six covers · Resume Gate a video'
    capture_configure configure-dark 'Configure Faristol · dark Library and Display groups'
    capture_import_wizard -dark
    open_found 'planning session' 'Whiteboard photo'
    click_client 1085 128
    screenshot image-note-dark 1240x812 'Library fixture · Digital Setup · dark Whiteboard photo'
    close_app

    # Below the narrow breakpoint the note takes the whole width, and F9 opens the sidebar over
    # it (JOPL-0203). 720 px with a 16 pt font, as for the narrow search captures.
    apply_theme BreezeLight 16 14
    launch narrow-notebook
    connect_fixture
    python3 "$tools_path/resize.py" "$window" 720 812
    sleep 0.35
    find_text console
    atspi wait-name 'Gate a video' 10 > /dev/null
    type_keys 'key Return'
    screenshot reader-narrow 720x812 'Library fixture · Procedures · Gate a video · note at full width'
    type_keys 'key F9'
    screenshot reader-narrow-sidebar 720x812 'Library fixture · Procedures · Gate a video · sidebar open over the note'
    type_keys 'key Escape' 'key F2'
    screenshot editor-narrow 720x812 'Library fixture · Procedures · Gate a video · unchanged Markdown draft at full width'
    close_app
    stop_fixture

    # The search captures start from a clean Faristol profile with no stored covers.
    rm -f -- "$settings"
    start_fixture search

    apply_theme BreezeLight 10 10
    launch wide-search
    connect_fixture
    find_text gate
    atspi wait-name 'Release gates' 10 > /dev/null
    screenshot search-wide 1240x812 'Search fixture · gate · 3 notes, 1 notebook · Gate a video preview'
    close_app

    apply_theme BreezeDark 10 10
    launch wide-search-dark
    connect_fixture
    find_text gate
    atspi wait-name 'Release gates' 10 > /dev/null
    screenshot search-wide-dark 1240x812 'Search fixture · gate · 3 notes, 1 notebook · dark Gate a video preview'
    close_app

    apply_theme BreezeLight 16 14
    launch narrow-search
    connect_fixture
    find_text gate
    atspi wait-name 'Release gates' 10 > /dev/null
    python3 "$tools_path/resize.py" "$window" 720 812
    sleep 0.35
    screenshot search-narrow-results 720x812 'Search fixture · gate · 3 notes, 1 notebook · results pane'
    type_keys 'key Tab' 'key Tab' 'key space'
    screenshot search-narrow-preview 720x812 'Search fixture · gate · Gate a video preview pane'
    type_keys 'key space'
    screenshot search-narrow-return 720x812 'Search fixture · returned to gate results with Gate a video selected'
    close_app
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
mkdir -m 700 "$output"
printf 'Capture log: %s\n' "$output/capture.log"
profile=$(mktemp -d)
trap 'rm -rf -- "$profile"' EXIT
mkdir -m 700 "$profile"/{config,data,cache,run}
printf '[Compositing]\nEnabled=false\n' > "$profile/config/kwinrc"
cat > "$profile/bus.conf" <<'BUS'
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

{
    git -C "$root" rev-parse HEAD
    sha256sum "$app" "$tools"/{capture.sh,fixture.py,font-weight.qml,gate-a-video.md,resize.py} \
        "$tools/../orca-check/atspi.py" "$root/src/Sample.js"
    printf 'Platform: XCB · style: Breeze · icons: breeze · display scale: 1 · timezone: UTC\n'
    # xvfb-run stops Xvfb without waiting for it, and Xvfb's Mesa can write its shader cache
    # after the profile is removed. With the cache off, nothing writes to the profile late.
    env -i PATH="$PATH" HOME="$profile" XDG_CONFIG_HOME="$profile/config" MESA_SHADER_CACHE_DISABLE=true \
        XDG_DATA_HOME="$profile/data" XDG_CACHE_HOME="$profile/cache" XDG_RUNTIME_DIR="$profile/run" \
        XDG_CURRENT_DESKTOP=KDE KDE_SESSION_VERSION=6 LANG=C.UTF-8 TZ=UTC \
        QT_QPA_PLATFORM=xcb QT_QPA_PLATFORMTHEME=kde QT_QUICK_CONTROLS_STYLE=org.kde.desktop \
        QT_SCALE_FACTOR=1 QT_QUICK_BACKEND=software QT_STYLE_OVERRIDE=Breeze \
        QT_LINUX_ACCESSIBILITY_ALWAYS_ON=1 \
        xvfb-run -a -s '-screen 0 1600x1000x24 -dpi 96 -nolisten tcp' \
        dbus-run-session --config-file="$profile/bus.conf" -- bash -c "$(declare -f capture_session)"$'\n''set -euo pipefail
            capture_session "$@"' -- "$output" "$app" "$tools"
} > "$output/capture.log" 2>&1
