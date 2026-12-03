---
type: practice
title: 'Put a note drag source under its row, not over it'
description: >-
  A DragHandler takes every press it sees, so NoteDragSource sits under the row
  at z: -1; offscreen tests send the drop with dragMimeData.
tags:
  - qml
  - drag-and-drop
  - testing
  - offscreen
kk_schema_version: 3
kk_id: practice-put-note-drag-sources-under-the-row
kk_derived_from: []
kk_relates_to:
  - practice-simulate-file-drops-with-the-harness-dragfiles
  - map-qml-tests-run-on-the-offscreen-platform
kk_depends_on: []
kk_confidence: high
---
`src/NoteDragSource.qml` makes a note draggable into the editor as a link (`NoteLink.mimeType` and the Markdown link as plain text). Its `DragHandler` accepts each press that it sees. If the source sits over a row, it takes the presses from the row and the row cannot be clicked.

Put the source under the row content with `anchors.fill: parent; z: -1`, as the sidebar rows in `src/Main.qml` and the link picker in `src/MarkdownFormatBar.qml` do. The row gets the press first, and the drag takes over only past the platform drag distance, so a short click stays a click of the row. Under a disabled row (for example a sidebar row while a draft is open) the drag still works.

On the offscreen test platform a `Drag.Automatic` drag starts (`dragging` becomes true) but drops nowhere. To test the drop, send the source's data with `fixture.dragMimeData(item, x, y, source.mimeData, release)` (`tests/connectedtest.cpp`), as `test_dragNoteFromSidebarLinksIt` in `tests/tst_connected.qml` does.

<!-- kk:related:start -->
# Related

- Related: [practice-simulate-file-drops-with-the-harness-dragfiles](../qml-testing/practice-simulate-file-drops-with-the-harness-dragfiles.md)
- Related: [map-qml-tests-run-on-the-offscreen-platform](../qml-testing/map-qml-tests-run-on-the-offscreen-platform.md)
<!-- kk:related:end -->
