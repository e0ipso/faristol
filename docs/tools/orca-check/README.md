# Check what Orca speaks

This check runs the Orca screen reader against Faristol and compares what Orca
speaks with the PRD's Orca acceptance row. It needs no audio device and no
display. Use it to confirm a fix to an announcement, or to record the result
for a new Orca or Qt version.

The check needs Linux with Bash, Python 3 with the AT-SPI GObject bindings
(`gi.repository.Atspi`), Orca, speech-dispatcher with espeak-ng and its libao
output plugin, AT-SPI 2, Xvfb with `xvfb-run`, `dbus-run-session`, `kwin_x11`
and `xte` from xautomation. Build Faristol with the development preset first.

```sh
cmake --preset dev
cmake --build --preset dev --parallel
bash docs/tools/orca-check/check.sh "$(mktemp -d)/orca"
```

The command exits 0 when all criteria pass, 1 when a criterion fails and 2
when the session cannot run. It prints one result row for each check. A
check with the verdict `info` or `not-required` records evidence and never
fails the run.

When the machine is busy, Orca can speak a status message after the script
starts the next phase. A status check therefore also counts its text up to
`LATE_SPEECH_SECONDS` (5 seconds, in [`speech.py`](speech.py)) after its
phase ends. The text must still be spoken exactly once. A line in a later
phase whose own check expects the same text, such as the HTTP 500 message of
`note-open-error`, belongs to that later phase. After the script marks `end`,
it keeps the session running for the same time to capture late speech.

To test these rules without Orca, run
`python3 -B -m unittest discover -s docs/tools/orca-check`.

## Another Orca version

The check runs the first `orca` on `PATH`. To test another version, put its
`bin` directory first, for example
`PATH="$prefix/bin:$PATH" bash docs/tools/orca-check/check.sh "$(mktemp -d)/orca"`.
`versions.txt` records the version that ran.

Orca 49.7 needs AT-SPI 2.52 or later, the Python module `dasbus` and Meson;
Orca 50 and later need AT-SPI 2.56 or later. To build 49.7 without root,
make a virtual environment with the system site packages and install
`meson`, `ninja`, `dasbus` and `pkgconf` in it. Without the AT-SPI and
PyGObject development packages, give Meson small `.pc` files that state the
installed `atspi-2`, `atk-bridge-2.0` and `pygobject-3.0` versions. Without
`itstool`, remove `subdir('help')` from Orca's `meson.build`. Then run
`meson setup` with `--prefix` set to a new temporary directory, and
`meson install`.

## Session

`check.sh` starts a private 1600 × 1000 Xvfb display, a private D-Bus session
and KWin, with temporary HOME and XDG directories. It starts the AT-SPI bus,
then Orca with its debug log in the output directory. Orca starts its own
speech-dispatcher on the private runtime directory. A private
speech-dispatcher configuration sends the audio to libao's null driver, so
the check is silent and does not change the system's audio configuration. On
exit, the script stops Faristol, Orca, that speech-dispatcher, the fixture,
the AT-SPI bus and KWin, then removes the temporary directories.

[`fixture.py`](fixture.py) serves four notes and six notebooks from a random
loopback port. It waits 1.5 seconds before it answers `/folders`, so the
connection shows its progress bar. It returns matching notes and their bodies
through `/search` so Faristol can show excerpts. The query `unavailable` returns
HTTP 503 and Faristol shows **Some note contents could not be loaded.** The
fixture delays note details by 4 seconds so Faristol shows **Loading note
preview…** and **Opening note…**. Details for **Publishing checklist**
return HTTP 500, so both the preview and the reader show **Joplin returned
HTTP 500. Check Joplin and try again.** It refuses every token except
`faristol-orca`.
The script writes the fixture's port to Faristol's private settings. It confirms
the port in the connection dialog before it sends a token.

[`atspi.py`](atspi.py) reads Faristol's accessibility tree to open the
connection dialog, to wait for each state and to list the headings on
screen. Key presses go through XTest, so Orca receives them as a user's keys.

For the note-opening phase, the driver subscribes to Faristol's AT-SPI events
before sending Return. It records the exact **Opening note…** status bar's
showing event in `opening-event.tsv`, so the phase can proceed even if the
status is gone by the time the driver checks for the HTTP 500 alert. The
speech check still requires Orca to speak the alert once in that phase.

For the search selection phase, the driver waits for each expected Orca
speech line before sending the next key. The private Orca preferences flush
the debug log line by line. If an announcement is missing after 10 seconds,
the session log identifies the step, key and expected text.

## Steps and checks

| Phase | Keys | Check |
| --- | --- | --- |
| `connection-error` | Type a wrong token and press Return | `status-connection-error`: Orca speaks **Joplin rejected the request. Check the authorization token and try again.** once. |
| `progress` | Select the wrong token, type the token and press Return | `status-progress`: Orca speaks **Working…** once. |
| `gate-search` | Ctrl+K, type `gate`, wait for the results and the first preview | Sets up the results for the selection check. |
| `selection` | Down, Down, Up | `search-selection`: Orca speaks title, path and position for each move: **Gate a release, FOSS Dev › Procedures, 2 of 3**, then **Release gates, FOSS Dev, 3 of 3**, then the first again. |
| `structural-mode` | Escape twice, then Orca+Z twice | `structural-mode`: information only. It records what Orca+Z speaks here and in `structural-off`. Orca 49 and later cycle structural navigation from off to document mode to GUI mode. Orca 46 speaks nothing. |
| `headings` | H, H, Shift+H | `heading-navigation`: not required. It records the headings that AT-SPI shows on screen and what H and Shift+H speak. Orca 46 has no heading navigation in Qt applications, and Orca 49.7 has none in Faristol with Qt 6.10, so the PRD does not require it. |
| `structural-off` | Orca+Z | Turns structural navigation off again, so the later phases type into the search field. |
| `flat-review` | Keypad 8, then keypad 7 three times | `flat-review`: information only. It records the lines that Orca's flat review reads. |
| `preview` | Ctrl+K, select the query, type `checklist`, wait for the loading status and preview error | `status-loading` and `status-preview-error`: Orca speaks **Loading note preview…** once and **Joplin returned HTTP 500. Check Joplin and try again.** once. |
| `note-open-error` | Return to open **Publishing checklist**, wait for the note error | `status-note-open-error`: Orca speaks the same HTTP 500 message once, from the reader's alert. |
| `search-error` | Ctrl+K, select the query, type `unavailable`, wait for the search error | `status-error`: Orca speaks **Some note contents could not be loaded.** once. |

## Output

| File | Content |
| --- | --- |
| `results.tsv` | One row for each check, with its verdict and evidence. |
| `speech.tsv` | Each `SPEECH OUTPUT` line from Orca's debug log, with its time. |
| `phases.tsv` | The start time of each phase. A phase ends where the next one starts. Status checks also count late speech, as given above. |
| `headings.tsv` | The headings that AT-SPI shows before the heading phase. |
| `orca-debug.log` | Orca's full debug log, with the AT-SPI events that Orca received. |
| `versions.txt` | The commit, the Orca, Qt, speech-dispatcher, AT-SPI and KWin versions, and the SHA-256 of Faristol and of each script. |
| `session.log`, `app.log`, `fixture.log` | Session, Faristol and fixture output. The fixture log has no credentials. |

The status checks also report the roles of the AT-SPI events that Orca
received for each text. Use them to tell text that Orca received and did not
speak from text that never reached Orca. The latest result is in
[the research report](../../research/orca-screen-reader-check.md).
