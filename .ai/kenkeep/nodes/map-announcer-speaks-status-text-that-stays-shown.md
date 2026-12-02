---
type: map
title: Announcer speaks status text that stays shown past one event-loop turn
description: >-
  src/Announcer.qml announces a target's accessible name through Qt.callLater;
  text shown and cleared in one turn is never spoken.
tags:
  - accessibility
  - orca
  - qml
kk_schema_version: 3
kk_id: map-announcer-speaks-status-text-that-stays-shown
kk_derived_from: []
kk_relates_to:
  - practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop
kk_depends_on: []
kk_confidence: high
---
Orca does not speak status bar or alert objects when they appear. `src/Announcer.qml` speaks the accessible name of its `target` once when the target shows and once each time the name changes while it is shown. Alerts are assertive; other roles are polite. Add an `Announcer` for new progress, loading or error text.

The Announcer waits with `Qt.callLater` so that the name and the role settle first. Thus a status that shows and clears in the same event-loop turn gives no announcement. A test that must hear a status has to keep it shown until the event loop runs.

<!-- kk:related:start -->
# Related

- Related: [practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop](practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop.md)
<!-- kk:related:end -->
