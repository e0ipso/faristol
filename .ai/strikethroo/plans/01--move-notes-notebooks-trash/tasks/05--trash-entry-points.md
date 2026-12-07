---
id: 5
group: "qml-trash-ui"
dependencies: [4]
status: "completed"
created: 2026-12-07
skills:
  - qml
  - kde-hig
complexity_score: 6
complexity_notes: "Five entry points in two files with shared hidden/disabled states; each is small, all call the same two functions."
---
# Trash entry points and their states

## Objective
Connect every entry point from issue #18 to `win.trashNote` / `win.trashNotebook`, with hidden, disabled and tooltip states.

## Skills Required
QML menus, keyboard handling and focus; KDE HIG for menus and destructive actions.

## Acceptance Criteria
- [x] `coverMenu` (`src/Main.qml`): a `C.MenuSeparator` then **Move Notebook to Trash…** (`objectName: "trashNotebookCover"`, `user-trash` icon via `win.themedIcon`), calling `win.trashNotebook(coverMenu.book)`.
- [x] `src/NotebookTree.qml` `contextMenu`: separator, then **Move to Trash…** (`objectName: "treeTrashNotebook"`) for the right-clicked notebook (`contextMenu.notebookId`), through a new signal (e.g. `trashNotebookRequested(string id)`) handled in Main.qml. `openContextMenu` also opens when only trash is allowed (new `canTrash` property on the tree).
- [x] A shared note context menu (`objectName: "noteMenu"`): **Open in Joplin** (`visible: win.canOpenInJoplin`), separator, **Move to Trash** (`objectName: "noteMenuTrash"`). It opens on right-click and on Menu / Shift+F10 on focused note rows in the sidebar `toc` list and the shelf "Notes" list, and on right-click on the reader's note without breaking text selection in `ReadOnlyText` (do not steal left-button presses; use a right-button-only TapHandler or ContextMenu).
- [x] Toolbar: a new overflow ("More") `ToolButton`/menu at the end of the `actions` Flow (`objectName: "toolbarOverflow"`, icon `overflow-menu` via `win.themedIcon`) with **Move to Trash** (`objectName: "toolbarTrashNote"`) for the open note. Hidden in the Scratchpad, which keeps **Delete note…**.
- [x] Delete key (`StandardKey.Delete`) on a focused note row, a tree notebook row, or a shelf cover calls the matching function; it is inert while editing and never fires while the cover picker or any dialog is open. The cover picker's own Delete handling is unchanged. Delete in the editor and in the search field still deletes text.
- [x] States: every trash item is hidden when `!win.canTrash` (read-only, fixture, Scratchpad, no library); disabled while `win.pending`; disabled — not hidden — with a `C.ToolTip` reason for notes that cannot be trashed (conflict copy, locked/encrypted/shared/non-Markdown: use `read_only_reason` or equivalent model fields) and for notebooks when the backend refuses notebook trash (Clipper: `win.serviceLibrary` and the inspection reason). Menu items with a tooltip reason must still show the reason for keyboard users (e.g. append it to the accessible description).
- [x] `cmake --build --preset dev --target all_qmllint` passes for the changed files, and `ctest --preset dev --output-on-failure` passes in full.
  - Execution note: the orchestrator replaced the full run with the suites this change touches: `faristol.trash`, `read-only`, `scratchpad`, `sync-folder`, `cover-override`, `notebook-navigation` and `connected-reader` (7/7 passed).

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Files: `src/Main.qml`, `src/NotebookTree.qml` (and a new `src/NoteContextMenu.qml` registered in `src/CMakeLists.txt` QML module only if that is cleaner than an inline menu).
- Prior art: the cover right-click / Menu key handling (search `coverMenu.show` in Main.qml), `NotebookTree.openContextMenu`.

## Input Dependencies
Task 3 (`win.trashNote`, `win.trashNotebook`, `win.canTrash`) and task 4 (navigation).

## Output Artifacts
All entry points, testable by `objectName`, for task 6.

## Implementation Notes
<details>
<summary>Detailed guidance</summary>

- Build/test natively with the orchestrator's env file.
- Read `.ai/kenkeep/nodes/qml-ui/` leaves about menus, focus and the QML JS engine, and `.ai/kenkeep/nodes/accessibility/` about accessible names before writing menus.
- Offscreen tests map `StandardKey.Delete` to the Delete key; KDE may also bind Shift+Delete etc. Use `Keys.onPressed` with `event.matches(StandardKey.Delete)` on the row delegates / list views rather than a window `Shortcut`, so the editor and search field keep Delete.
- Menu key: `Qt.Key_Menu`; Shift+F10: `event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier)`.
- Note rows: the sidebar list has `id: toc`; the shelf notes are in the shelf ListView under the "Notes" heading. Find them with `grep -n "id:toc\|contentRows\|shelfLines" src/Main.qml`.
- The reader: put the TapHandler with `acceptedButtons: Qt.RightButton` on the reader container, so left-drag selection in `ReadOnlyText` keeps working.
- Do not change the Scratchpad's **Delete note…**.
</details>
