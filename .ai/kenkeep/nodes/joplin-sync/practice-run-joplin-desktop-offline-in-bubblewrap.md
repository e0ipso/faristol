---
type: practice
title: Run Joplin Desktop offline in Bubblewrap for sync round-trip checks
description: >-
  Run Joplin in a no-root Bubblewrap network namespace, start syncs via the
  DevTools protocol, and expect a sync ~15 s after an edit.
tags:
  - joplin
  - sync
  - testing
  - sandbox
kk_schema_version: 3
kk_id: practice-run-joplin-desktop-offline-in-bubblewrap
kk_derived_from: []
kk_relates_to:
  - practice-joplin-file-sync-applies-only-newer-updated-time
  - practice-write-joplin-sync-item-files-without-a-final-newline
kk_depends_on: []
kk_confidence: high
---
Checks against the real Joplin Desktop run it, and Faristol, in one Bubblewrap sandbox with private network, PID, IPC and UTS namespaces and a private `/tmp`; no root is needed. Only `lo` exists inside. The sandbox has its own Xvfb display, KWin, D-Bus session, AT-SPI bus, `HOME` and XDG directories. Joplin gets a new `--profile` whose `settings.json` sets `sync.target` 2 (File system), `sync.2.path`, `sync.interval` 0, the Web Clipper on and a random API token.

Create fixtures with the Data API. Start a sync by clicking **Synchronize** through the DevTools protocol; JavaScript cannot call a sync because Joplin's modules are bundled.

Joplin still syncs about 15 seconds after a local change when `sync.interval` is 0 ("Preparing scheduled sync" in its log). Wait past that, or count on it. Records: `docs/research/joplin-sync-folder-round-trip.md` and `docs/research/joplin-filesystem-sync.md`.

<!-- kk:related:start -->
# Related

- Related: [practice-joplin-file-sync-applies-only-newer-updated-time](practice-joplin-file-sync-applies-only-newer-updated-time.md)
- Related: [practice-write-joplin-sync-item-files-without-a-final-newline](practice-write-joplin-sync-item-files-without-a-final-newline.md)
<!-- kk:related:end -->
