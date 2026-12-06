---
type: practice
title: Write Joplin sync item files without a final newline
description: >-
  Joplin skips a sync item file that ends with a newline (Missing required
  property: type_) and never clears temp/ in a File system target.
tags:
  - joplin
  - sync
  - filesystem
kk_schema_version: 3
kk_id: practice-write-joplin-sync-item-files-without-a-final-newline
kk_derived_from: []
kk_relates_to:
  - practice-joplin-file-sync-applies-only-newer-updated-time
kk_depends_on: []
kk_confidence: high
---
Every item file that Joplin writes to a File system sync target ends with its last value, `type_: <n>`, and no newline. When a file ends with a newline, Joplin cannot read it. The sync logs `Error: On file <id>.md: Missing required property: type_` and skips the item. So when Faristol or a test fixture writes an item file, the last character must be the `type_` value.

Joplin does not clear `temp/` during a sync. It deletes only the `timeCheck` file that it wrote. A temporary file that Faristol leaves in `temp/` stays there, so Faristol must remove its own temporary files.

The evidence is in `docs/research/joplin-filesystem-sync.md` (Joplin Desktop 3.7.24).

<!-- kk:related:start -->
# Related

- Related: [practice-joplin-file-sync-applies-only-newer-updated-time](practice-joplin-file-sync-applies-only-newer-updated-time.md)
<!-- kk:related:end -->
