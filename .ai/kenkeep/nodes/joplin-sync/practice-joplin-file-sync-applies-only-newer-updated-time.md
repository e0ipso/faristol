---
type: practice
title: Joplin file sync applies a file only when its updated_time is newer
description: >-
  A write to a File system sync target must advance updated_time inside the file
  and the mtime; an mtime-only change is ignored.
tags:
  - joplin
  - sync
  - filesystem
kk_schema_version: 3
kk_id: practice-joplin-file-sync-applies-only-newer-updated-time
kk_derived_from: []
kk_relates_to: []
kk_depends_on: []
kk_confidence: high
---
The Joplin File system sync target always uses the enhanced basic delta. Joplin skips a file whose mtime equals the value it recorded at the last sync. For any other mtime, it applies the file's content only when the `updated_time` property inside the file is greater than the local item's `updated_time`.

So every Faristol write to a sync folder advances `updated_time` and `user_updated_time` in the file and also changes the file mtime. A write that changes only the mtime, or only the content without a newer `updated_time`, does not reach Joplin.

The full format and delta rules are in `docs/research/joplin-filesystem-sync.md`.
