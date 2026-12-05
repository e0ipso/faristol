---
type: practice
title: Run Orca checks with a null audio sink and a forced stop
description: >-
  Headless Orca checks need speech-dispatcher on libao's null driver, SIGKILL
  after SIGTERM, and speech assigned to phases by timestamp.
tags:
  - accessibility
  - orca
  - testing
  - headless
kk_schema_version: 3
kk_id: practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop
kk_derived_from: []
kk_relates_to: []
kk_depends_on: []
kk_confidence: medium
---
`docs/tools/orca-check/check.sh` runs Orca against Faristol in a private X session. Copy its approach when you write another screen-reader check:

- speech-dispatcher hangs when there is no audio sink. Use a private copy of `speechd.conf` with `AudioOutputMethod "libao"` and a `.libao` that has `default_driver=null`. This keeps the check silent and does not change the system's audio configuration.
- Orca 46 can hang on SIGTERM while it removes its key grabs. Send SIGTERM, wait a short time, then send SIGKILL. Stop only the speech-dispatcher that uses the private runtime socket.
- Orca's debug log is block-buffered by default. For live search-selection checks, `check.sh` sets `line_buffering=True` on Orca's debug file in the private profile. The `speech.py drive-selection` driver waits for the expected `SPEECH OUTPUT` line before sending the next key so Orca has time to announce each move, including the middle one.
- Record each phase's start time in `phases.tsv`. After the session ends, `speech.py` uses speech timestamps to check the exact selection sequence within its phase and to check status messages against their own phase windows.
- For the transient `Opening note…` status bar, `check.sh` uses `atspi.py wait-status-after-key` to subscribe to Faristol's AT-SPI showing events before sending Return. It records the matching event in `opening-event.tsv`. The speech check separately requires Orca to speak the final HTTP 500 alert once in that phase.
- Orca can speak a status message after the next phase starts. `speech.py` counts status text up to `LATE_SPEECH_SECONDS` (5 s) after its phase ends, and `check.sh` holds the session that long after the `end` mark. Run the check on an idle machine: high system load can still push speech out of its phase window.
- Orca 49 and later find headings (H, Shift+H) only through the AT-SPI Collection interface, which Qt provides from 6.11. With Qt 6.10 Orca says "No more headings." in Faristol; this is not a Faristol defect. Details are in `docs/research/orca-screen-reader-check.md`.
