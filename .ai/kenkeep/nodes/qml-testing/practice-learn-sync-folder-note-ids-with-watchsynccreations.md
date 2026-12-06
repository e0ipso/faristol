---
type: practice
title: Learn random sync-folder note IDs with fixture.watchSyncCreations
description: >-
  Tests learn random sync-folder note IDs with the inotify helpers watchSyncCreations/syncCreations.
tags:
  - testing
  - qml
  - harness
  - sync
  - linux
kk_schema_version: 3
kk_id: practice-learn-sync-folder-note-ids-with-watchsynccreations
kk_derived_from: []
kk_relates_to: []
kk_depends_on: []
kk_confidence: high
---
A sync-folder save chooses a random 32-hex note ID and writes the note through a temporary file `<id>.md.faristol-tmp-*` in `temp/`. A failed save removes the temporary file, so a test cannot find the ID afterwards by listing the folder.

`tests/connectedtest.cpp` gives the harness fixture two Linux inotify helpers. `fixture.watchSyncCreations(folder, name)` starts recording the names of files created in the subfolder `name` of `folder`, and `fixture.syncCreations()` returns those names in order and stops the watch. The helper stops the test (`qFatal`) unless `folder` is one of the fixture's disposable `sync-*` folders. `tests/tst_import.qml` uses them with `"temp"` to learn the ID of a note whose write failed.
