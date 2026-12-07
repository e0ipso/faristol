---
type: practice
title: Simulate file drops in QML tests with fixture.dragFiles
description: >-
  QML tests drop files through the C++ harness fixture.dragFiles, which sends
  real drag enter, move and drop events to the window.
tags:
  - testing
  - qml
  - drag-and-drop
  - harness
kk_schema_version: 3
kk_id: practice-simulate-file-drops-with-the-harness-dragfiles
kk_derived_from: []
kk_relates_to:
  - practice-bind-harness-objects-to-testcase-properties
kk_depends_on: []
kk_confidence: medium
---
To test a drop from another program, such as the file manager, call `fixture.dragFiles(item, x, y, urls, release)` (`tests/connectedtest.cpp`). It sends `QDragEnterEvent` and `QDragMoveEvent` to the window and, when `release` is true, the drop. A drag that is not released stays over the item until `fixture.leaveDrag`. It returns whether the item takes the drag or the drop.

For an in-app drag with MIME data, such as a note link from `NoteDragSource`, call `fixture.dragMimeData(item, x, y, data, release)` with the source's `Drag.mimeData` map. Do not use the QML `Drag` attached property for this: it does not reach a `DropArea` under QuickTest, and on the offscreen platform a `Drag.Automatic` drag starts but drops nowhere. Examples are in `tests/tst_sync_folder.qml` and `tests/tst_connected.qml`.

A released `dragFiles` or `dragMimeData` returns true only when the target takes a copy. A target that takes the drop as a move, such as a notebook tree row taking a note, makes it return false. To check such a drop, call `fixture.dropMimeData(item, x, y, data)`, which returns the action the target took (`Qt.MoveAction`, or `Qt.IgnoreAction` for a refused drop). Examples are in `tests/tst_move.qml`.

<!-- kk:related:start -->
# Related

- Related: [practice-bind-harness-objects-to-testcase-properties](practice-bind-harness-objects-to-testcase-properties.md)
<!-- kk:related:end -->
