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
`docs/tools/orca-check/check.sh` runs Orca against Folio in a private X session. Copy its approach when you write another screen-reader check:

- speech-dispatcher hangs when there is no audio sink. Use a private copy of `speechd.conf` with `AudioOutputMethod "libao"` and a `.libao` that has `default_driver=null`. This keeps the check silent and does not change the system's audio configuration.
- Orca 46 can hang on SIGTERM while it removes its key grabs. Send SIGTERM, wait a short time, then send SIGKILL. Stop only the speech-dispatcher that uses the private runtime socket.
- Orca's debug log is block-buffered. Do not read the log between phases to find what a phase spoke. Record the start time of each phase (`phases.tsv`) and assign each `SPEECH OUTPUT` line to a phase by its timestamp after the session ends, as `speech.py` does.
- Orca can speak a status message after the next phase starts. `speech.py` counts status text up to `LATE_SPEECH_SECONDS` (5 s) after its phase ends, and `check.sh` holds the session that long after the `end` mark. Run the check on an idle machine: high system load can still push speech out of its phase window.
- Orca 49 and later find headings (H, Shift+H) only through the AT-SPI Collection interface, which Qt provides from 6.11. With Qt 6.10 Orca says "No more headings." in Folio; this is not a Folio defect. Details are in `docs/research/orca-screen-reader-check.md`.
