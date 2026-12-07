---
id: 2
summary: "Move one note to another notebook from a Move… dialog or by dragging it onto the notebook tree, on the sync-folder and Joplin service backends"
created: 2026-12-07
---

# Plan: Move Notes to Another Notebook

## Original Work Order

> Work order for GitHub issue #19 "Move notes to another notebook with drag and drop or a Move dialog" (https://github.com/e0ipso/faristol/issues/19).
>
> Objective: let the user move one note to another notebook in Faristol in two ways — a "Move…" action that opens a notebook picker dialog, and a drag from the sidebar Notes list onto a row of the sidebar notebook tree. Both use one backend operation that works on the sync-folder backend and the Joplin data API (Clipper) backend.
>
> Scope IN:
> - One note at a time, only when the library supports writes (same rule as trash: supportsApiWrites && !syncFolderReadOnly; reuse canTrash or add canMove with the same rule).
> - "Move…" placed directly next to every note "Move to Trash" action: the shared noteMenu (src/Main.qml ~5285-5320, opened from sidebar toc rows, shelf Notes rows and the reader; update its show() gate at ~5293) and the toolbar overflow toolbarMenu (~3587-3618). Disabled-with-reason via ReasonMenuItem, like the trash item.
> - A C.Dialog that reuses src/NotebookScopePicker.qml with allowAll: false. Map Main.notebookTree() rows (or FaristolApiHost::notebooks()) to the picker's {value, text, depth, parent, path} shape. Make the picker's accessible name configurable (currently fixed to "Notebook scope") and let the move dialog turn off the subtree "covered" highlight. Preselect the note's current notebook; OK disabled until a different notebook is chosen; also refuse destinations the backends refuse (trashed, encrypted, shared). OK sets parent_id; Cancel changes nothing. Register the new dialog in the shortcut/Escape disable lists (src/Main.qml ~2615-2656).
> - Drag and drop: per-row DropArea in src/NotebookTree.qml accepting NoteLink.mimeType from the existing sidebar NoteDragSource (src/Main.qml ~3885). Highlight the row under the pointer only while the drop is valid (theme colors only); refuse drops on the note's current notebook, while editing/pending, and on unwritable destinations. Reset per-row drop state for reuseItems. Emit a signal (e.g. noteMoveRequested(noteId, notebookId)) handled in Main. Add Qt.MoveAction to NoteDragSource supportedActions if needed; the editor drop (src/MarkdownEditor.qml ~560-602) must still insert a Markdown link via CopyAction.
> - Backend: a C++ Library wrapper (e.g. moveNote(noteId, notebookId, retryKey) + noteMoveFinished signal) modeled on src/LibraryDesktopTrash.cpp (read with readNoteForWrite to get the etag from noteETag, use the desktop client id, emit a queued finished signal with {ok, status, reason, unconfirmed}, map WriteStatus to translated reasons). parent_id is only honored on fromApi writes (src/SyncFolderSource.cpp ~1199, src/Api.cpp ~1469), so route through LibraryOperations::patchFromApi (journaled, idempotent with a retry key, verifies parents; preferred for consistency with #18 trash) or updateNoteFromApi (simpler, not idempotent) — the plan decides and justifies; if patchFromApi, extend the loopback fixture's GET /folders/<id> to return parent_id. Honor pendingTrash checks like FaristolApiAccess::noteWrite.
> - After a confirmed move: models update through reconcileSavedNote/LibraryModel::upsert (counts move between parents) and apiNoteChanged. Existing onApiNoteChanged (src/Main.qml ~2568) follows an open moved note into its new notebook — keep that behavior: the open note stays open in its destination notebook. Do not start a move while a draft is open (avoid a false save conflict); follow the trash flow's discard/refuse handling. Restore focus sensibly (focusAfterTrash pattern). On failure, show an error (inline message like trashError via Announcer) and leave the note in place.
> - Tests: C++ tests on both backends modeled on tests/librarytrashtest.cpp with tests/clipperfixture.h; QML tests modeled on tests/tst_trash.qml with disposable sync folders, using fixture.dragMimeData for drops (QML Drag does not reach DropArea under QuickTest; sendDrag in tests/connectedtest.cpp only returns true for CopyAction, so add a variant or assert side effects). Read-only libraries hide/disable Move (tests/tst_read_only.qml). Add new Main.qml suites to the Binding loop FAIL_REGULAR_EXPRESSION list in tests/CMakeLists.txt. Run only targeted ctest suites.
> - README: a paragraph next to the trash text (README.md ~17).
>
> Scope OUT: moving notebooks, multi-select, undo for a move, Scratchpad moves, new drag sources on shelf Notes rows or search results (shelf rows still get the Move… menu item), drop targets on shelf covers/breadcrumbs, HTTPS API contract changes, auto-scroll/auto-expand of the tree during drag.
>
> Context: issue #18 (merged PR #23, archived plan .ai/strikethroo/archive/01--move-notes-notebooks-trash) is the closest prior art end to end. Follow kenkeep nodes under .ai/kenkeep (drag sources under the row, harness drag helpers, offscreen QML test limits, waitForPolish, Announcer, C.Dialog over Kirigami dialogs, QML JS engine limits, sync-folder updated_time must move forward). AGENTS.md: KDE theme colors/icons/sizing only, disposable profiles or loopback fixtures, Conventional Commits without co-author trailers or AI attribution.
>
> Success criteria: Move… appears next to every note Move to Trash; the dialog moves a note on both backends with OK disabled for the current notebook; dragging a sidebar note onto another notebook row moves it with a valid-target highlight and refusal on the current notebook; the editor drop still inserts a link; Notes list, counts and open note update and a moved open note stays open; failures show an error and leave the note in place; targeted C++ and QML tests pass.
>
> Assumptions already decided (do not ask): shelf Notes rows do not become drag sources; the window follows the moved open note to its destination notebook; backend entry point is the plan's choice with patchFromApi preferred.

## Plan Clarifications

The work order came from the `fix-remote-issue` automation, not from a live conversation. The decisions below come from the work order, the issue text, or this plan. **The user has not confirmed them.** Confirm or change them with `st-refine-plan` before generating tasks.

| Question | Decision in this plan | Source |
|---|---|---|
| Which notes are drag sources? | Only the sidebar Notes list rows, which already have `NoteDragSource`. Shelf "Notes" rows and search results get no new drag source. Shelf rows still get **Move…** in their context menu. | Work order assumption |
| Where does the window go after the open note moves? | It follows the note to its destination notebook and keeps the note open. This is what `onApiNoteChanged` already does. | Work order assumption |
| Which backend entry point does the move use? | `LibraryOperations::patchFromApi`, with the desktop client ID and a retry key, like the #18 trash wrapper. | This plan (see Architectural Approach) |
| Does an interrupted move survive an app restart? | No. A move writes one item, so an in-session retry with the same key is enough. No pending-move keys are persisted. | This plan, YAGNI |
| Is a move from the Delete-key style shortcut needed? | No. The issue asks for **Move…** next to the menu and toolbar actions only. No keyboard shortcut is added. | Issue text |
| Is backwards compatibility required? | Not applicable. This is a new feature. No API, file format or settings format changes. | Work order (HTTPS API out of scope) |

## Executive Summary

Faristol cannot move a note to another notebook today. This plan adds two ways to do it. A **Move…** action sits next to every note **Move to Trash** action and opens a dialog with the existing `NotebookScopePicker`. A drag from the sidebar Notes list onto a notebook row in `NotebookTree` moves the note directly. Both paths call one new C++ method on `Library`, which sends the move through the existing journaled `patchFromApi` pipeline. That pipeline is the only path where both backends honor a `parent_id` change.

The approach reuses the #18 trash work at each layer: the desktop wrapper shape in `src/LibraryDesktopTrash.cpp`, the `canTrash` write rule, the `ReasonMenuItem` disabled-with-reason items, the inline error message, the `Announcer`, and the test fixtures. The model update after a confirmed write already exists: `reconcileSavedNote` moves the note between parent counts, the filtered Notes list drops it, and `onApiNoteChanged` follows an open note into its new notebook. The new code is therefore mostly a thin wrapper, a dialog, a drop target and their tests.

The result is a discoverable dialog for keyboard and touchpad users and a fast drag gesture when the target is visible. Both have the same validation, the same error handling and the same refresh behavior on both backends.

## Context

### Current State vs Target State

| Current State | Target State | Why? |
|---|---|---|
| No desktop action changes a note's notebook. The user must open Joplin. | **Move…** next to **Move to Trash** in the note context menu (sidebar, shelf, reader) and in the toolbar overflow menu. | Issue #19 asks for a dedicated, discoverable action. |
| `NotebookScopePicker` serves only the API grant dialog. Its accessible name is fixed to "Notebook scope" and it highlights the chosen subtree as covered. | The picker has a configurable accessible name and a way to turn off the subtree coverage. The move dialog uses it with `allowAll: false`. | Reuse the existing tree selector instead of a second one. A move target is one notebook, not a subtree. |
| `NotebookTree` accepts no drops. `NoteDragSource` offers only `Qt.CopyAction`, used by the editor to insert a link. | Each tree row accepts a note drag, highlights while the drop is valid, and moves the note. The editor drop still inserts a link. | Issue #19 asks for the drag gesture and keeps the existing link drag. |
| The desktop save path drops `parent_id`. Only the HTTPS API moves notes, through `patchFromApi`. | A `Library` method moves a note through `patchFromApi` with the desktop client ID and reports the result through a queued signal. | One backend operation for both UI paths and both backends. |
| `sendDrag` in the QML test harness reports success only for `Qt.CopyAction`. The loopback Joplin fixture's `GET /folders/<id>` returns no `parent_id`. | The harness can check a move drop. The loopback fixture returns the fields `verifyApiNotebookPath` asks for. | Needed to test the new paths. |

### Background

- **Why `parent_id` needs a `fromApi` write.** `SyncFolderSource::writeNote` (`src/SyncFolderSource.cpp` ~1199) and `Api::writeNote` (`src/Api.cpp` ~1469) ignore `parent_id` unless `NoteWrite::fromApi` is true. The desktop `saveNote` path cannot move a note.
- **Entry point choice.** `updateNoteFromApi` has no journal: if a write returns `WriteUnconfirmed` and lands, a retry fails with `StaleRevision`. `patchFromApi` (`src/LibraryCreates.cpp` ~726) is journaled through `createJournal->admit`, replays a confirmed result for the same key, verifies the source and destination notebook paths, and refuses with `StaleRevision` if the parent changed meanwhile. The #18 trash wrapper uses the same journal model, so `patchFromApi` keeps one retry model for desktop writes.
- **Etag.** `ifMatch` must be `LibrarySource::noteETag` of the note that `readNoteForWrite` returns. The `LibraryModel` row has no body and hashes differently. `Library::moveToTrash` reads first for the same reason.
- **Destination refusals.** Both backends refuse a destination that is missing, trashed, encrypted or shared (`writableNotebook`, `verifyNotebook`). Both refuse a source note that is not editable (encrypted, locked, shared, HTML, trashed).
- **Pending trash.** `FaristolApiAccess::patchNote` checks `pendingTrash(..., TrashIntersection::Note)` in its authorize step. The desktop move must do the same so it cannot race an interrupted trash batch.
- **Editing.** `onApiNoteChanged` sets `saveConflicted` when the open note changes while a draft is open. The tree's `canNavigate` is false while editing or pending, but the sidebar drag source stays enabled so the note can still be dragged into the editor as a link.
- **Test limits** (kenkeep): the QML `Drag` attached property never reaches a `DropArea` under QuickTest on the offscreen platform; use `fixture.dragMimeData`. Fixture and Scratchpad libraries return `supportsApiWrites() == false`, so moves are tested on disposable sync folders and the Clipper fixtures.

## Architectural Approach

```mermaid
flowchart LR
    subgraph QML
      M[noteMenu / toolbarMenu<br/>Move…] --> D[Move dialog<br/>NotebookScopePicker allowAll:false]
      D -->|OK| W[win.moveNote]
      T[NotebookTree row DropArea] -->|noteMoveRequested| W
      S[Sidebar NoteDragSource] -. drag .-> T
      S -. drag link .-> E[MarkdownEditor DropArea]
    end
    W --> L[Library::moveNote]
    L -->|readNoteForWrite + noteETag| L
    L --> P[LibraryOperations::patchFromApi<br/>desktop client + retry key]
    P --> B1[SyncFolderSource::writeNote]
    P --> B2[Api::writeNote]
    P --> R[reconcileSavedNote → upsert + apiNoteChanged]
    L -->|noteMoveFinished queued| W
    R --> U[Notes list, counts, open note follow]
```

### Backend: desktop move wrapper

**Objective**: One C++ operation that both UI paths call, on both backends.

Add `Library::canMove()` with the same rule as `canTrash()` (a writable sync folder or the Joplin service), or reuse `canTrash()` directly if a separate name adds nothing. Add `Library::moveNote(noteId, notebookId, retryKey)`, which returns a request ID and later emits a queued `noteMoveFinished(requestId, entry)` signal. The entry carries `ok`, `id`, `title`, `notebookId`, `status`, `reason` and `unconfirmed`, as `finishTrash` does. Put the code in a new `src/LibraryDesktopMove.cpp`, next to `src/LibraryDesktopTrash.cpp`, and register it in the desktop library target.

The method refuses early when moves are not possible, the IDs are invalid, or the destination equals the note's current parent. It then reads the note with `readNoteForWrite`, takes the etag with `noteETag`, and calls `patchFromApi` with the desktop client ID `000…0`, the retry key, and `ApiPatchRequest{false, id, {parent_id: notebookId}, etag, authorize}`. The authorize lambda rechecks the mutation library, `syncFolderReadOnly()`, and `pendingTrash(..., TrashIntersection::Note)`. The `VerifyNoteParents` callback builds the expected notebook path from the notebook model and calls `activeSource()->verifyApiNotebookPath`, as `FaristolApiAccess::verifyPaths` does but without the grant scope. `SnapshotNotePath` is not needed for the desktop and may be empty if `ApiPatch` allows it; otherwise pass a minimal implementation.

Map each `WriteStatus` to translated move-specific text, the same way `trashReason` does. Reuse `trashReason` wording where it fits and add move-specific text for destination refusals. A retry with the same key after `WriteUnconfirmed` replays or completes the journaled write. No pending-move keys are persisted across restarts.

### Notebook picker reuse

**Objective**: Let the move dialog use `NotebookScopePicker` without changing the API grant dialog.

Add two properties to `src/NotebookScopePicker.qml`: an accessible name that defaults to the current "Notebook scope" text, and a switch that turns off the subtree "covered" highlight (default on, so `ApiServerPage.qml` does not change). The picker has no per-row disabled state; the dialog enforces target validity, so no per-row API is added.

### Move dialog and menu entry points

**Objective**: A discoverable **Move…** action next to every note **Move to Trash**.

Add a `C.Dialog` in `src/Main.qml` with the picker, modeled on `trashNotebookDialog`. Build its rows from `win.notebookTree(true)` mapped to `{value, text, depth, parent, path}`. Preselect the note's current notebook with `reset(note.parent_id)`. Enable OK only when the chosen notebook differs from the note's current notebook and is writable (not shared, not encrypted). OK calls `win.moveNote(note, notebookId)`; Cancel closes with no change. Add the dialog to the shortcut and Escape disable lists.

Add a **Move…** `ReasonMenuItem` directly before **Move to Trash** in `noteMenu` and in `toolbarMenu`. Use the same visibility rule as the trash item and a disabled reason that mirrors `noteTrashReason` (conflict copies, non-editable notes, pending). Update the `noteMenu.show()` gate so the menu opens when either action exists. Use a theme icon through `win.themedIcon`.

### Drag and drop onto the notebook tree

**Objective**: Drop a sidebar note on a notebook row to move it, without breaking the editor link drop.

In `src/NotebookTree.qml`, add a `DropArea` to each row delegate with `keys: [NoteLink.mimeType]`. Add a validity callback property supplied by Main (for example `canDropNote(noteId, notebookId)`) and a `noteMoveRequested(noteId, notebookId)` signal. On enter, parse the drag data with `NoteLink.parse`, ask the callback, and accept or refuse. The callback refuses the note's current notebook (looked up through `notes.get(id).parent_id`), unwritable destinations, and any drop while editing, pending, or when moves are unavailable. While a valid drag is over the row, highlight it with KDE theme colors. Clear the highlight on exit, drop, and delegate reuse. On drop, accept and emit the signal; Main calls the same `win.moveNote`.

Add `Qt.MoveAction` to the supported actions of `src/NoteDragSource.qml`, keep `Qt.CopyAction` as the proposed action, and have the tree accept `Qt.MoveAction`. The editor `DropArea` asks for `Qt.CopyAction` explicitly, so the link drop does not change.

### Shared QML flow and refresh

**Objective**: Both paths run the same state changes, refresh and error handling.

Add `win.moveNote(note, notebookId)` in `src/Main.qml`. It refuses while editing (the tree and dialog already prevent this; this is the guard), sets the pending state, creates a retry key, and calls `library.moveNote`. A `Connections` handler on `noteMoveFinished` clears pending. On `ok`, announce a short confirmation through `Announcer`. On `unconfirmed`, retry once with the same key, as the trash flow does in-session. On failure, show the reason in an inline error message (reuse `trashError` / `showTrashProblem` or add a sibling) and leave the note where it is.

The refresh comes from the existing `reconcileSavedNote` → `LibraryModel::upsert` → `apiNoteChanged` chain: the note leaves the source notebook's Notes list, the counts move, and `onApiNoteChanged` follows an open moved note into its new notebook. Verify that the navigation does not set `saveConflicted` for a desktop move, and that focus returns to a sensible row (the `focusAfterTrash` pattern) when the focused sidebar row leaves the list.

### Test support and tests

**Objective**: Cover the operation on both backends and each UI path.

- **C++** (new `tests/librarymovetest.cpp` or an extension of `tests/librarytrashtest.cpp`, registered in `tests/CMakeLists.txt`): a move on a sync folder writes `parent_id` and moves `updated_time` forward; a move on the Clipper fixture sends the PUT; the counts in `LibraryModel` move; a same-key retry replays; the current notebook, a trashed, encrypted or shared destination, a read-only sync folder, and a note in a pending trash batch are refused with the mapped reason.
- **Fixtures**: extend the loopback fixture's `GET /folders/<id>` (`tests/connectedtest.cpp`) to return `parent_id` when asked, so `verifyApiNotebookPath` works. Add a harness drag helper that reports the accepted action, or assert the move by its side effects.
- **QML** (new `tests/tst_move.qml` modeled on `tests/tst_trash.qml`, with disposable sync folders): **Move…** in each `noteMenu` entry point and the toolbar overflow; OK disabled on the current notebook and enabled on another; OK moves the note and the open note stays open in the destination; Cancel changes nothing; a tree drop moves the note; a drop on the current notebook and a drop while editing are refused; the highlight shows and clears; the existing sidebar-to-editor link drag test still passes; a failed write shows the error and leaves the note. Add the suite to the binding-loop `FAIL_REGULAR_EXPRESSION` list.
- **Read-only**: extend `tests/tst_read_only.qml` so **Move…** follows the trash item's visibility for read-only folders and the sample library.

Run only the ctest suites the change touches.

## Risk Considerations and Mitigation Strategies

<details>
<summary>Technical Risks</summary>

- **`patchFromApi` assumes HTTPS API callers**: its path verification and snapshot callbacks come from `FaristolApiAccess`, which carries a grant scope.
    - **Mitigation**: Build desktop versions of `VerifyNoteParents` and `SnapshotNotePath` from the notebook model with no grant. If `ApiPatch` cannot run without a snapshot, pass a minimal one. Cover both backends in C++ tests.
- **Drag action negotiation**: adding `Qt.MoveAction` to the source could change what the editor or external apps receive.
    - **Mitigation**: Keep `Qt.CopyAction` as the proposed action. The editor asks for Copy explicitly. Keep the existing link drag tests green.
- **Offscreen drag tests**: QML `Drag` does not reach a `DropArea` under QuickTest, and `sendDrag` reports only Copy.
    - **Mitigation**: Use `fixture.dragMimeData` and a helper that returns the accepted action, or assert side effects.
- **Loopback fixture gaps**: `GET /folders/<id>` lacks `parent_id`, so path verification fails.
    - **Mitigation**: Extend the fixture before writing the service-backed tests.
</details>

<details>
<summary>Implementation Risks</summary>

- **False save conflict**: a move of the open note while a draft exists would set `saveConflicted`.
    - **Mitigation**: Refuse moves while editing in `win.moveNote`, in the tree validity callback, and through the menu item's disabled reason.
- **Lost focus**: the focused sidebar row disappears when its note moves.
    - **Mitigation**: Reuse the `focusAfterTrash` approach and test focus after a move from the sidebar.
- **Reused tree delegates**: `reuseItems: true` can keep a stale highlight.
    - **Mitigation**: Reset drop state in the delegate's reuse handler and on drag exit.
</details>

## Success Criteria

### Primary Success Criteria
1. **Move…** shows directly next to every note **Move to Trash** (note context menu from the sidebar, shelf and reader, and the toolbar overflow), with the same visibility rule and a disabled reason where the trash item has one.
2. The Move dialog uses `NotebookScopePicker` with `allowAll: false`, preselects the current notebook, keeps OK disabled until a different writable notebook is chosen, moves the note on OK and changes nothing on Cancel.
3. Dragging a sidebar note onto another notebook row moves it. The row highlights only while the drop is valid. A drop on the current notebook, a drop while editing, and a drop on an unwritable notebook are refused. Dragging the same note into the editor still inserts a Markdown link.
4. Both paths call `Library::moveNote`, and moves work on a writable sync folder and on the Joplin service. The sync-folder file has the new `parent_id` and a later `updated_time`.
5. After a move, the Notes list and the per-notebook counts update, and a moved open note stays open in its destination notebook with no save conflict.
6. A failed write shows a translated error, announced through `Announcer`, and the note stays in its notebook.
7. The new and touched C++ and QML ctest suites pass, with no binding-loop warnings; QML lint and clang-format pass.

## Self Validation

1. Configure and build: `cmake --preset dev && cmake --build --preset dev --parallel`.
2. Run the touched suites only, for example `ctest --preset dev -R 'move|trash|read-only|connected|api-create'`, and confirm they pass.
3. Run `packaging/ci/check.sh` (or its QML lint and clang-format steps) and confirm a clean result.
4. Make a disposable sync folder with two notebooks and a note in the first, point a disposable Faristol profile at it, and start the app under the headless session (`WAYLAND_DISPLAY=wayland-headless`). Open the note's context menu, take a screenshot that shows **Move…** next to **Move to Trash**, open the dialog, screenshot it with OK disabled, choose the second notebook, press OK, and screenshot the open note in the second notebook.
5. Read the note's `.md` file in the sync folder and confirm `parent_id` is the second notebook's ID and `updated_time` increased.
6. In the same app, drag a sidebar note onto the first notebook's tree row (or drive the drop through the test harness if the headless session cannot drag), then re-read the file and confirm the `parent_id` changed back.
7. Make the sync folder read-only, reopen the app, and confirm **Move…** follows the trash item's hidden or disabled state.

## Documentation

- **README.md**: add a short end-user paragraph next to the Move to Trash text (~line 17) that describes **Move…** and dragging a note onto a notebook in the tree.
- **AGENTS.md**: no change needed. The plan adds no new build, test or convention rule.
- **Kenkeep**: if the drag-action or loopback-fixture changes reveal a new non-obvious practice, record it with `kk-add` during execution.

## Resource Requirements

### Development Skills
- Qt 6 C++ (signals, queued invocation, `LibraryOperations` mutation queue and journal).
- QML / Qt Quick Controls and Kirigami (dialogs, `DropArea`, drag-and-drop, `ListView` delegate reuse, accessibility).
- QtTest and QuickTest with the project's offscreen harness.

### Technical Infrastructure
- CMake dev preset, ctest, the project QML lint and clang-format checks.
- Disposable sync-folder fixtures, `tests/clipperfixture.h`, and the loopback Joplin fixture in `tests/connectedtest.cpp`.

## Integration Strategy

The move rides on the existing mutation queue, which the HTTPS API shares, so desktop moves and API writes stay serialized. The desktop client ID gives desktop moves their own journal namespace, as for desktop trash and notebook creation. No HTTPS API, settings or file-format contract changes.

## Notes

- Out of scope: moving notebooks, multi-select, undo, Scratchpad moves, new drag sources on shelf rows or search results, drop targets on shelf covers or breadcrumbs, tree auto-scroll or auto-expand during a drag, and a keyboard shortcut for **Move…**.
- Issue #19 depends on #18 for action placement. #18 is merged (PR #23).

## Task Dependencies

```mermaid
graph TD
    01[Task 01: Desktop move wrapper] --> 02[Task 02: C++ move tests]
    01 --> 03[Task 03: Move dialog, menus and flow]
    03 --> 04[Task 04: Tree drop target]
    03 --> 05[Task 05: QML move tests and README]
    04 --> 05
```

## Execution Blueprint

**Validation Gates:**
- Reference: `.ai/strikethroo/config/hooks/POST_PHASE.md`

### ✅ Phase 1: Backend wrapper
**Parallel Tasks:**
- ✔️ Task 01: Desktop move wrapper on Library

### ✅ Phase 2: Backend tests and the Move dialog
**Parallel Tasks:**
- ✔️ Task 02: C++ tests for the desktop move wrapper (depends on: 01)
- ✔️ Task 03: Move dialog, Move… menu items and the shared move flow (depends on: 01)

### ✅ Phase 3: Drag and drop
**Parallel Tasks:**
- ✔️ Task 04: Drop a sidebar note on a notebook tree row (depends on: 03)

### ✅ Phase 4: QML tests and docs
**Parallel Tasks:**
- ✔️ Task 05: QML tests for Move and the README paragraph (depends on: 03, 04)

### Post-phase Actions

### Execution Summary
- Total Phases: 4
- Total Tasks: 5

## Execution Summary

**Status**: ✅ Completed Successfully
**Completed Date**: 2026-12-07

### Results
- `Library::moveNote(noteId, notebookId, retryKey)` and the queued `noteMoveFinished(requestId, entry)` signal (`src/LibraryDesktopMove.cpp`). The move reads the note for its etag and sends a `parent_id` patch through `LibraryOperations::patchFromApi` with the desktop client ID, so it is journaled and a same-key retry replays. Moves use the `canTrash` rule; no `canMove` property was added. The desktop request helpers moved to `src/LibraryDesktopRequests.h`, shared by the trash and move wrappers.
- **Move…** sits directly before **Move to Trash** in the note menu (sidebar, shelf, reader) and the toolbar **More actions** menu, with a disabled reason. The Move dialog uses `NotebookScopePicker` with `allowAll: false`, a new `accessibleName` and `showCovered: false`. It preselects the note's notebook and enables **Move** only for another writable notebook.
- Each `NotebookTree` row accepts a note dragged from the sidebar Notes list, highlights with theme colors while the drop is valid, and resets on delegate reuse. `NoteDragSource` offers Copy and Move and still proposes Copy, so the editor drop still inserts a link.
- `win.moveNote` refuses while editing or pending, retries an unconfirmed result once with the same key, shows failures in the trash error message and the Announcer, and returns focus to the sidebar. A moved open note stays open in its new notebook with no save conflict.
- Tests: `faristol.headless-desktop-move` (C++, sync folder and Clipper), `faristol.move` (QML, 9 test functions), new cases in `faristol.read-only`, and a harness `fixture.dropMimeData` that reports the action a drop target took. README has a Move paragraph.
- Evidence (fresh runs after the last change): the build passes; `all_qmllint` reports 0 warnings; `qmllint tests/*.qml tests/bench/*.qml` exits 0 (3 existing warnings in the untouched `tst_markdown_editor.qml`); `clang-format --dry-run --Werror` over every C++ file exits 0. Targeted suites pass: move, trash, read-only after the final refactor; headless-desktop-move, headless-desktop-trash, sync-folder, scratchpad, connected-reader, notebook-navigation and configure after phase 4. The full suite was not run locally (CI runs it).
- Self Validation: offscreen harness screenshots show **Move…** before **Move to Trash**, the dialog with **Move** disabled for the current notebook, and the note gone from the list with the "Moved “Tickets” to “Archive”" notice. The file `parent_id` change, the later `updated_time`, the tree drop and the read-only state are test assertions.

### Noteworthy Events
- The plan had no tasks; they were generated at the start of execution (5 tasks, 4 phases). Task routing reported `no-config`.
- The host has no system Qt6HttpServer or OpenSSL headers. The build used the local SDK and OpenSSL headers from an earlier session through extra CMake cache arguments, as in plan 1.
- `pendingTrash` answers `WriteUnconfirmed` while a trash batch is unsettled. The move first reported that as an unconfirmed move, which would make the window retry for nothing and say the move might have finished. The wrapper now maps it to `OperationInProgress` ("still running, try again"), and the C++ test checks that.
- The harness `sendDrag` returns true only for a copy, so a valid move drop looked like a refusal. Task 5 added `fixture.dropMimeData`; the kenkeep harness node now says so.
- Cleanup: `noteMoveReason` duplicated the five note rules of `noteTrashReason`. Both now use `noteWriteBlock` and differ only in wording.
- Self Validation screenshots were taken through the offscreen QML test harness, as in plan 1; the headless sway session has no input-injection tool to open menus or drag.
- Code review gate result: {"kind":"skipped","reason":"review-disabled","detail":"Code review is disabled. Set code_review.enabled to true in config/config.yaml or select Enable code review in Customize to opt in.","action":"continue","codeReview":"Skipped; Code review is disabled. Set code_review.enabled to true in config/config.yaml or select Enable code review in Customize to opt in."}. No findings to act on.

### Necessary follow-ups
- A real Wayland drag from the sidebar onto a tree row was not tried; only the offscreen harness covers the drop.
- A trashed destination reports status `ItemNotFound` with the destination reason text, because the pipeline checks the source and destination paths in one call.
- The destination writability check in QML (`notebookAcceptsNotes`) repeats the backend rules; the backend still refuses on its own and its reason is shown.
