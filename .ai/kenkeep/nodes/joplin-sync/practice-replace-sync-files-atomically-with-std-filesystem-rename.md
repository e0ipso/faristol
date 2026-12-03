---
type: practice
title: 'Replace files atomically with std::filesystem::rename'
description: >-
  QFile::rename refuses to overwrite a file, so an atomic replace writes a temp
  file and moves it with std::filesystem::rename.
tags:
  - cpp
  - qt6
  - filesystem
  - sync
kk_schema_version: 3
kk_id: practice-replace-sync-files-atomically-with-std-filesystem-rename
kk_derived_from: []
kk_relates_to:
  - practice-joplin-file-sync-applies-only-newer-updated-time
kk_depends_on: []
kk_confidence: high
---
`QFile::rename` fails when the target file exists. It does not replace it. To replace a file atomically, write the new content to a temporary file in the same directory, then move it over the target with `std::filesystem::rename`, which replaces an existing file in one step.

`src/SyncFolderSource.cpp` writes note files in a Joplin sync folder this way. It uses the `std::error_code` overload, so a failed move does not throw, and on failure it removes its temporary file and emits `failed`.

<!-- kk:related:start -->
# Related

- Related: [practice-joplin-file-sync-applies-only-newer-updated-time](practice-joplin-file-sync-applies-only-newer-updated-time.md)
<!-- kk:related:end -->
