---
id: 4
group: "move-ui"
dependencies: [3]
status: "completed"
created: 2026-12-07
skills:
  - qml-kirigami
complexity_score: 5
---
# Drop a sidebar note on a notebook tree row

## Objective
Make each `NotebookTree` row accept a note drag from the sidebar Notes list and move the note through `win.moveNote`, without breaking the editor link drop.

## Skills Required
QML drag and drop, ListView delegates.

## Acceptance Criteria
- [x] Each row delegate in `src/NotebookTree.qml` has a `DropArea` with `keys: [NoteLink.mimeType]`. The tree has a validity callback property (for example `canDropNote(noteId, notebookId)`) and a `noteMoveRequested(noteId, notebookId)` signal.
- [x] On enter, the row parses the drag with `NoteLink.parse`, asks the callback, and accepts (`Qt.MoveAction`) or refuses the drag. While a valid drag is over the row, the row shows a highlight with KDE theme colors. The highlight clears on exit, on drop, and when the delegate is reused (`reuseItems`).
- [x] On a valid drop the tree accepts the drop and emits `noteMoveRequested`; `Main.qml` connects it to `win.moveNote`.
- [x] Main's callback refuses the note's current notebook (`notes.get(id).parent_id`), unwritable destinations, and any drop while editing, pending, or when moves are unavailable.
- [x] `src/NoteDragSource.qml` supports `Qt.CopyAction | Qt.MoveAction` and keeps `Qt.CopyAction` as the proposed action. The editor drop (`src/MarkdownEditor.qml` ~560-602) still inserts a Markdown link.
- [x] `cmake --build --preset dev --parallel` succeeds, `all_qmllint` reports no new warnings, and the existing link-drag tests pass (find them with `grep -ln dragMimeData tests/*.qml` and run their suites).

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Files: `src/NotebookTree.qml`, `src/NoteDragSource.qml`, `src/Main.qml`.
- Prior art: the editor `DropArea` in `src/MarkdownEditor.qml`, `src/NoteLink.js`.

## Input Dependencies
Task 3 (`win.moveNote` and the destination writability rule).

## Output Artifacts
The tree drop target, used by task 5.

## Implementation Notes
<details>
<summary>Detailed guidance</summary>

- Read the kenkeep nodes on drag sources under the row and offscreen QML test limits.
- `NoteLink.parse` works on the drag's mime data; check how `MarkdownEditor.qml` reads it in `onEntered`/`onDropped`.
- The drag source stays enabled while editing (so the note can be dragged into the editor as a link); the tree must refuse the move in that state.
- Do not add auto-scroll or auto-expand during a drag.
</details>
