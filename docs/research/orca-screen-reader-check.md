# Orca screen-reader check

## Messages that appear together, after JOPL-0200

On 3 December 2026 Faristol started to speak messages that appear together as
one announcement (JOPL-0200). All `Announcer` objects now send their
messages through one queue, `src/AnnouncementQueue.js`. The queue joins
the messages that wait together in one announcement, in the order they
appeared. That announcement is assertive when one of the messages is an
alert. Announcements are at least 250 ms apart.

Spacing alone was not enough. With the announcements only spaced 250 ms
apart, Orca 49.7 handled **Loading note preview…** and **Loading note
contents…** 348 ms, 1 ms and 193 ms apart in three runs. Orca was busy
with the search field's events, so it handled the two announcements
almost together, and the second run failed `status-loading` again.

With the joined announcement, Orca 49.7 spoke **Loading note preview…
Loading note contents…** as one line. The check reported every status
check as pass in three consecutive runs, and Orca logged no ignored
announcement. Orca 46.1 also passed every status check. The runs used
Faristol built from `b18ae2a82fc30cbbdf2c0bd192256068bc710419` with the
JOPL-0200 change, Qt 6.10.2, AT-SPI 2.52.0, speech-dispatcher 0.12.0-rc2
and KWin 6.6.4 (X11).

## Heading navigation with Orca 49.7

On 3 December 2026 the check ran with Orca 49.7 (JOPL-0153). Faristol has no
heading navigation with Orca 49.7 either. The check now presses Orca+Z
twice before H, H and Shift+H, and once after them. Three consecutive runs
on `34b17356e64c9ecde3d0e5f29754dc20c7c3a9a2` gave the same speech:

| Keys | Orca 49.7 spoke |
| --- | --- |
| Orca+Z | **Document mode**, then **Not supported for this location.** |
| Orca+Z | **GUI mode**, then **Not supported for this location.** |
| H, H, Shift+H | The key name, then **No more headings.**, for each key |
| Orca+Z | **Structural navigation disabled** |

AT-SPI showed the headings **Notebooks** and **2 notebooks** on screen.
Orca's debug log gives the cause. In GUI mode Orca uses the Faristol window as
the root, and then logs `AXCollection: [frame: 'Notebooks — Faristol']
does not implement this interface.` Orca 49 finds headings only through the
AT-SPI Collection interface (`ax_collection.py`). Orca 51.2 and the current
source at `fbd855e0795dfc5107d82b5bcb08941206152413` do the same and have
no other search. Qt 6.10.2, which this machine has, does not implement
Collection. Qt added it in commit `7a478ff96f27` ("a11y atspi: Support
AT-SPI Collection interface"), first released in Qt 6.11.0. So heading
navigation in Faristol probably needs Orca 49 or later and Qt 6.11 or later.
That combination was not tested: this machine has only Qt 6.10.2.

The same runs found a second difference. With Orca 49.7, **Loading note
contents…** was not spoken, so `status-loading` failed in all three runs.
Faristol announces **Loading note preview…** and **Loading note contents…**
less than 1 ms apart. Orca 49.7 ignores an `object:announcement` that comes
less than 0.1 seconds after another one from the same application
(`_ignore` in `event_manager.py`, also in Orca 51.2), and logged `Ignoring
object:announcement due to multiple instances in short time`. Every other
status check and `search-selection` passed. With Orca 46.1 the changed
check still passed every check, and Orca+Z spoke nothing.

Orca 49.7 was built from its source tag `49.7` (`81e6c3339`) into a
temporary prefix, without its help pages, as
[the Orca check](../tools/orca-check/README.md) describes. Orca 50 and later
need AT-SPI 2.56 or later, and this machine has 2.52. The runs used Qt
6.10.2, AT-SPI 2.52.0, speech-dispatcher 0.12.0-rc2 and KWin 6.6.4 (X11).

The PRD's Orca row was not changed. The owner's answer on a minimum Orca
version is not recorded yet.

## Late speech under load

On 2 December 2026 the status checks were changed to also count late speech
(JOPL-0152). Before, a check counted only the speech between the start of
its phase and the start of the next phase. When the machine was busy, Orca
sometimes spoke a message just after the next phase started, so the check
failed although Orca spoke the message once. Now a status check also counts
its text up to 5 seconds after its phase ends. Two occurrences still fail.
After `end`, the script keeps the session running for 5 more seconds, so a
late note-open error is also in the log. The script does not read Orca's
debug log during the session, because Orca writes that log with a buffer.

Five consecutive runs on `445c8bf18b49b72f76b5fb59122c066335da11bb` with
this change exited 0 and gave the same verdicts: every status check and
`search-selection` passed, `heading-navigation` reported `not-required` and
`flat-review` reported `info`. The one-minute load average was 4.3 to 7.4
on 8 cores, from other projects on the machine. In the first run Orca spoke
**Working…** 0.18 seconds after the `loading` phase started. The earlier
`speech.py` reports `status-progress` as a fail for that run, and the new
one reports a pass. These runs did not reach the load average above 20 of
the JOPL-0143 failures. The runs used Orca 46.1, Qt 6.10.2, AT-SPI 2.52.0,
speech-dispatcher 0.12.0-rc2 and KWin 6.6.4 (X11).

## Heading navigation is not required

On 2 December 2026 the project owner decided to remove heading navigation
from the PRD's Orca acceptance row (JOPL-0143). Orca 46 enables no
structural navigation in Qt applications, so Faristol cannot meet that
criterion by changing its own code. Faristol keeps the heading role on its page
and section titles (JOPL-0093). The check still presses H, H and Shift+H and
records what Orca speaks, but `heading-navigation` now has the verdict
`not-required` and does not fail the run.

After the change, a run on `c61b93e1dcf6810e0a31b449ecf31ad110ece93e` with
Orca 46.1, Qt 6.10.2, AT-SPI 2.52.0, speech-dispatcher 0.12.0-rc2 and KWin
6.6.4 (X11) exited 0. Every status check and `search-selection` passed, and
`heading-navigation` reported `not-required`: AT-SPI showed the headings
**Notebooks** and **2 notebooks**, and H, H and Shift+H spoke only the key
names. Three earlier runs on the same commit each failed one status check
while the machine had a load average above 20. In two of them Orca spoke
**Working…** 0.1 and 2.1 seconds after the next phase started. In the other
Orca did not speak the note-open error at all. Each of those checks passed in
the other runs.

Newer Orca releases change this. The Orca 49.beta release notes say that
structural navigation is now available in all applications, toggled with
Orca+Z. The current Orca source (`52.alpha`, after the 51.2 release of 21
November 2026) has a GUI mode in `structural_navigator.py` that searches the
active window when the focus is not in a document. So an upstream proposal
for heading navigation in Qt is not necessary. The first section records the
result with Orca 49.7.

## Connection, preview and note-open errors

On 2 December 2026 the check was extended to the connection error, the search
preview error and the note-open error. Orca spoke **Joplin rejected the
request. Check the authorization token and try again.** once in the
connection dialog, and **Joplin returned HTTP 500. Check Joplin and try
again.** once from the search preview and once from the reader. All three
messages reached Orca as `object:announcement` events from alerts. The
earlier status checks and `search-selection` still passed, and
`heading-navigation` still failed for the cause given below.

Four of five runs completed, with the same verdicts. In the first run the
session stopped at the `loading` phase: **Some note contents could not be
loaded.** did not appear within 20 seconds, although the fixture had failed
the body. The later runs did not repeat it. The runs used Faristol built from
`ab8534bc64e7e23d4ea3771b554047bc340fd831`, Orca 46.1, Qt 6.10.2, AT-SPI
2.52.0, speech-dispatcher 0.12.0-rc2 and KWin 6.6.4 (X11).

## Result after JOPL-0142

On 2 December 2026, after JOPL-0142, Orca spoke **Working…**, **Loading note
contents…** and **Some note contents could not be loaded.** once each. The
check reported `status-progress`, `status-loading` and `status-error` as pass
in three consecutive runs. `search-selection` still passed and
`heading-navigation` still failed, for the cause given below. The runs used
Faristol built from `fee4cb91ca9e541650dbf8dc4b1af895b09dc494` with the JOPL-0142
change, Orca 46.1, Qt 6.10.2, AT-SPI 2.52.0, speech-dispatcher 0.12.0-rc2 and
KWin 6.6.4 (X11).

Faristol now calls `Accessible.announce` from `src/Announcer.qml` when a
progress, loading or error message appears or its text changes. Errors use
assertive politeness and other messages use polite politeness. The status
bar and alert roles and names did not change. At that point the Orca check
did not drive the connection error, the note-open error or the search preview
messages; the section above records that result.
The `faristol.announcements` test (`tests/tst_announcements.qml`) checks that
each of them is announced once, through the same `Accessible.announce` call.

## First result

On 2 December 2026, Orca spoke the selected search result correctly. It did
not speak the progress, loading or error text, and it had no heading
navigation in Faristol. Two of the three JOPL-0121 criteria failed. The run used
Faristol built from `302cb5bb8f00c58cc621e9bd85591cec54e59cf8` with Orca 46.1,
Qt 6.10.2, AT-SPI 2.52.0, speech-dispatcher 0.12.0-rc2 and KWin 6.6.4 (X11).

## Method

The check is automated and repeatable. Run it as
[the Orca check](../tools/orca-check/README.md) describes. It runs Orca with
debug logging in a private Xvfb, D-Bus and KWin session, drives Faristol with
XTest key presses against a loopback fixture, and reads Orca's speech from the
`SPEECH OUTPUT` lines of its debug log. Orca writes such a line for each
string that it sends to speech-dispatcher. Speech-dispatcher sends its audio
to a null output, so nobody listened to the audio. The log holds the text
that Orca sent to the synthesizer, not the synthesizer's audio.

Three consecutive runs gave the same verdicts.

## Results

| Criterion | Result | Evidence |
| --- | --- | --- |
| Loading, progress and error text changes are spoken once each. | Fail | Orca spoke **Working…**, **Loading note contents…** and **Some note contents could not be loaded.** zero times. Orca received AT-SPI events for all three objects, with the role status bar. |
| Moving the search selection speaks title, path and "N of M". | Pass | Down, Down and Up spoke **Gate a release, FOSS Dev › Procedures, 2 of 3**, then **Release gates, FOSS Dev, 3 of 3**, then **Gate a release, FOSS Dev › Procedures, 2 of 3**. Typing the query spoke **Gate a video, Work › Bravo › Procedures, 1 of 3**. |
| Heading navigation reaches the page and section titles. | Fail | AT-SPI showed the headings **Notebooks** and **2 notebooks**. H, H and Shift+H spoke only the key names, so Orca passed the keys to Faristol. |
| The result and method are recorded in docs/research. | Pass | This report. |

## Causes

Status and error text. Orca 46's default script speaks an object that
becomes visible only when its role is notification or tool tip
(`onShowingChanged` in `orca/scripts/default.py`). Faristol shows status text as
a status bar, and the search load message changes its role from status bar
to alert when the load fails. AT-SPI reported the error as an alert, but
Orca's events for it still named a status bar. Orca speaks an
`object:announcement` event as a message (`onAnnouncement` in the same
file). Qt Quick 6.8 and later sends that event from
`Accessible.announce(message)`, which the installed Qt 6.10.2 provides.

Heading navigation. In Orca 46, structural navigation, which includes the
H and Shift+H heading keys, works only in scripts that enable it: the web,
WebKitGTK and Evince scripts. The Qt toolkit script enables no structural
navigation types, so Orca has no heading navigation in any Qt
application. Faristol cannot change this. The first section records the
result with Orca 49.7.

Flat review read visible lines such as **Notebook path** and **Faristol
notebook library Search Joplin connection**. It does not identify headings,
so it does not replace heading navigation.

## Follow-up

- Done in JOPL-0142: announce Faristol's progress, loading and error text with
  `Accessible.announce`, then run the check again.
- Done in JOPL-0143: the owner removed heading navigation from the PRD's
  Orca row. See the first section.
