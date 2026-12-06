---
id: 1
group: "regression-tests"
dependencies: []
status: "completed"
created: 2026-12-06
skills:
  - qml-testing
  - joplin-sync-format
complexity_score: 4
---
# Regression tests for the notebook file and a note in a new notebook

## Objective
Add tests that fix the contract for the item file that Faristol writes for a new child notebook, and for a note created inside a notebook made in the same session.

## Skills Required
- `qml-testing`: Faristol's QML test harness (`tests/tst_sync_folder.qml`, the `fixture` helpers).
- `joplin-sync-format`: the Joplin File system sync item format in `docs/research/joplin-filesystem-sync.md`.

## Acceptance Criteria
- [ ] A new test in `tests/tst_sync_folder.qml` creates a child notebook through the library API used by the New notebook action and asserts: the file is `<id>.md` in the folder root; the id is 32 lower-case hex characters and equals the `id` property; the property keys and their order equal the Folder key list in `docs/research/joplin-filesystem-sync.md`; the file ends with `type_: 2` and no final newline; `parent_id` is the parent id; `created_time`, `updated_time`, `user_created_time` and `user_updated_time` use `YYYY-MM-DDTHH:mm:ss.SSSZ`; the file mtime is not older than the time before the write; `temp/` is empty.
- [ ] The same test (or a second one) creates a note inside that new notebook and asserts that the note's `parent_id` equals the new notebook id, the file ends with `type_: 1` and no newline, the 31 note keys are in order, the time format is correct, and `temp/` is empty. After a reload, both items are listed and the note body loads.
- [ ] `test_createsANewNote` stays unchanged.
- [ ] `cmake --build --preset dev && ctest --preset dev -R sync_folder --output-on-failure` exits 0. Record the output.
- [ ] If a new assertion fails on the current code, do not weaken it. Mark the task `failed`, record the failing assertion and output in this file, and stop. That failure is a root-cause candidate for task 4.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Qt Quick Test, existing helpers `fixture.readSyncFile`, `fixture.syncFolderSnapshot`, `properties()`, `property()`, `modified()`, `tempEntries()`, `richFolder()`, `load()`, `reload()`, `loaded()`.
- The notebook create entry point: `Library::createChildNotebook` (`src/Library.cpp`), which the `notebookCreate` dialog in `src/Main.qml` calls. Find how existing tests call it (for example `verifyNewNotebook`, `test_notebookWriteRefusalCanBeRetried`) and reuse that path and its signals.
- C++ (`tests/apicreatetest.cpp`) only if the QML test cannot reach a case. Do not add C++ tests otherwise.

## Input Dependencies
None.

## Output Artifacts
- New test function(s) in `tests/tst_sync_folder.qml`.
- The ctest result, for the phase verification.

## Implementation Notes
<details>

Test philosophy: "write a few tests, mostly integration".
- Write tests for custom business logic, critical user workflows and data transformations, edge cases in core functionality, integration points, complex validation.
- Do not write tests for third-party library or framework functionality, simple CRUD without custom logic, trivial getters/setters, or obvious functionality that would break immediately.
- Combine related scenarios into one test. Favor integration and critical-path coverage.

Steps:
1. Read `.ai/kenkeep/ENTRY.md`, then `.ai/kenkeep/nodes/qml-testing/index.md` and `.ai/kenkeep/nodes/joplin-sync/index.md` and the leaves they point to that apply.
2. Read `tests/tst_sync_folder.qml` lines ~420-630 (helpers and `test_createsANewNote`) and ~1425-1520 (`test_creationActionsTargetTheirNotebook`, `verifyNewNotebook`, `test_notebookWriteRefusalCanBeRetried`).
3. Read the Folder key list in `docs/research/joplin-filesystem-sync.md` (around lines 240-260) and `newFolderContent` in `src/SyncFolderSource.cpp` (~L185-205). The expected key order is: `id, created_time, updated_time, user_created_time, user_updated_time, encryption_cipher_text, encryption_applied, parent_id, is_shared, share_id, master_key_id, icon, user_data, deleted_time, type_`. Confirm it against the research doc; the doc is the contract.
4. Add `test_createsANewChildNotebookAndANoteInIt` (name may differ) next to `test_createsANewNote`. Take `const before = Date.now()` before the create. Use `modified(path, id + ".md")` for the mtime and assert `>= before` (allow for file system mtime resolution by flooring `before` to the second if the snapshot gives second precision; check what `syncFolderSnapshot` returns).
5. Create the note with `lib.saveNote(<newNotebookId>, {}, {title: ..., body: ...})` as `test_createsANewNote` does.
6. Build and run: `cmake --preset dev` (only if not configured), `cmake --build --preset dev`, `ctest --preset dev -R sync_folder --output-on-failure`. Use the test name filter that `ctest -N --preset dev` lists for this file.
7. Commit nothing; the orchestrator commits per phase.
</details>

## Result

Status: completed. Every new assertion passes on the current code (HEAD 9f7a468), so the item files and the note-in-new-notebook path in this test are not the cause of issue #11.

Changes, all in `tests/tst_sync_folder.qml`:
- Line 55: `SignalSpy { id: notebookCreates; ... signalName: "notebookCreateFinished" }`, cleared in `init()` (line 69).
- Line 632: `test_createsANewChildNotebookAndANoteInIt()`. `test_createsANewNote` is unchanged.

What the test asserts:
- It calls `lib.createChildNotebook(travel, "Fresh child", "")`, the call that the `notebookCreate` dialog in `src/Main.qml` makes. `notebookCreateFinished` gives the request ID, an empty reason and `unconfirmed == false`.
- Exactly one new root `<id>.md` file appears. The id is 32 lower-case hex characters, equals the `id` property, and is in `lib.notebooks` with title "Fresh child" and `parent_id` travel.
- The file starts with `Fresh child\n\nid: <id>\n` and ends with `type_: 2` and no final newline. The 15 property keys are in the Folder order from `docs/research/joplin-filesystem-sync.md`. `parent_id` is the parent id.
- `created_time`, `updated_time`, `user_created_time` and `user_updated_time` match `YYYY-MM-DDTHH:mm:ss.SSSZ` and are not older than `Date.now()` before the create.
- The file mtime is not older than the start of the second before the create. The kernel stamps files with a coarse clock, so the bound is floored to the second.
- `temp/` is empty.
- `lib.saveNote(<new id>, {}, {title, body})` gives one save and no failure. The note file starts with title, body, `id:`, ends with `type_: 1` and no newline, has the 31 note keys in order, has `parent_id` equal to the new notebook id and four times in the correct format. `temp/` is empty.
- After `reload()`: no failures, the notebook is listed with `parent_id` travel, the note is listed with `parent_id` the new notebook id, and `loaded(noteId).body` equals the body.

Environment: the host has no Qt6HttpServer, so `cmake --preset dev` fails on the host (exit 1, "Failed to find required Qt component \"HttpServer\""). The build and tests ran in the existing `faristol-ci` image (`packaging/ci/kubuntu.Dockerfile`) with the worktree mounted at the same path. Docker here is rootless, so the container ran as root with `--cap-drop DAC_OVERRIDE --cap-drop DAC_READ_SEARCH --cap-drop FOWNER`; this makes the read-only and failed-write tests see normal file permissions, as the CI non-root user does.

Commands and output:
- `cmake --preset dev && cmake --build --preset dev --parallel $(nproc)` in the container: exit 0, `[100%] Built target faristol`.
- `/usr/lib/qt6/bin/qmllint tests/tst_sync_folder.qml`: exit 0.
- `ctest --preset dev -R "^faristol\.sync-folder$" --output-on-failure`: exit 0.
  - `1/1 Test #18: faristol.sync-folder .............   Passed   66.12 sec`
  - `100% tests passed, 0 tests failed out of 1`
  - With `-V`: `PASS   : faristol_connected::SyncFolder::test_createsANewChildNotebookAndANoteInIt()` and `Totals: 54 passed, 0 failed, 0 skipped, 0 blacklisted, 60278ms`.
- `CTEST_PARALLEL_LEVEL=2 ctest --preset dev`: exit 0.
  - `100% tests passed, 0 tests failed out of 33`
  - `Total Test time (real) = 369.51 sec`
