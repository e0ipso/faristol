# Check what Orca speaks

This check runs the Orca screen reader against Folio and compares what Orca
speaks with the PRD's Orca acceptance row. It needs no audio device and no
display. Use it to confirm a fix to an announcement, or to record the result
for a new Orca or Qt version.

The check needs Linux with Bash, Python 3 with the AT-SPI GObject bindings
(`gi.repository.Atspi`), Orca, speech-dispatcher with espeak-ng and its libao
output plugin, AT-SPI 2, Xvfb with `xvfb-run`, `dbus-run-session`, `kwin_x11`
and `xte` from xautomation. Build Folio with the development preset first.

```sh
cmake --preset dev
cmake --build --preset dev --parallel
bash docs/tools/orca-check/check.sh "$(mktemp -d)/orca"
```

The command exits 0 when all criteria pass, 1 when a criterion fails and 2
when the session cannot run. It prints one result row for each check. A
check with the verdict `info` or `not-required` records evidence and never
fails the run.

## Session

`check.sh` starts a private 1600 × 1000 Xvfb display, a private D-Bus session
and KWin, with temporary HOME and XDG directories. It starts the AT-SPI bus,
then Orca with its debug log in the output directory. Orca starts its own
speech-dispatcher on the private runtime directory. A private
speech-dispatcher configuration sends the audio to libao's null driver, so
the check is silent and does not change the system's audio configuration. On
exit, the script stops Folio, Orca, that speech-dispatcher, the fixture,
the AT-SPI bus and KWin, then removes the temporary directories.

[`fixture.py`](fixture.py) serves four notes and six notebooks from a random
loopback port. It waits 1.5 seconds before it answers `/folders`, so the
connection shows its progress bar. It waits 4 seconds before each note body,
so search shows **Loading note contents…**, and it fails the body of
**Publishing checklist** with HTTP 500, so search then shows **Some note
contents could not be loaded.** The same failure makes the preview and the
opened note of **Publishing checklist** show **Joplin returned HTTP 500.
Check Joplin and try again.** It refuses every token except `folio-orca`.
The script writes the fixture's port to Folio's private settings. It confirms
the port in the connection dialog before it sends a token.

[`atspi.py`](atspi.py) reads Folio's accessibility tree to open the
connection dialog, to wait for each state and to list the headings on
screen. Key presses go through XTest, so Orca receives them as a user's keys.

## Steps and checks

| Phase | Keys | Check |
| --- | --- | --- |
| `connection-error` | Type a wrong token and press Return | `status-connection-error`: Orca speaks **Joplin rejected the request. Check the authorization token and try again.** once. |
| `progress` | Select the wrong token, type the token and press Return | `status-progress`: Orca speaks **Working…** once. |
| `loading` | Ctrl+K, type `gate`, wait for the load error | `status-loading` and `status-error`: Orca speaks **Loading note contents…** once and **Some note contents could not be loaded.** once. |
| `selection` | Down, Down, Up | `search-selection`: Orca speaks title, path and position for each move: **Gate a release, FOSS Dev › Procedures, 2 of 3**, then **Release gates, FOSS Dev, 3 of 3**, then the first again. |
| `headings` | Escape twice, then H, H, Shift+H | `heading-navigation`: not required. It records the headings that AT-SPI shows on screen and what H and Shift+H speak. Orca 46 has no heading navigation in Qt applications, so the PRD does not require it. |
| `flat-review` | Keypad 8, then keypad 7 three times | `flat-review`: information only. It records the lines that Orca's flat review reads. |
| `preview-error` | Ctrl+K, select the query, type `checklist`, wait for the preview error | `status-preview-error`: Orca speaks **Joplin returned HTTP 500. Check Joplin and try again.** once. |
| `note-open-error` | Return to open **Publishing checklist**, wait for the note error | `status-note-open-error`: Orca speaks the same HTTP 500 message once, from the reader's alert. |

## Output

| File | Content |
| --- | --- |
| `results.tsv` | One row for each check, with its verdict and evidence. |
| `speech.tsv` | Each `SPEECH OUTPUT` line from Orca's debug log, with its time. |
| `phases.tsv` | The start time of each phase. A phase ends where the next one starts. |
| `headings.tsv` | The headings that AT-SPI shows before the heading phase. |
| `orca-debug.log` | Orca's full debug log, with the AT-SPI events that Orca received. |
| `versions.txt` | The commit, the Orca, Qt, speech-dispatcher, AT-SPI and KWin versions, and the SHA-256 of Folio and of each script. |
| `session.log`, `app.log`, `fixture.log` | Session, Folio and fixture output. The fixture log has no credentials. |

The status checks also report the roles of the AT-SPI events that Orca
received for each text. Use them to tell text that Orca received and did not
speak from text that never reached Orca. The latest result is in
[the research report](../../research/orca-screen-reader-check.md).
