---
type: map
title: NoteSections is the one render path for note bodies
description: >-
  The reader and the search preview both draw note bodies with
  NoteSections/NoteSection in src/Main.qml; extend those, not a copy.
tags:
  - qml
  - reader
  - search
  - rendering
kk_schema_version: 3
kk_id: map-notesections-are-the-single-note-body-render-path
kk_derived_from: []
kk_relates_to:
  - practice-qml-javascript-engine-limits
kk_depends_on: []
kk_confidence: high
---
`src/Main.qml` declares two inline components. `NoteSections` takes a `note` and splits its body with `MarkdownSections.sections()` (from `src/MarkdownSections.js`). It draws one `NoteSection` for each prose, HTML or fenced code section. The reader, the search preview and the import wizard preview (Main.qml passes one to `src/ImportWizard.qml` as `previewComponent`) use `NoteSections`; their differences are properties: `keyboardLinks`, `copyable`, `bodyName` and `highlighter`.

When note bodies must show something new, such as tags, images or attachments, add it to `MarkdownSections.js` and `NoteSection`. Then the reader and the search preview stay the same. Do not add a second body renderer for one view.

<!-- kk:related:start -->
# Related

- Related: [practice-qml-javascript-engine-limits](../qml-ui/practice-qml-javascript-engine-limits.md)
<!-- kk:related:end -->
