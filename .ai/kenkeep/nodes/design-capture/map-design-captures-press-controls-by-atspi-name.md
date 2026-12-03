---
type: map
title: Design captures press controls by AT-SPI accessible name
description: >-
  capture.sh opens dialogs and reads fields with docs/tools/orca-check/atspi.py
  by accessible name, not by screen coordinates.
tags:
  - design-capture
  - accessibility
  - atspi
kk_schema_version: 3
kk_id: map-design-captures-press-controls-by-atspi-name
kk_derived_from: []
kk_relates_to:
  - practice-design-captures-write-qt6-font-strings
  - practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop
kk_depends_on: []
kk_confidence: high
---
`docs/tools/design-capture/capture.sh` uses the Orca check's helper `docs/tools/orca-check/atspi.py` to find controls by their accessible name. Commands include `wait-app`, `wait-name`, `wait-gone`, `value` and `press`. For example, the capture presses `Connect Joplin` and reads the `Local port` field.

Do not click toolbar actions at fixed screen positions or read values with OCR on a fixed crop. A new toolbar action moves the others, and a click at a fixed position then opens the wrong dialog. Give new controls a stable accessible name and drive them through `atspi.py`. Stop the capture with a clear message when the expected dialog does not appear.

<!-- kk:related:start -->
# Related

- Related: [practice-design-captures-write-qt6-font-strings](practice-design-captures-write-qt6-font-strings.md)
- Related: [practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop](../accessibility/practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop.md)
<!-- kk:related:end -->
