---
type: map
title: Announcer speaks status text that stays shown past one event-loop turn
description: >-
  src/Announcer.qml speaks a target's name via the shared AnnouncementQueue;
  same-turn messages join, and text cleared in one turn is never spoken.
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

All Announcers send through one queue, `src/AnnouncementQueue.js` (JOPL-0200). Orca 49 and later ignore an announcement that comes less than 0.1 s after the previous one from the same application, and a busy Orca can handle two announcements sent apart almost at once, so spacing alone loses messages. The queue speaks all messages that wait together (such as those of one event-loop turn) as one announcement, assertive if one of them is an alert, and keeps announcements at least `gap` (250 ms) apart. Route new spoken messages through an `Announcer`, never through a direct `Accessible.announce` call.

<!-- kk:related:start -->
# Related

- Related: [practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop](practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop.md)
<!-- kk:related:end -->
