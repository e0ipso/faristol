---
id: 3
group: "move-ui"
dependencies: [1]
status: "completed"
created: 2026-12-07
skills:
  - qml-kirigami
complexity_score: 6
complexity_notes: "One QML skill, but it touches the picker, a new dialog, two menus and the shared flow in Main.qml. Kept together because the menus and the dialog share one flow and one disabled reason."
---
# Move dialog, Move… menu items and the shared move flow

## Objective
Add the shared `win.moveNote(note, notebookId)` flow, a Move dialog that reuses `NotebookScopePicker`, and a **Move…** item directly before every note **Move to Trash** item.

## Skills Required
QML, Qt Quick Controls and Kirigami.

## Acceptance Criteria
- [x] `src/NotebookScopePicker.qml` has an accessible-name property (default `qsTr("Notebook scope")`) and a property that turns off the subtree "covered" highlight (default on). `ApiServerPage.qml` behaviour does not change.
- [x] `src/Main.qml` has `function moveNote(note, notebookId)`: it refuses while editing or pending, sets a pending state, calls `library.moveNote` with a retry key, and handles `noteMoveFinished` in a `Connections`: on `ok`, announce through `Announcer`; on `unconfirmed`, retry once with the same key; on failure, show the translated reason in an inline message (reuse the trash error message or add a sibling) and announce it. The note stays where it is on failure.
- [x] A `C.Dialog` (modeled on `trashNotebookDialog`) holds the picker with `allowAll: false`, rows built from `win.notebookTree(true)` mapped to `{value, text, depth, parent, path}`, preselects the note's `parent_id` with `reset()`, and enables OK only when the choice differs from the current notebook and is writable (not shared, not encrypted, not trashed). OK calls `win.moveNote`; Cancel changes nothing. The dialog is in the shortcut and Escape disable lists (~2615-2656).
- [x] A **Move…** `ReasonMenuItem` sits directly before **Move to Trash** in `noteMenu` (sidebar, shelf, reader) and in `toolbarMenu`, with the trash item's visibility rule, a theme icon through `win.themedIcon`, and a disabled reason that mirrors `noteTrashReason` (conflict copies, non-editable notes, pending, editing). `noteMenu.show()` opens when either item exists.
- [x] After a confirmed move of the open note, the note stays open in its destination notebook with no save conflict, and focus returns to a sensible row when the focused sidebar row leaves the list (the `focusAfterTrash` pattern).
- [x] `cmake --build --preset dev --parallel` succeeds, the `all_qmllint` target reports no new warnings, and `ctest --preset dev -R 'trash|read-only'` still passes.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Files: `src/Main.qml`, `src/NotebookScopePicker.qml`.
- Prior art: `trashNote`, `trashError`/`showTrashProblem`, `focusAfterTrash`, `noteTrashReason`, `trashNotebookDialog`, `noteMenu` (~5285-5320), `toolbarMenu` (~3587-3618), `onApiNoteChanged` (~2568); `ApiServerPage.qml` for picker use.
- KDE theme colors, icons and sizing only.

## Input Dependencies
Task 1 (`Library::moveNote`, `noteMoveFinished`, the move-allowed rule).

## Output Artifacts
`win.moveNote`, the Move dialog and the menu items, used by tasks 4 and 5.

## Implementation Notes
<details>
<summary>Detailed guidance</summary>

- Line numbers in the plan are approximate; search for the names.
- Read the kenkeep nodes on `C.Dialog` over Kirigami dialogs, Announcer, and QML JS engine limits before writing the dialog.
- Writability of a destination: use the notebook row fields the trash code and `NotebookTree` already use (shared, encrypted, trashed). Search `Main.qml` for how the trash flow decides that a notebook is writable and reuse it.
- `onApiNoteChanged` sets `saveConflicted` only when a draft is open; `moveNote` refuses while editing, so check that no other path sets it for the open note.
- Keep strings translatable with `qsTr`.
- Do not add a keyboard shortcut for Move….
</details>
