---
id: 1
group: "desktop-trash-backend"
dependencies: []
status: "completed"
created: 2026-12-07
skills:
  - qt-cpp
complexity_score: 6
complexity_notes: "Two asynchronous flows (trash/restore and inspection) over an existing pipeline; one skill, one class, but many WriteStatus cases."
---
# Desktop trash wrapper on Library

## Objective
Expose the existing `LibraryOperations::changeTrashFromApi` pipeline to QML through `Library`, with Q_INVOKABLE trash, restore and subtree inspection methods, a "supports trash" property and result signals. Write no second trash implementation.

## Skills Required
Qt 6 C++ (QObject, Q_INVOKABLE, Q_PROPERTY, signals, asynchronous callbacks on the owner thread).

## Acceptance Criteria
- [x] `Library` has `Q_INVOKABLE QString moveToTrash(bool notebook, const QString &id, const QString &retryKey)` and `Q_INVOKABLE QString restoreFromTrash(bool notebook, const QString &id, const QString &etag, const QString &retryKey)`. Each returns the request ID (the retry key, or a new UUID hex when the key is empty) and calls `changeTrashFromApi` with the desktop client ID `00000000000000000000000000000000`.
- [x] Trash reads the item with `activeSource()->readTrashItem` first and passes `LibrarySource::noteETag`-based etag of that row (`WriteResult::etag`, or `noteETag(result.note)` when empty) as `ifMatch`. Restore passes `parent = std::nullopt` and the etag from the trash result.
- [x] The authorize lambda returns `TrashAccess{status, root = "", writable}` where status is `Confirmed` only while `libraryId == mutationLibraryId()` and `!syncFolderReadOnly()`, else `LibraryChanged`/`ReadOnly`.
- [x] Signal `trashFinished(QString requestId, QVariantMap result)` fires exactly once per call. `result` has `ok`, `restore`, `notebook`, `id`, `etag` (hex/latin1 string usable for Undo), `title`, `changedCount` (if available), `reason` (translated, empty on success) and `unconfirmed` (true for `WriteUnconfirmed`).
- [x] Every `LibrarySource::WriteStatus` value maps to translated text in one static helper (`tr()`), with specific messages for `RestoreParentUnavailable`, `StaleRevision`, `PermissionDenied`, `ReadOnly`, `OperationInProgress`, `RecoveryRequired`, `ItemNotFound`, `LibraryChanged`, `BackendUnavailable`, `WriteUnconfirmed`.
- [x] `Q_INVOKABLE QString inspectTrash(bool notebook, const QString &id)` returns a request ID and later emits `trashInspected(QString requestId, QVariantMap result)` with `notebooks` (descendant notebooks, root excluded), `notes`, and `blockedReason` (translated, empty when trash is allowed). A notebook on a backend whose `readTrashTree` result has `completeTrashInventory == false` (Clipper) gets the contract refusal reason. It uses `readTrashTree`, `FaristolTrashTree::liveSubtree` and `FaristolTrashTree::writable`.
- [x] `Q_PROPERTY(bool canTrash READ canTrash NOTIFY ...)`: true only when the active source `supportsApiWrites()` and the library is not read-only (false for fixture, Scratchpad, read-only sync folder, none). It notifies when the source or read-only state changes.
- [x] `cmake --build --preset dev --parallel` succeeds and `clang-format --dry-run --Werror src/Library.cpp src/Library.h` (plus any new file) prints nothing.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Files: `src/Library.h`, `src/Library.cpp` (or a new `src/LibraryDesktopTrash.cpp` added to the `faristol-desktop-library` target in `src/CMakeLists.txt`, following `LibraryCreates.cpp`).
- Prior art: `Library::createChildNotebook` (`src/Library.cpp`), `FaristolApiAccess::changeTrash` / `trashList` (`src/FaristolApiAccess.cpp`), the `tr()` messages in `src/LibraryCreates.cpp`.
- Contract: `docs/api/joplin-trash-restore.md`, `docs/api/README.md` §"Trash and restore".

## Input Dependencies
None.

## Output Artifacts
The QML-facing API above, used by tasks 2, 3, 4 and 5.

## Implementation Notes
<details>
<summary>Detailed guidance</summary>

- Build natively with the environment file the orchestrator gives you (it sets `FARISTOL_CMAKE_ARGS` and `LD_LIBRARY_PATH`): `source <env.sh>; cmake --preset dev $FARISTOL_CMAKE_ARGS && cmake --build --preset dev --parallel 12`.
- `changeTrashFromApi(libraryId, clientId, key, TrashRequest{notebook, restore, id, parent, ifMatch}, authorize, done)`; `done` gets `ApiWriteResult{operationId, status, note, etag, reason, ...}`. Read `src/LibraryTrash.cpp` `reply()` to see what `note`/`etag` hold for trash and restore results, so the Undo etag is the one restore expects (`ifMatch` of a restore must match the trashed item's current etag).
- Root `""` means the whole library in `FaristolTrashTree::visible`. Confirm by reading `FaristolTrashTree.cpp`.
- `readTrashItem` takes a `StillCurrent` callback: use `[this, libraryId]{ return libraryId == mutationLibraryId(); }`.
- When `readTrashItem` fails, emit `trashFinished` with that status's reason (never silently drop).
- The inspection must not block the UI thread; everything is callback-based already.
- The `canTrash` notify signal can reuse existing signals (`sourceChanged`, `syncFolderChanged`) — check which ones `source()` and `syncFolderReadOnly()` emit and connect a dedicated `canTrashChanged` if needed.
- Keep the desktop journal namespace (zero client ID) identical to `createChildNotebook`.
- Do not change `LibraryOperations`/`LibraryTrash.cpp` behaviour unless a public accessor is strictly needed.
</details>
