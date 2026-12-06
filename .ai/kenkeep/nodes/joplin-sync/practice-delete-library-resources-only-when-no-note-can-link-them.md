---
type: practice
title: Delete a library resource only when no note can link it
description: >-
  Each source refuses when a note or an unconfirmed create may link the resource; sync folders remove <id>.md first.
tags:
  - joplin
  - sync
  - filesystem
  - resources
  - attachments
kk_schema_version: 3
kk_id: practice-delete-library-resources-only-when-no-note-can-link-them
kk_derived_from: []
kk_relates_to:
  - practice-learn-sync-folder-note-ids-with-watchsynccreations
kk_depends_on: []
kk_confidence: medium
---
Faristol deletes a resource that it stored, such as the images of a failed Word import, only when no note links it. Each library source checks this itself:

- Joplin service (`Api::deleteUnlinkedResource` in `src/Api.cpp`): first `GET /notes/:id` for the create that Faristol could not confirm (only a 404 lets the delete go on), then `GET /resources/:id/notes`, then `DELETE /resources/:id`. `/resources/:id/notes` lists only the links that Joplin has indexed, and Joplin indexes them after the note is saved, so it is only a second guard. The unconfirmed-note check is the first guard.
- Sync folder (`SyncFolderSource::removeResource`): refuses when the unconfirmed note file `<id>.md` exists or a loaded note body contains `:/<id>`. It removes the resource item `<id>.md` before the blob `.resource/<id>`, so no client reads an item whose blob is already gone. Joplin reads the missing item file as a deleted resource on its next sync.
- Sample library: refuses when a note links the resource.

Add the same guards to any new source or delete path.

A delete that fails or never answers (for example when Faristol quits) is retried once. `src/Main.qml` puts each entry in the `PendingDeletes` settings category before the request, keyed like Resume (`resumeKey`), as `<resource>` or `<resource>:<note>` where `<note>` is the import's unconfirmed note (JOPL-0196, JOPL-0201). On the next load of that library, `Library::deletePendingResource` checks the note again (a 404 from the service, or no `<note>.md` in the sync folder) before the linked-notes check. After that one retry the entry is dropped, whether the delete succeeded or not.

<!-- kk:related:start -->
# Related

- Related: [practice-learn-sync-folder-note-ids-with-watchsynccreations](../qml-testing/practice-learn-sync-folder-note-ids-with-watchsynccreations.md)
<!-- kk:related:end -->
