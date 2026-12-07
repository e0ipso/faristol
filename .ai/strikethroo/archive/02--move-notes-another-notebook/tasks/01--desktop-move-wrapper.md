---
id: 1
group: "desktop-move-backend"
dependencies: []
status: "completed"
created: 2026-12-07
skills:
  - qt-cpp
complexity_score: 5
complexity_notes: "One asynchronous wrapper over the existing journaled patch pipeline, modeled closely on LibraryDesktopTrash.cpp."
---
# Desktop move wrapper on Library

## Objective
Expose a note move to QML through `Library`: `Q_INVOKABLE QString moveNote(noteId, notebookId, retryKey)` and a queued `noteMoveFinished(requestId, entry)` signal. Send the move through the existing journaled `LibraryOperations::patchFromApi` with the desktop client ID. Write no second write path.

## Skills Required
Qt 6 C++ (QObject, Q_INVOKABLE, signals, asynchronous callbacks on the owner thread).

## Acceptance Criteria
- [x] `Library` has `Q_INVOKABLE QString moveNote(const QString &noteId, const QString &notebookId, const QString &retryKey)` in a new `src/LibraryDesktopMove.cpp`, registered in the `faristol-desktop-library` target. It returns the request ID (the retry key, or a new UUID hex when the key is empty).
- [x] The move uses the `canTrash()` rule (writable sync folder or the Joplin service). Either reuse `canTrash()` directly in QML or add a `canMove` property with the same rule and notify signal; do not duplicate the logic.
- [x] Early refusals (no move possible, invalid IDs, destination equal to the note's current `parent_id` from the notes model) emit `noteMoveFinished` with the mapped reason and do not touch the journal.
- [x] The method reads the note with `activeSource()->readNoteForWrite`, takes `LibrarySource::noteETag(result.note)` (or `result.etag` when set) as `ifMatch`, and calls `patchFromApi(libraryId, desktopClient, key, {false, noteId, {{"parent_id", notebookId}}, etag, authorize}, verifyParents, {}, done)`.
- [x] The authorize lambda returns `LibraryChanged` when the library changed, `ReadOnly` when `syncFolderReadOnly()`, the `pendingTrash(noteId, TrashIntersection::Note)` result and the `pendingTrash(notebookId, TrashIntersection::Notebook)` result when not `Confirmed`, else `Confirmed`.
- [x] The `VerifyNoteParents` lambda builds the expected `{id, parent}` path for each requested notebook ID from `notebooks()` (as `FaristolApiAccess::verifyPaths` does, without a grant), calls `activeSource()->verifyApiNotebookPath`, and reports `Confirmed` or `ItemNotFound`. Empty IDs (root) are skipped.
- [x] `noteMoveFinished(QString requestId, QVariantMap entry)` fires exactly once per call, through a queued invocation, even when `patchFromApi` answers synchronously. `entry` has `ok`, `id`, `title`, `notebookId`, `status` (enum key name), `reason` (translated, empty on success) and `unconfirmed` (`WriteUnconfirmed`).
- [x] A static `moveReason(Status)` maps every `WriteStatus` to translated text; destination refusals (`ItemNotFound` on a notebook path, `InvalidParent`, `PermissionDenied`, `ReadOnly`) say the note cannot move to that notebook.
- [x] A retry with the same key after `WriteUnconfirmed` reuses the first etag for that request ID (keep it per request, as `trashRevisions` does), so the journal does not answer `IdempotencyKeyReused`.
- [x] `cmake --build --preset dev --parallel` succeeds and `clang-format --dry-run --Werror src/Library.h src/LibraryDesktopMove.cpp` prints nothing.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Files: `src/Library.h`, new `src/LibraryDesktopMove.cpp`, `src/CMakeLists.txt`.
- Prior art: `src/LibraryDesktopTrash.cpp` (`moveToTrash`, `finishTrash`, `trashReason`, `stillCurrent`, `desktopClient`, `retryable`), `FaristolApiAccess::patchNote` and `verifyPaths` (`src/FaristolApiAccess.cpp` ~140 and ~612), `LibraryOperations::ApiPatch` (`src/LibraryCreates.cpp` ~400-725).

## Input Dependencies
None.

## Output Artifacts
`Library::moveNote` and `noteMoveFinished`, used by tasks 2, 3 and 4.

## Implementation Notes
<details>
<summary>Detailed guidance</summary>

- Build with the environment file the orchestrator gives you: `source <env.sh>; cmake --preset dev $FARISTOL_CMAKE_ARGS && cmake --build --preset dev --parallel 6`.
- `patchFromApi` calls `done` synchronously for early failures (`BackendUnavailable`, journal admission). Always emit the signal through `QMetaObject::invokeMethod(..., Qt::QueuedConnection)`, as `finishTrash` does.
- `ApiPatch::checkParents` calls `verifyParents` unconditionally, so pass a non-empty callable. It passes the source parent, the destination, and possibly the original parent from the journal.
- `ApiPatch::finish` already calls `reconcileSavedNote(note, true)`, which updates `LibraryModel` and emits `apiNoteChanged`. Do not update models in the wrapper.
- `SnapshotNotePath` can be empty: `finish` checks it before use.
- `LibrarySource::verifyApiNotebookPath(NotebookPath, StillCurrent, PathVerified)` — read `src/LibrarySource.h` ~137 for the types.
- Keep the title from the read (`item.note["title"]`) for the entry, so the UI can announce "Moved “title” to …".
- Put the anonymous-namespace helpers (`desktopClient`, `newRequestId`, `retryable`) where both files can use them without duplication, or keep small file-local copies only if moving them would touch unrelated code. Prefer one shared place (for example a small internal header) if you need them in both files.
- Do not change `LibraryOperations` behaviour.
</details>
