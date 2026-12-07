---
id: 1
summary: "Move notes and notebooks to Joplin's Trash from the Faristol UI, with Undo, through the existing trash pipeline"
created: 2026-12-07
---

# Plan: Move Notes and Notebooks to the Trash

## Original Work Order

> Work order for GitHub issue #18 "Allow moving notes and notebooks to the Trash" (https://github.com/e0ipso/faristol/issues/18). Read the full issue with `python3 /home/e0ipso/.claude/skills/fix-remote-issue/scripts/fetch-issue.py --issue 18`. The issue is the authoritative spec for UX (wording, dialog, undo, entry points, states, acceptance criteria).
>
> OBJECTIVE: A Faristol user can move a note or a notebook to Joplin's Trash (soft delete through deleted_time) from every entry point, and can undo it. Notes move with no dialog and show an Undo notification. Notebooks show a confirmation dialog with the real subtree counts, then an Undo notification. Faristol never deletes item files permanently.
>
> SCOPE IN:
> - C++ desktop wrapper on `Library` (src/Library.h/.cpp) that calls the existing `LibraryOperations::changeTrashFromApi` pipeline (src/LibraryOperations.h:89-116, src/LibraryTrash.cpp:538), not a second implementation. Prior art: `Library::createChildNotebook` (src/Library.cpp:740-761): zero client ID, retry key UUID from QML, an authorize lambda that rechecks the mutation library and `!syncFolderReadOnly()`, and the `notebookCreateFinished` signal. Suggested API: `moveToTrash(kind, id, retryKey)` and `restoreFromTrash(kind, id, etag, retryKey)`, plus a `trashFinished(requestId, ...)` signal. ifMatch is required: read the item first with `source->readTrashItem` and use `LibrarySource::noteETag`. Undo = restore with the same kind and id, parent nullopt, ifMatch = the etag from the trash result (restore finds the batch through `trashBatch`, so the "batch id" is really {kind,id,etag}). Map every `WriteStatus` to translated user-facing text (see the tr() messages in src/LibraryCreates.cpp).
> - An asynchronous `Library::inspectTrash(kind,id)` that returns {notebooks, notes, blockedReason}. Use `readTrashTree` + `FaristolTrashTree::liveSubtree` + `FaristolTrashTree::writable` for the dialog counts and the disabled-reason tooltip. The dialog shows a loading state while this runs.
> - QML entry points, each calling `win.trashNote(note)` / `win.trashNotebook(book)`: coverMenu (src/Main.qml:4595-4617, used by the notebook header button :3279 and the shelf cover right-click :3693 / Menu key :3679) gets "Move Notebook to Trash…" after a separator. NotebookTree.qml contextMenu (:117-150) gets "Move to Trash…" for the right-clicked notebook; change the `openContextMenu` guard at :106 and add a new signal. New note-row context menus on the sidebar `toc` rows (:3358-3449) and the shelf "Notes" list (:3751-3772): "Open in Joplin" (when available), separator, "Move to Trash"; also open on Menu/Shift+F10; reuse the same menu for the reader's note without breaking text selection in ReadOnlyText. Main toolbar (`Flow id:actions` :2992-3077) has no overflow: DECISION: add a toolbar overflow ("More") menu and put "Move to Trash" for the open note there, not next to Edit note. The Scratchpad keeps its existing "Delete note…". Delete key (StandardKey.Delete) on the focused note row, tree notebook or shelf cover; inert while editing; add new dialogs to the shortcut disable lists at :2147-2160.
> - Notebook confirmation dialog: title `Move “Foo” to Trash?`, body with counts (omit the count sentence for an empty notebook), buttons "Move to Trash" (destructive, user-trash icon via win.themedIcon) and Cancel; Cancel is the default and the Escape action; no Yes/No.
> - Undo notification: a new K.InlineMessage with a K.Action (the window is a plain C.ApplicationWindow, so there is no Kirigami showPassiveNotification). It must have a keyboard path and stay long enough to reach it; focus the action one frame later (frameSwapped, as in focusFileProblem in ImportWizard.qml). Announce results through src/Announcer.qml (never Accessible.announce directly). Failures, including Undo failures (RestoreParentUnavailable, StaleRevision), show a K.InlineMessage error with the reason (the Alert/problemBanner pattern at :2933/:3080).
> - States: visibility needs its own predicate (writable sync folder or service library; not fixture, not Scratchpad, not read-only). `canSaveNotes` alone is not enough because fixture and Scratchpad sources return supportsApiWrites()==false. Disable while pending. While editing, run the existing discard-draft dialog (:4965, add a follow-up flag like quitting/disconnecting) and never trash a note with an unsaved draft without asking. Disable with a tooltip reason (do not hide) for conflict copies, locked/encrypted/shared/HTML notes, and Clipper notebook trash. Clipper notebook trash is refused by contract (LibraryTrash.cpp ~:150, completeTrashInventory; docs/api/README.md:149).
> - Navigation after trash: if the open note was trashed, open the next note, else the previous one, else the notebook overview. If the open notebook or an ancestor was trashed, go to the nearest live parent or the shelf. Clear lastReadId/resumePrefs and search results that point at trashed items. Return focus to the list or tree row at the same position. Note that `onApiNoteChanged` (:2104) sets win.current to the trashed row; UI-initiated navigation must override this. No notebook-level signal fires today.
> - Interrupted operations: DECISION: in-session `WriteUnconfirmed` retries with the same key. Also persist pending desktop trash keys per library across restarts, following the `pendingDeletePrefs` Settings pattern (:155), so an interrupted subtree operation resumes through the same journal (src/ApiCreateJournal.*) the same way as an API-initiated one, and never leaves a half-trashed subtree without a message.
> - Tests: C++ QtTest for the desktop wrapper on the sync-folder and Clipper backends (fixtures: tests/apicreatetest.cpp HttpsLibraryFixture :261, addLibraryBackendRows :335, httpsTrashAndRestore :1198, tests/clipperfixture.h). The desktop wrapper needs a target that links faristol-desktop-library (see librarycovertest.cpp). Cover note trash and restore on both backends, nested notebook trash and restore on the sync folder, and the Clipper notebook refusal. QML tests based on tests/tst_sync_folder.qml: each entry point, Undo after the notebook dialog, Delete key in each list, editing blocks trash, navigation after trashing the open note or notebook. Read-only hiding goes in tests/tst_read_only.qml. Register new suites in tests/CMakeLists.txt :46-73 (add_test, ENVIRONMENT, and FAIL_REGULAR_EXPRESSION "Binding loop detected").
> - Docs: README end-user text next to the cover instructions (README:15), and CHANGELOG only if the project convention requires it.
>
> SCOPE OUT: permanent delete, Empty trash, a Trash view inside Faristol, Clipper notebook trash (forbidden by contract), and changes to the HTTPS API contract.
>
> CONSTRAINTS: Read AGENTS.md and .ai/kenkeep/ENTRY.md. UI colors, focus indicators, icons and sizing come from the active KDE theme; destructive styling must not rely on red alone. Every trash reads the whole tree several times, which is slow on Clipper, so show the pending state. Mutations are serialised on the owner thread through enqueueMutation and share a queue with the HTTPS API. Build and test with `cmake --preset dev && cmake --build --preset dev --parallel && ctest --preset dev`; CI also runs QML lint and clang-format (packaging/ci/check.sh). Write Conventional Commits.
>
> SUCCESS CRITERIA: the acceptance criteria in issue #18 hold: every entry point in the issue table works; a note has no dialog; a notebook shows a confirmation with counts; Undo restores exactly what that action trashed; Joplin shows the items in its Trash and can restore them after sync. All tests, QML lint and clang-format pass. The README documents the feature.

## Plan Clarifications

The work order came from the `fix-remote-issue` automation, not from a live conversation. The two decisions below come from the issue text. **The user has not confirmed them.** Confirm or change them with `st-refine-plan` before generating tasks.

| Question | Decision in this plan | Source |
|---|---|---|
| The toolbar is a flat `Flow` with no overflow menu. Where does **Move to Trash** go? | Add a toolbar overflow ("More") menu that holds **Move to Trash** for the open note. | Issue: "Put it in the overflow, not in the primary toolbar row." |
| Does an interrupted desktop trash need to survive an app restart? | Yes. Persist the pending desktop trash retry keys per library (the `pendingDeletePrefs` pattern) and resume through the same journal. | Issue: "The journal and recovery in `LibraryTrash.cpp` must handle an interrupted operation the same way as an API-initiated one." |
| Is backwards compatibility required? | Not applicable. The HTTPS API contract, the Scratchpad **Delete note…** action, and the cover menu items stay as they are. The only changed existing behaviour: the notebook tree menu now also opens when the library allows trash but not creation. | Unconfirmed. |

## Executive Summary

Faristol can show a Joplin library but cannot remove anything from it, except Scratchpad notes. The backend already does soft trash and restore for notes and notebook subtrees on both backends (`LibraryOperations::changeTrashFromApi`), with a journal for interrupted subtree operations. Only the HTTPS API uses it today.

This plan exposes that pipeline to the desktop UI through a thin `Library` wrapper and connects it to the five entry points in the issue: the cover menu, the notebook tree menu, a new note-row menu, a new toolbar overflow menu, and the Delete key. Notes go to the Trash with no dialog, followed by an Undo notification. Notebooks ask for confirmation and show the real number of notebooks and notes in the subtree, then show the same Undo notification. Undo calls the existing restore path, which restores exactly the recorded batch.

Reusing the API pipeline keeps one implementation of the trash rules (writability checks, Clipper notebook refusal, journal recovery, sync-safe `deleted_time`). Desktop and API mutations then share one serialised queue, and Joplin sees the same result whatever the origin.

## Context

### Current State vs Target State

| Current State | Target State | Why? |
|---|---|---|
| Only Scratchpad notes can be deleted (**Delete note…**). | Notes and notebooks in a writable library can be moved to the Trash. | Users must open Joplin to remove items today. |
| `changeTrashFromApi` is called only by the HTTPS API. | `Library` also calls it, with Q_INVOKABLE trash, restore and inspect methods and a result signal. | One implementation of the trash rules for every caller. |
| No subtree count is available to QML. | An asynchronous inspection returns notebook and note counts plus a reason when the item cannot be trashed. | The confirmation dialog must state the real scope, and disabled items need a tooltip reason. |
| `coverMenu` has only cover items. The tree menu has only New items. Note rows and the reader have no menu. The toolbar has no overflow. | Each has a trash item in its own group at the end, and the toolbar has an overflow menu. | Entry points from the issue table. |
| The Delete key does nothing in lists. | Delete trashes the focused note row, tree notebook or shelf cover. It is inert while editing. | KDE convention (Dolphin Move to Trash). |
| No Undo mechanism. The only feedback is a short positive `confirmation` InlineMessage. | An Undo InlineMessage with a keyboard-reachable action, plus Announcer output. | Undo replaces a confirmation for routine note trash. |
| Trashing the open note leaves `win.current` on a trashed row (`onApiNoteChanged`). No notebook-level signal exists. | The UI moves to the next live note, the notebook overview, the nearest live parent, or the shelf, and clears stale Resume and search state. | The user must never be left on a trashed item. |
| An interrupted desktop operation has no desktop recovery. | Pending desktop trash keys persist per library and retry with the same key. | Interrupted subtrees must recover the same way as API-initiated ones. |

### Background

- Contract: `docs/api/joplin-trash-restore.md`, `docs/api/README.md` §"Trash and restore", `PRD.md` §"Trash and restore notes and notebooks".
- `TrashRequest` requires `ifMatch`. The etag is `LibrarySource::noteETag` of the row from `source->readTrashItem`, not of the `LibraryModel` row, so the wrapper reads the item before each trash.
- Restore does not take a batch ID. It finds the batch with `trashBatch(identity, key, deleted_time)`. Undo therefore needs `{kind, id, etag-from-trash-result}`.
- The Clipper backend refuses notebook trash by contract (`!rows.completeTrashInventory` → `PermissionDenied` in `src/LibraryTrash.cpp`). Note trash and restore work on Clipper.
- `FaristolTrashTree::writable` refuses encrypted, locked, shared, conflict and non-Markdown items. One such note in a subtree makes the notebook trash fail.
- Fixture and Scratchpad sources return `supportsApiWrites() == false`, but `canSaveNotes` is true for them. Trash visibility needs its own predicate.
- The window is a plain `C.ApplicationWindow`, not a Kirigami `ApplicationWindow`, so `showPassiveNotification` is not available.
- Each trash reads the whole tree several times (inspect, admit, verify). On Clipper this pages through HTTP, so the operation can be slow.

## Architectural Approach

```mermaid
flowchart LR
    subgraph QML["src/Main.qml / NotebookTree.qml"]
        EP[Entry points:<br/>cover menu, tree menu,<br/>note-row menu, toolbar overflow,<br/>Delete key] --> TN[win.trashNote]
        EP --> TB[win.trashNotebook]
        TB --> DLG[Confirmation dialog<br/>with counts]
        TN --> EXEC[Run trash]
        DLG --> EXEC
        EXEC --> UNDO[Undo InlineMessage<br/>+ Announcer]
        EXEC --> NAV[Navigation and<br/>state cleanup]
        UNDO --> RESTORE[Run restore]
    end
    subgraph CPP["Library (desktop wrapper)"]
        INS[inspectTrash] --> RT[readTrashTree +<br/>liveSubtree + writable]
        MT[moveToTrash / restoreFromTrash] --> RI[readTrashItem → etag]
        RI --> CT[LibraryOperations::changeTrashFromApi]
        CT --> SIG[trashFinished signal]
    end
    DLG -. counts .-> INS
    EXEC --> MT
    RESTORE --> MT
    SIG --> UNDO
    CT --> MODELS[notebookModel / noteModel /<br/>SearchIndex updates]
    MODELS --> NAV
    PREFS[(Pending trash keys<br/>Settings)] <--> EXEC
```

### Desktop trash wrapper on `Library`

**Objective**: Give QML one entry into the existing trash pipeline, with no second implementation.

Add Q_INVOKABLE methods to `Library` for trash and for restore. Each takes the item kind, the item ID, and a retry key generated in QML. Restore also takes the etag that the trash result returned. Each method returns a request ID. A result signal reports the request ID, the outcome (`{kind, id, etag, changedCount}` on success), a translated reason on failure, and an "unconfirmed" flag for `WriteUnconfirmed`.

Follow `Library::createChildNotebook`: the zero client ID, the retry key from QML, and an authorize lambda that rechecks the current mutation library and `!syncFolderReadOnly()`. Before a trash, read the item with `readTrashItem` to get the etag for `ifMatch`. Undo calls restore with the same kind and ID, `parent = nullopt` and the trash result's etag. Map every `WriteStatus` to translated text, in the style of the `tr()` messages in `src/LibraryCreates.cpp`. Include a specific message for `RestoreParentUnavailable` and `StaleRevision`.

Expose a read-only predicate that tells QML whether the active library supports trash. It is true for a writable sync folder or a service library, and false for fixture, Scratchpad and read-only libraries.

### Subtree inspection

**Objective**: Give the confirmation dialog the real counts, and give disabled items a reason.

An asynchronous Q_INVOKABLE inspection takes kind and ID. It reads the tree with `readTrashTree`, collects `FaristolTrashTree::liveSubtree`, and counts notebooks (excluding the root) and notes. It checks each member with `FaristolTrashTree::writable` and returns the first blocking reason as translated text. For a notebook on a backend without a complete trash inventory (Clipper), it returns the contract refusal as the reason without reading the tree. The result is delivered by a signal keyed by request ID. A stale result for an earlier request is ignored.

### QML trash flow

**Objective**: One pair of functions, `win.trashNote(note)` and `win.trashNotebook(book)`, used by every entry point.

- `trashNote`: when a draft for that note is open, run the existing discard-draft dialog first, with a new follow-up flag next to `quitting` and `disconnecting`. Then call the trash method with no dialog.
- `trashNotebook`: open the confirmation dialog, start the inspection, and show a busy state until counts arrive. Title `Move “Foo” to Trash?`. The body states the counts, for example `Its 2 notebooks and 14 notes move to the Trash with it. You can restore them from Joplin's Trash.`, and omits the count sentence for an empty notebook. Buttons: **Move to Trash** (`user-trash` through `win.themedIcon`, destructive styling that does not rely on red alone) and **Cancel**, which is the default and the Escape action. If the inspection returns a blocking reason, show the reason inline and disable **Move to Trash**.
- Results with the "unconfirmed" flag retry with the same retry key. Errors show in a `K.InlineMessage` error with the reason (the `Alert`/`problemBanner` pattern). Add every new dialog to the shortcut disable lists.

### Undo notification and announcements

**Objective**: Recovery for routine trash without a confirmation dialog.

Add a `K.InlineMessage` with an **Undo** `K.Action`. Show `Moved “Bar” to Trash` for a note and the same text for a notebook. It stays visible long enough for a keyboard user to reach the action, and has a keyboard path to Undo. Focus the action one frame later, as `focusFileProblem()` in `ImportWizard.qml` does. A new trash replaces the previous Undo. Undo runs restore for that action's `{kind, id, etag}` only. Announce results through `src/Announcer.qml`, for example "Moved Foo and 16 items to Trash". Undo failures show the error InlineMessage.

### Entry points

**Objective**: Every place from the issue table reaches the same two functions.

- `coverMenu` (notebook header button and shelf cover right-click / Menu key): separator, then **Move Notebook to Trash…**.
- `NotebookTree.qml` `contextMenu`: separator, then **Move to Trash…** for the right-clicked row. Add a signal for it. Relax the `openContextMenu` guard so the menu opens when only trash is allowed.
- A new shared note context menu for the sidebar `toc` note rows, the shelf "Notes" list rows and the reader's note: **Open in Joplin** (when `canOpenInJoplin`), separator, **Move to Trash**. It opens on right-click and on Menu / Shift+F10 on the focused row. In the reader, it must not break text selection in `ReadOnlyText`.
- Toolbar: a new overflow ("More") menu at the end of the `actions` Flow, holding **Move to Trash** for the open note. Hide it in the Scratchpad, which keeps **Delete note…**.
- Delete key (`StandardKey.Delete`) on a focused note row, tree notebook or shelf cover. It is inert while editing. A notebook opens the same dialog.

Shared states: hide every trash item when the library does not support trash or the window is in the Scratchpad. Disable while `pending`. Disable with a tooltip reason, without hiding, for conflict copies, locked or unsupported notes, and Clipper notebooks. Model rows can supply the note-level reason. The notebook-level reason comes from the inspection.

### Navigation and state cleanup

**Objective**: The user is never left on a trashed item.

UI-initiated trash records where the user was before the call, and overrides the `onApiNoteChanged` behaviour that sets `win.current` to the trashed row.
- If the open note was trashed: open the next note in the list, else the previous one, else the notebook overview.
- If the open notebook or one of its ancestors was trashed: go to the nearest live parent, else the shelf.
- Clear `lastReadId`/`resumePrefs` and search results that point at trashed items.
- Return focus to the list or tree row at the same position.

Undo restores the items through the existing model updates. It does not reopen the previous view.

### Interrupted operation recovery

**Objective**: An interrupted desktop trash recovers the same way as an API-initiated one.

In session, a `WriteUnconfirmed` result retries with the same retry key. Across restarts, pending desktop trash requests (kind, ID, retry key, trash or restore) are persisted per library in `Settings`, following the `pendingDeletePrefs` pattern. They are removed on a definite result. When the library opens with pending entries, Faristol retries each with its stored key, so the journal in `src/ApiCreateJournal.*` finishes or rolls back the batch. The outcome is shown in an InlineMessage. A half-trashed subtree is never left without a message.

### Tests

**Objective**: Prove the acceptance criteria on both backends and in the UI.

- C++ QtTest in a target that links `faristol-desktop-library` (see `librarycovertest.cpp`). Use the backend fixtures from `tests/apicreatetest.cpp` (`HttpsLibraryFixture`, `addLibraryBackendRows`) and `tests/clipperfixture.h`. Cover: note trash and restore on the sync folder and Clipper; nested notebook trash, inspection counts and restore on the sync folder; Clipper notebook refusal and its inspection reason; `ifMatch` from `readTrashItem`; status-to-reason mapping; a same-key retry after an interruption.
- QML tests based on `tests/tst_sync_folder.qml`: each entry point; a note without a dialog; the notebook dialog with counts, Cancel as default and Escape; Undo after the notebook dialog; the Delete key in each list; editing blocks trash or runs the discard flow; navigation and focus after the open note or notebook is trashed; Resume and search cleanup. Read-only hiding in `tests/tst_read_only.qml`.
- Register new suites in `tests/CMakeLists.txt` with `add_test`, the ENVIRONMENT list and the "Binding loop detected" `FAIL_REGULAR_EXPRESSION`. Remember that offscreen `StandardKey` values differ from KDE's.

## Risk Considerations and Mitigation Strategies

<details>
<summary>Technical Risks</summary>

- **Clipper notebook trash is refused by contract**: the issue asks for a Clipper nested-notebook test, but the backend returns `PermissionDenied`.
    - **Mitigation**: disable the action with the contract reason as a tooltip, and test the refusal and the disabled state instead of a successful trash.
- **Etag mismatch**: `ifMatch` must equal the etag of the `readTrashItem` row. Any other source gives `StaleRevision`.
    - **Mitigation**: always read the item in the wrapper immediately before the request. Test it on both backends.
- **One blocked note fails the whole notebook trash**.
    - **Mitigation**: the inspection reports the first blocking reason, and the dialog disables **Move to Trash** with that reason.
- **Slow trees on Clipper**: several full-tree reads per request.
    - **Mitigation**: busy state in the dialog, disable entry points while `pending`, and never block the UI thread.
- **`onApiNoteChanged` and the new navigation compete**.
    - **Mitigation**: the UI trash flow records its target before the request and applies its navigation after the result. Test it in QML.
</details>

<details>
<summary>Implementation Risks</summary>

- **`Main.qml` size and shortcut interactions**: new dialogs and menus can conflict with existing shortcuts and focus handling.
    - **Mitigation**: add new dialogs to the shortcut disable lists, follow the existing `notebookCreate` dialog pattern, and wait for restored focus in tests.
- **Delete key in text fields**: a list-level Delete shortcut could steal Delete from the editor or the search field.
    - **Mitigation**: bind Delete on the list, tree and cover items, not as a window shortcut. Make it inert while editing. Test it in the editor and in search.
- **Delete already has a meaning in the cover picker**: README.md says Delete removes an imported image in the cover picker.
    - **Mitigation**: keep the cover picker's Delete handling unchanged, and make sure that a shelf-cover Delete never fires while the picker is open. Test both.
- **Restart recovery replays a stale request**.
    - **Mitigation**: retry only with the stored key against the same library identity, and remove the entry on any definite result.
</details>

<details>
<summary>Quality Risks</summary>

- **Accessibility regressions**: text that shows and clears in the same event-loop turn is never announced.
    - **Mitigation**: use `Announcer.qml` only, keep the Undo message visible long enough, and cover it in `tst_announcements.qml`-style checks.
- **Theme compliance**: destructive styling that relies on hard-coded red.
    - **Mitigation**: use KDE theme colours and icons only, and pair colour with the `user-trash` icon and explicit wording.
</details>

## Success Criteria

### Primary Success Criteria

1. A user can move a note or a notebook to the Trash from every entry point in the issue table: cover menu, notebook tree menu, note-row menu (sidebar, shelf Notes list, reader), toolbar overflow, and the Delete key.
2. A note goes to the Trash with no dialog. A notebook asks for confirmation and states the number of notebooks and notes that move with it.
3. Undo restores exactly what that action trashed. Items that were already in the trash stay there.
4. The items show in Joplin's Trash with `deleted_time` set, and Joplin can restore them after sync. Faristol never deletes an item file.
5. Trash items are hidden in read-only libraries, fixtures and the Scratchpad, disabled while pending, and disabled with a tooltip reason when the item cannot be trashed.
6. After a trash, the UI never shows a trashed note or notebook, and Resume and search contain no trashed items.
7. `ctest --preset dev`, QML lint and clang-format (`packaging/ci/check.sh`) pass.

## Self Validation

1. Run `cmake --preset dev && cmake --build --preset dev --parallel && ctest --preset dev --output-on-failure`. Confirm that the new C++ and QML suites run and pass, and that no "Binding loop detected" failure occurs.
2. Run `packaging/ci/check.sh` and confirm that QML lint and clang-format pass.
3. Copy a sync-folder fixture to a temporary directory. Launch Faristol on it under the headless sway session (`WAYLAND_DISPLAY=wayland-headless`) and take screenshots of each entry point: cover menu, tree menu, note-row menu, reader menu, toolbar overflow menu, and the notebook confirmation dialog with counts.
4. Trash a note in the running app. Then inspect the note's `.md` file in the temporary sync folder and confirm that the file still exists and that `deleted_time` is non-zero. Click **Undo** and confirm that `deleted_time` is `0` again.
5. Trash a nested notebook. Confirm that every member file in the subtree has a non-zero `deleted_time`, and that the journal records one batch. Undo it and confirm that only the members of that batch are restored, and that an item trashed earlier stays trashed.
6. Open a read-only library and the Scratchpad and take screenshots that show no trash items. Open a Clipper library through the Clipper fixture and confirm with a screenshot that the notebook trash item is disabled with a tooltip reason.
7. Press Delete in the note editor and in the search field and confirm that text deletion still works and nothing is trashed.

## Documentation

- **README.md**: add end-user text next to the cover instructions (around README:15). Describe **Move to Trash** for notes and notebooks, the entry points, the Delete key, Undo, the notebook confirmation, recovery from Joplin's Trash, and that Clipper libraries cannot trash notebooks.
- **docs/api/**: no contract change. Add one sentence to `docs/api/README.md` §"Trash and restore" saying that the desktop UI uses the same pipeline and journal, if the section describes callers.
- **CHANGELOG.md**: generated by the release tooling (`chore(release)` commits). Do not edit it by hand.
- **AGENTS.md**: no update needed. The plan adds no new build, test or style convention. If the implementation finds a non-obvious gotcha (for example the `ifMatch` source or the offscreen `StandardKey` difference), record it in the kenkeep knowledge base, not in AGENTS.md.

## Resource Requirements

### Development Skills

- Qt 6 C++ (QObject signals, Q_INVOKABLE, asynchronous callbacks on the owner thread) and the existing `LibraryOperations` / `LibrarySource` abstractions.
- QML with Qt Quick Controls and Kirigami (`K.InlineMessage`, `K.Action`, menus, dialogs, focus and keyboard handling).
- QtTest and Qt Quick Test with the project's connected-test harness.
- KDE HIG for destructive actions, status messages and accessibility.

### Technical Infrastructure

- CMake dev preset, `ctest`, QML lint and clang-format through `packaging/ci/check.sh`.
- The existing sync-folder and Clipper test fixtures.
- The headless sway compositor for manual screenshots.

## Integration Strategy

The desktop wrapper uses the same `LibraryOperations` instance and mutation queue as the HTTPS API, so desktop and API trash serialise against each other and against saves. Model updates (`notebookModel`, `noteModel`, `SearchIndex`) already propagate to the shelf, the tree, the sidebar and search through existing bindings. The plan adds only UI-side navigation and Resume cleanup on top of them.

## Notes

- Out of scope: permanent delete, Empty trash, a Trash view inside Faristol, Clipper notebook trash, and HTTPS API contract changes.
- The line numbers in the work order are approximate. For example, `pendingDeletePrefs` is at `src/Main.qml:180`, not `:155`. Locate symbols by name.
- Write Conventional Commits with no co-author trailers, AI attribution or ticket IDs (AGENTS.md).
- Execution decision: the work order asks both to focus the Undo action and to return focus to the list row. These conflict. Focus returns to the row, as in Dolphin, so repeated Delete presses keep working. Undo has the keyboard path Ctrl+Z (`StandardKey.Undo`) while the Undo message shows, and Tab still reaches the Undo button.

## Task Dependencies

```mermaid
graph TD
    001[Task 01: Desktop trash wrapper on Library] --> 002[Task 02: C++ tests for the wrapper]
    001 --> 003[Task 03: QML trash flow, dialog, Undo]
    002 --> 003
    003 --> 004[Task 04: Navigation and cleanup]
    004 --> 005[Task 05: Entry points and states]
    005 --> 006[Task 06: QML trash tests]
    005 --> 007[Task 07: README docs]
```

Task 03 depends on task 02 because both build in the same `build/dev` directory, and the wrapper must be proven before the UI relies on it. The graph has no cycles.

## Execution Blueprint

**Validation Gates:**
- Reference: `.ai/strikethroo/config/hooks/POST_PHASE.md`

### ✅ Phase 1: Backend wrapper
**Parallel Tasks:**
- ✔️ Task 01: Desktop trash wrapper on Library

### ✅ Phase 2: Backend tests
**Parallel Tasks:**
- ✔️ Task 02: C++ tests for the desktop trash wrapper (depends on: 01)

### ✅ Phase 3: QML trash flow
**Parallel Tasks:**
- ✔️ Task 03: QML trash flow: trashNote, trashNotebook, dialog, Undo, errors, recovery (depends on: 01, 02)

### ✅ Phase 4: Navigation
**Parallel Tasks:**
- ✔️ Task 04: Navigation and state cleanup after a trash (depends on: 03)

### ✅ Phase 5: Entry points
**Parallel Tasks:**
- ✔️ Task 05: Trash entry points and their states (depends on: 04)

### ✅ Phase 6: Tests and docs
**Parallel Tasks:**
- ✔️ Task 06: QML tests for trash in the UI (depends on: 05)
- ✔️ Task 07: Document Move to Trash in the README (depends on: 05)

### Post-phase Actions

### Execution Summary
- Total Phases: 6
- Total Tasks: 7

## Execution Summary

**Status**: ✅ Completed Successfully
**Completed Date**: 2026-12-07

### Results
- `Library` exposes the shared trash pipeline to QML: `moveToTrash`, `restoreFromTrash`, `inspectTrash`, `canTrash`, `notebookTrashRefusal`, and the `trashRevisionRead`, `trashFinished` and `trashInspected` signals (`src/LibraryDesktopTrash.cpp`). It is not a second implementation.
- The window has `trashNote` and `trashNotebook`, the notebook confirmation dialog with counts, the Undo message (button and Ctrl+Z), error messages, Announcer output, a same-key retry, and pending requests that persist per library and resume after a restart.
- After a trash, the window opens the next note, the previous note, the overview, the nearest live parent or the shelf. It clears Resume and search results and returns focus to the row.
- Entry points: the cover and notebook header menu, the notebook tree menu, a note menu (sidebar rows, shelf Notes rows, reader), a toolbar **More actions** menu, and the Delete key on note rows, tree notebooks and shelf covers. The items are hidden where Faristol cannot write and are disabled with a reason where an item cannot move.
- Tests: `faristol.headless-desktop-trash` (C++, sync folder and Clipper), `faristol.trash` (QML, 30 test functions) and new cases in `faristol.read-only`. The README documents the feature.
- Evidence: the build passes. `all_qmllint` reports 0 warnings, `qmllint tests/*.qml` exits 0, and `clang-format --dry-run --Werror` over every C++ file is clean. The targeted suites pass after each phase (last run: trash, read-only, headless-desktop-trash and cover-override, 4/4). The baseline before the change was 34/34. The user asked not to run the full suite during development, so CI runs it.

### Noteworthy Events
- The host has no Qt6HttpServer, and the rootless `faristol-ci` Docker image cannot write to the checkout. The build used the local Qt6HttpServer/WebSockets SDK and OpenSSL headers through extra CMake cache arguments.
- A same-key retry after a trash re-reads the item and sends another `ifMatch`. The journal then answers `IdempotencyKeyReused`. Fix: `Library` keeps the first revision per request, emits it as `trashRevisionRead`, and accepts it back in `moveToTrash`. The UI stores it with the pending key. A C++ test proves the replay after a restart.
- The work order asks both to focus the Undo action and to return focus to the row. Focus returns to the row, and Undo is on Ctrl+Z and Tab (see Notes).
- Task 6 added no code: tasks 4 and 5 had already put every listed scenario in `tests/tst_trash.qml`. Its task file maps each criterion to a test.
- The Clipper notebook refusal text was duplicated in QML. It now comes from `Library::notebookTrashRefusal`.
- Self Validation screenshots were taken through the offscreen QML test harness. The headless sway session has no input-injection tool to open menus. The file-level checks (`deleted_time`, batch-only restore, Delete in the editor and search) are test assertions.
- Code review gate result: {"kind":"skipped","reason":"review-disabled","detail":"Code review is disabled. Set code_review.enabled to true in config/config.yaml or select Enable code review in Customize to opt in.","action":"continue","codeReview":"Skipped; Code review is disabled. Set code_review.enabled to true in config/config.yaml or select Enable code review in Customize to opt in."}. No findings to act on.

### Necessary follow-ups
- The reader's note menu opens only over the note content, not over the empty space below a short note.
- A note's trash reason is computed in QML from row fields, with the same rules as `FaristolTrashTree::writable`. The backend still refuses on its own, and the error message shows its reason.
- `Library::trashRevisions` keeps one entry per confirmed request for the session.
