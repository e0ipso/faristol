---
id: 3
group: "qml-trash-ui"
dependencies: [1, 2]
status: "completed"
created: 2026-12-07
skills:
  - qml
complexity_score: 6
complexity_notes: "One file (Main.qml) but several cooperating parts: dialog, Undo message, errors, retry, persistence. Depends on task 2 only because both tasks share the build directory; the wrapper is proven before QML relies on it."
---
# QML trash flow: trashNote, trashNotebook, dialog, Undo, errors, recovery

## Objective
Add `win.trashNote(note)` and `win.trashNotebook(book)` to `src/Main.qml`, with the notebook confirmation dialog, the Undo notification, error messages, announcements, same-key retry and persisted pending trash keys.

## Skills Required
QML with Qt Quick Controls and Kirigami.

## Acceptance Criteria
- [x] `win.canTrash` (property): `!inScratchpad && library.canTrash` (via `win.viewLibrary`/`library` as appropriate). Trash functions do nothing when false or while `pending`.
- [x] `trashNote(note)`: when `editing && draftChanged` for that note, opens the existing `discard` dialog with a new follow-up flag (next to `quitting`/`disconnecting`, e.g. `trashingNote`), and trashes only after Discard; when editing without changes, discards the draft first. Then calls `library.moveToTrash(false, id, uuid)` with no dialog.
- [x] `trashNotebook(book)`: opens a new `C.Dialog` (`objectName: "trashNotebookDialog"`) titled `Move “%1” to Trash?`. It calls `library.inspectTrash(true, id)` and shows a `C.BusyIndicator` until `trashInspected` for that request ID arrives. Body: `Its %1 notebooks and %2 notes move to the Trash with it. You can restore them from Joplin's Trash.` (use `%n` plural forms properly; omit the count sentence when both counts are 0). Buttons: **Move to Trash** (`objectName: "trashNotebookConfirm"`, `icon.name: win.themedIcon("user-trash")`, destructive role, disabled while inspecting or when `blockedReason` is set) and **Cancel** (`objectName: "trashNotebookCancel"`), Cancel is focused by default and Escape closes. When `blockedReason` is not empty, show it inline (K.InlineMessage warning).
- [x] An Undo `K.InlineMessage` (`objectName: "trashUndo"`) shows `Moved “%1” to Trash` with a `K.Action` **Undo** (`objectName` on the action or its button: `"trashUndoAction"`). It stays until the user dismisses it, another trash replaces it, or a long timeout (at least 10 s; use a multiple of `K.Units.humanMoment`) — and the timer pauses while the message has focus or hover. One frame after it shows, focus moves to the Undo button (use `frameSwapped`, like `focusFileProblem()` in `src/ImportWizard.qml`). Undo calls `library.restoreFromTrash(kind, id, etag, uuid)` for that action only.
- [x] Results are announced through `Announcer.qml` (not `Accessible.announce`): e.g. `Moved “Foo” to Trash` for a note and `Moved “Foo” and %n items to Trash` for a notebook; Undo success announces `Restored “Foo”`.
- [x] Failures (trash or Undo) show a `K.InlineMessage` error (`objectName: "trashError"`, `type: K.MessageType.Error`) with the reason from `trashFinished`. A result with `unconfirmed: true` retries once more with the same key automatically before showing the error.
- [x] Pending desktop trash requests are persisted per library in a new `Settings { category: "PendingTrash" }` keyed like `pendingDeletePrefs` (resume key), storing kind, id, retry key, and restore/etag. An entry is added before the call and removed on any definite result. When a library becomes ready with entries, each is retried with its stored key and its outcome is shown in the error or Undo message.
- [x] Every new dialog is added to the shortcut `enabled:` disable lists (search, parent, new, configure, sidebar, edit, Escape, etc.) the same way as `deleteScratch`.
- [x] `cmake --build --preset dev --target all_qmllint` reports no new warnings for Main.qml, and `ctest --preset dev -R "sync-folder|read-only|scratchpad|announcements" --output-on-failure` still passes.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- File: `src/Main.qml` (and `src/Announcer.qml` only if needed).
- Connect to `library.trashFinished` / `library.trashInspected` with `Connections`. Generate retry keys with the same UUID approach the notebook create dialog uses (search `createChildNotebook` in Main.qml).
- Colours, icons and sizes from the KDE theme only; destructive styling must not rely on red alone (icon + explicit wording).

## Input Dependencies
Task 1 API. Task 2 proves the backend.

## Output Artifacts
`win.trashNote`, `win.trashNotebook`, `win.canTrash`, the dialog, the Undo/error messages, and a hook (for example `win.trashCompleted(result)` or a signal) that task 4 uses for navigation.

## Implementation Notes
<details>
<summary>Detailed guidance</summary>

- Build/test natively with the orchestrator's env file: `source <env.sh>; cmake --build --preset dev --parallel 12 && ctest --preset dev -R <regex> --output-on-failure`.
- Read `.ai/kenkeep/nodes/accessibility/index.md` and `.ai/kenkeep/nodes/qml-ui/index.md` (and relevant leaves) before writing the dialog and announcements.
- Follow the existing `notebookCreate` dialog (search `objectName:"notebookCreate"` in Main.qml) for retry keys, busy state and result handling, and the `deleteScratch`/`discard` dialogs for structure.
- The window is a plain `C.ApplicationWindow`, so `showPassiveNotification` is unavailable; place the Undo `K.InlineMessage` near the existing `confirmation` message or the `problemBanner` Alert.
- Keep one `trashOperation` record in QML: `{kind, id, title, retryKey, restore, etag, count}` so Undo and retry use the same values.
- Call `win.trashNotebook` for the right-clicked book object; it needs `id` and `title` (use `win.label(book)` for display).
- Leave navigation (what opens after a trash) to task 4, but call a single function (e.g. `afterTrash(operation)`) at the right moment so task 4 can fill it in. Record the target before the call.
</details>
