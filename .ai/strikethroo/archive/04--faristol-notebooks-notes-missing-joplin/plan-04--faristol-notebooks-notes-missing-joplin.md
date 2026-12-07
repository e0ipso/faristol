---
id: 4
summary: "Reproduce and fix notebooks and notes created in Faristol that do not appear in Joplin Desktop"
created: 2026-12-06
---

# Plan: Faristol Notebooks and Notes Missing in Joplin

## Original Work Order

> Fix GitHub issue #11 "Fix notebooks and notes created in Faristol not appearing in Joplin" (https://github.com/e0ipso/faristol/issues/11, labels category::bug, priority::major).
>
> Objective: a child notebook created in Faristol inside a Joplin File system sync folder, and a note created inside that new notebook, appear in Joplin Desktop with their title and body after Joplin syncs the same folder. Find the real root cause through a reproduction, fix it if it is a Faristol defect, and add regression tests.
>
> Reported behavior: the reporter opened a Joplin sync folder in Faristol (Choose sync folder…), created a new notebook, created a note in it with content, then opened Joplin Desktop on the same sync folder. Neither the notebook nor the note was there. The issue states the cause is not investigated.
>
> Context from research (verified):
> - The "folder" library source is SyncFolderSource (src/Library.h:147, src/Library.cpp:656-664). Faristol can create only child notebooks: Main.qml notebookCreate dialog (~L4491-4580) -> Library::createChildNotebook (src/Library.cpp:724) -> createFromApi (src/LibraryCreates.cpp) -> SyncFolderSource::writePlannedCreate/storePlannedItem (src/SyncFolderSource.cpp:1137-1183) -> newFolderContent (L185-205) -> commitItem (L1351-1394) -> replaceFile (temp/ then std::filesystem::rename, sets mtime to max(now, previous+1000)). Notes: writeNote -> createNote (L1256) -> newNoteContent (L1741-1783). Plan ids come from QUuid Id128 in src/ApiCreateJournal.cpp:105.
> - Static review found no format defect: the folder key order matches what Joplin 3.7.24 writes (docs/research/joplin-filesystem-sync.md ~L248-250), no final newline, ISO UTC times with ms. commitItem confirms by reading the file back from Faristol's own path, so a "Notebook created" message does not prove that Joplin's folder got the file.
> - docs/research/joplin-sync-folder-round-trip.md verified only a new note in an existing Joplin-made notebook (build e513602a). Notebook creation came later (commit 6c28358, "make API creates safe to retry") and was never tested against real Joplin, nor was a note inside a Faristol-made notebook.
> - Test gaps: tests/tst_sync_folder.qml test_creationActionsTargetTheirNotebook (~L1425) asserts only the row and the parent_id; test_createsANewNote (~L587-627) asserts the note keys, ending, time format and empty temp/. No test asserts the notebook file's keys, order, ending, time format or mtime, and no test creates a note inside a notebook made in the same session. apicreatetest.cpp (~L427-430) asserts only status and count.
> - Candidate causes, ranked: (1) Faristol wrote to a different folder than Joplin syncs, for example the Flatpak build reaching the folder through the document portal (packaging/flatpak/com.canpicasoft.faristol.json grants no --filesystem), a copy, or a third-party-synced folder; (2) Joplin had not finished a sync, or it logged an error; (3) the new notebook is nested under its parent and looked missing (a UX misread); (4) an older Joplin with the classic delta plus clock or mtime skew; (5) an untested defect in the notebook file or the note-in-new-notebook path; (6) a failed create that the reporter missed.
>
> Scope in:
> - A reproduction with real Joplin Desktop 3.7.24 in the offline Bubblewrap sandbox (.ai/kenkeep/nodes/joplin-sync/practice-run-joplin-desktop-offline-in-bubblewrap.md; procedure in docs/research/joplin-sync-folder-round-trip.md): create a child notebook in Faristol, add a note in it, sync Joplin, and capture the item files, mtimes and Joplin's sync log. Run it with the dev build. If the dev build passes, also run it with the Flatpak bundle through the document portal, because the Flatpak release is the newest shipping path.
> - A fix for the root cause that the reproduction finds, at the layer where it lives.
> - Regression tests in tests/tst_sync_folder.qml (and C++ tests where they fit): the notebook file's keys and order, no final newline, the time format, mtime advanced, temp/ empty; and a note created inside a notebook made in the same session, with the right parent_id.
> - Record the result in docs/research/joplin-sync-folder-round-trip.md, and update docs/research/joplin-filesystem-sync.md or the kenkeep joplin-sync nodes if a new rule is found.
> - If the reproduction passes in every build, keep the tests and the research record. Make a UX change only if the evidence shows a nested-notebook misread, for example expand or select the new notebook's parent path.
>
> Scope out: top-level (root) notebook creation, changes to Joplin's delta behavior, Flatpak permission changes unless the reproduction proves them the cause, and any use of the user's real sync folder or Joplin profile.
>
> Constraints: follow AGENTS.md. Use only a disposable Joplin profile or a loopback fixture. Never delete or rename existing item files in a sync folder. Keep the existing note-create round trip working. Use Conventional Commits with no co-author trailers, AI attribution or Sift ticket IDs. Build and test with the CMake dev preset in README.md.
>
> Success criteria: the root cause is identified with evidence (files, mtimes, Joplin log). Joplin 3.7.24 shows the Faristol-made notebook under its parent, with the note and its body, after one sync. The new regression tests pass, and the full test suite passes with the dev preset.
>
> Assumptions for open questions (the reporter's Faristol build, Joplin version, sync path and Joplin log are unknown): do not block on them. The reproduction covers both the dev build and the Flatpak build. If no reproduction fails, the plan records that result and lists the questions for the reporter in a comment draft. It does not post the comment.

## Plan Clarifications

An orchestrating agent, not a person, supplied this work order, so no one was available to answer questions interactively. The table records how each open point is handled. A reviewer must confirm these points before task generation.

| Question | Handling |
| --- | --- |
| Which Faristol build, Joplin version and sync path did the reporter use? What does the Joplin log say? | Unknown. The work order says not to block on them. The reproduction covers the dev build and the Flatpak bundle. If neither fails, a comment draft asks the reporter. |
| Is backwards compatibility required? | No public interface, setting or file format is planned to change. If the fix changes what Faristol writes to a sync folder, it must stay readable by Joplin 3.7.24 and by Faristol releases that read the same folder. Confirm at review. |
| Does the plan post anything to the issue? | No. The comment draft stays in the plan directory. |

## Executive Summary

A user created a child notebook and a note inside it in Faristol, in a Joplin File system sync folder, and neither item appeared in Joplin Desktop. A static review of the write path found no format defect. The notebook and note files match what Joplin 3.7.24 writes. But Faristol's notebook creation came after the only real-Joplin round trip, so no one has checked it against Joplin. Also, Faristol confirms a write by reading the file back from its own path, so a success message does not prove that Joplin's folder got the file.

This plan finds the root cause before it changes code. First, it adds regression tests that fix the contract for the notebook file and for a note in a new notebook. Then it runs a sandboxed round trip with real Joplin Desktop 3.7.24, first with the dev build and then with the Flatpak bundle through the document portal. The evidence decides the fix. When the evidence shows no Faristol defect, the plan records the result and drafts the questions for the reporter.

With this approach, the fix goes to the layer that actually fails and is not a guess. The new tests stop a future change from breaking the notebook format, which no test covers now.

## Context

### Current State vs Target State

| Current State | Target State | Why? |
| --- | --- | --- |
| No test asserts the notebook item file (keys, order, no final newline, time format, mtime, empty `temp/`). | QML tests assert all of these for a notebook made in Faristol. | Joplin skips a malformed item without a visible error. The notebook format has no guard. |
| No test creates a note inside a notebook made in the same session. | A test creates a notebook, then a note in it, and checks the note's `parent_id` and file. | This is the exact flow in the report. |
| Notebook creation was never checked against real Joplin. | A recorded Bubblewrap round trip shows Joplin 3.7.24 reading a Faristol notebook and its note, or shows the failure with evidence. | Static review cannot prove what Joplin accepts. |
| The Flatpak bundle's access to the sync folder was never tested against Joplin. | A round trip covers the Flatpak bundle through the document portal, if the dev build passes. | The Flatpak manifest grants no file system access, so the portal path differs from the dev build. This is the most likely cause. |
| The issue's cause is unknown. | The cause is named with evidence and fixed, or the questions for the reporter are drafted. | The issue is priority::major. |

### Background

- The "folder" library source is `SyncFolderSource` (`src/Library.h:147`, `src/Library.cpp:656-664`). Faristol makes only child notebooks: the `notebookCreate` dialog in `src/Main.qml` calls `Library::createChildNotebook` (`src/Library.cpp:724`), which requires a non-empty parent.
- The notebook write path: `createFromApi` (`src/LibraryCreates.cpp`) → `SyncFolderSource::writePlannedCreate` and `storePlannedItem` (`src/SyncFolderSource.cpp:1137-1183`) → `newFolderContent` (L185-205) → `commitItem` (L1351-1394) → `replaceFile`, which writes in `temp/` and moves the file with `std::filesystem::rename`. The note path: `writeNote` → `createNote` (L1256) → `newNoteContent` (L1741-1783).
- Plan ids are 32 lower-case hex characters from `QUuid::toString(QUuid::Id128)` (`src/ApiCreateJournal.cpp:105`).
- The format contract is `docs/research/joplin-filesystem-sync.md`. The kenkeep joplin-sync nodes record two rules: Joplin applies a file only when its `updated_time` is newer, and Joplin skips a file that ends with a newline.
- `docs/research/joplin-sync-folder-round-trip.md` verified a new note in an existing Joplin notebook with build `e513602a`. Notebook creation came in `6c28358` ("make API creates safe to retry"), which is later than `e513602a`.
- The Flatpak manifest (`packaging/flatpak/com.canpicasoft.faristol.json`) has no `--filesystem` permission. The sandboxed app reaches a chosen folder only through the document portal.
- Faristol creates only child notebooks, so Joplin shows a new notebook under its parent. A collapsed parent can hide it.

## Architectural Approach

The plan has four stages. Tests come first, so that the reproduction and any fix have a fixed contract. The reproduction then decides which fix stage runs.

```mermaid
flowchart TD
    A[Regression tests for notebook file and note in new notebook] --> B[Round trip: dev build + Joplin 3.7.24]
    B -- fails --> F[Fix root cause in Faristol]
    B -- passes --> C[Round trip: Flatpak bundle via document portal]
    C -- fails --> F
    C -- passes --> D[Record result; draft reporter questions; UX change only if evidence shows nested-notebook misread]
    F --> E[Re-run round trip and full test suite]
    D --> G[Update research record and kenkeep nodes]
    E --> G
```

### Regression Tests

**Objective**: Fix the contract for the files that a notebook create and a note-in-new-notebook create write.

Add tests in `tests/tst_sync_folder.qml` near `test_creationActionsTargetTheirNotebook` and `test_createsANewNote`. Use the existing fixture helpers (`fixture.readSyncFile`, `property()`, `properties()`, `tempEntries()`, `syncFolderSnapshot`).

- A notebook made with the New notebook action: the file is `<id>.md` in the root, the id is 32 hex characters and equals the `id` property, the keys and their order equal the Folder key list in the research doc, `type_` is 2 and is the last characters with no final newline, `parent_id` is the parent's id, the four time properties use the `YYYY-MM-DDTHH:mm:ss.SSSZ` UTC format, the file mtime is not older than the write, and `temp/` is empty.
- A note created inside that same new notebook: the note's `parent_id` equals the new notebook's id, and the note file passes the checks that `test_createsANewNote` already makes.

Add a C++ assertion in `tests/apicreatetest.cpp` only where the QML test cannot reach the case. If a new test fails, that failure is the root cause, and the fix stage follows.

### Sandboxed Round Trip with Joplin Desktop

**Objective**: Get evidence of what Joplin 3.7.24 does with a notebook and a note that Faristol creates.

Follow `practice-run-joplin-desktop-offline-in-bubblewrap.md` and the setup in `joplin-sync-folder-round-trip.md`: a new Joplin profile, `sync.target` 2, a new empty sync folder, `sync.interval` 0, the offline Bubblewrap sandbox, and the Data API for fixtures. Use the official Joplin 3.7.24 AppImage and check its SHA-256 against the published digest.

1. Create a parent notebook in Joplin and sync.
2. Open the folder in Faristol. Create a child notebook, open it, create a note with a title and two body paragraphs, and save.
3. Before the Joplin sync, keep a snapshot of the folder: file list, mtimes, SHA-256 and the new item files.
4. Sync Joplin. Keep the Joplin sync log and the counts it reports. Read the notebook tree and the note through the Data API.
5. Run this first with the dev build. If Joplin shows both items, run it again with the Flatpak bundle from `packaging/flatpak/build.sh` and choose the sync folder through the file dialog, so that the app uses the document portal. Record the path that Faristol shows for the folder.

Keep the evidence outside the checkout. Delete the sandbox, profile and folders after the run.

### Root-Cause Fix

**Objective**: Correct the Faristol defect that the tests or the reproduction expose, at the layer where it lives.

Possible layers are the notebook serialization in `SyncFolderSource`, the create path in `LibraryCreates` or `Library`, the folder path that the Flatpak build resolves, or the write confirmation in `commitItem`. Choose the smallest change that makes the failing step pass. Do not change Joplin's delta behavior and do not delete or rename existing item files. Do not add a Flatpak `--filesystem` permission unless the reproduction proves that the portal path is the cause. If it does, record the reason in the plan's task. After the fix, run the failing round trip again and the full test suite.

When no Faristol defect exists, skip this stage. Make a UX change, such as expanding the parent of a new notebook in the tree, only if the evidence shows that a collapsed parent hides the new notebook.

### Record and Reporter Questions

**Objective**: Keep the result available for the next change and for the reporter.

Add a section to `docs/research/joplin-sync-folder-round-trip.md` with the build revisions, the steps, the results table and the Joplin log summary. If the run finds a new Joplin rule, add it to `docs/research/joplin-filesystem-sync.md` and to a kenkeep joplin-sync node. If no run fails, write a comment draft in this plan's directory with the questions for the reporter: the Faristol build (Flatpak, package or dev), the folder path Faristol shows, the Joplin version and its `sync.2.path`, whether a sync finished, the Joplin log lines for the new ids, and whether they looked under the parent notebook. Do not post the comment.

## Risk Considerations and Mitigation Strategies

<details>
<summary>Technical Risks</summary>

- **The document portal does not run inside the Bubblewrap sandbox**: the Flatpak round trip needs `xdg-desktop-portal` and the document portal on the sandbox's D-Bus session.
    - **Mitigation**: Start the portal services inside the sandbox's session bus. If that is not possible, run the Flatpak check in a disposable user session on the same machine with a new Joplin profile and folder, and record the difference.
- **Joplin syncs on its own about 15 seconds after a change**: this can mix the steps.
    - **Mitigation**: Take the folder snapshot directly after the Faristol save, and read the counts from the Joplin log, not from the order of clicks.
- **The reproduction passes in every build**: the cause can be outside the code.
    - **Mitigation**: Keep the tests and the record, and use the reporter comment draft. Do not invent a code fix.
</details>

<details>
<summary>Implementation Risks</summary>

- **A fix changes the file that a note create writes**: this can break the round trip that already passes.
    - **Mitigation**: Keep `test_createsANewNote` unchanged, and run the note-in-existing-notebook step again in the round trip after the fix.
- **Data loss in a real sync folder**: a wrong write spreads to every client.
    - **Mitigation**: Use only disposable profiles and folders, as AGENTS.md requires. Never point a test at the user's folder.
</details>

## Success Criteria

### Primary Success Criteria

1. The root cause of issue #11 is named with evidence: the folder snapshot, the mtimes and the Joplin sync log. Or the record shows that no Faristol build fails, and the reporter comment draft exists.
2. In the sandboxed round trip, Joplin 3.7.24 shows the notebook made in Faristol under its parent, with the note and its body, after one sync, for every build that the plan tested.
3. The new tests for the notebook file and for a note in a new notebook pass, and `ctest --preset dev` passes in full.

## Self Validation

After all tasks are complete, do these steps:

1. Run `cmake --preset dev`, `cmake --build --preset dev` and `ctest --preset dev`. Confirm that every test passes, including the new notebook-file and note-in-new-notebook tests. Run the new tests one time against the code before the fix, if a fix was made, and confirm that they fail.
2. In the offline Bubblewrap sandbox with a new Joplin 3.7.24 profile and an empty sync folder, run the round trip with the final dev build. Use the Joplin Data API (`GET /folders` and `GET /notes/<id>?fields=title,body,parent_id`) to confirm that the new notebook has the right `parent_id` and that the note has the typed title and body.
3. In the same run, list `temp/` and confirm it is empty. Read the last bytes of the new item files and confirm that each ends with `type_: 2` or `type_: 1` and has no newline.
4. Search the Joplin log for `On file` and `Missing required property` and confirm there are none for the new ids.
5. If a Flatpak run was part of the plan, run step 2 again with the Flatpak bundle and the file dialog.
6. Confirm with `git status` that no file outside the planned source, test and documentation changes was modified, and that no evidence files are in the checkout.

## Documentation

Does this plan need to update the documentation, or AGENTS.md? It updates documentation, not AGENTS.md.

- `docs/research/joplin-sync-folder-round-trip.md`: add the notebook-and-note round trip and its results.
- `docs/research/joplin-filesystem-sync.md` and the kenkeep joplin-sync nodes: update only if the run finds a new rule.
- AGENTS.md and README.md need no change. The plan adds no new build step, setting or user-visible feature.

## Resource Requirements

### Development Skills

- Qt 6 C++ and QML, and the Faristol sync-folder source and its QML test harness.
- The Joplin File system sync format and delta rules.
- Bubblewrap sandboxing, Xvfb, D-Bus sessions, the Joplin DevTools protocol, and Flatpak with the document portal.

### Technical Infrastructure

- The CMake dev preset toolchain from README.md.
- The official Joplin Desktop 3.7.24 AppImage, checked by SHA-256.
- `bwrap`, Xvfb, KWin, a D-Bus session and AT-SPI tools (`docs/tools/orca-check/atspi.py`), as in the earlier round trip.
- `flatpak-builder` with the KDE 6.11 SDK and `packaging/flatpak/build.sh` for the Flatpak bundle, plus `xdg-desktop-portal`.

## Notes

- Top-level notebook creation stays out of scope.
- The issue stays open. This plan does not post to the issue, close it or change its labels.

## Task Dependencies

```mermaid
graph TD
    001[Task 001: Regression tests] --> 004[Task 004: Fix root cause]
    002[Task 002: Round trip, dev build] --> 003[Task 003: Round trip, Flatpak portal]
    002 --> 004
    003 --> 004
    002 --> 005[Task 005: Record results]
    003 --> 005
    004 --> 005
```

## Execution Blueprint

**Validation Gates:**
- Reference: `/config/hooks/POST_PHASE.md`

### ✅ Phase 1: Tests and dev-build reproduction
**Parallel Tasks:**
- ✔️ Task 001: Regression tests for the notebook file and a note in a new notebook
- ✔️ Task 002: Round trip with the dev build and Joplin Desktop 3.7.24

### ✅ Phase 2: Flatpak reproduction
**Parallel Tasks:**
- ✔️ Task 003: Round trip with the Flatpak bundle through the document portal (depends on: 002)

### ✅ Phase 3: Fix
**Parallel Tasks:**
- ✔️ Task 004: Fix the root cause, or record that there is no Faristol defect (depends on: 001, 002, 003)

### ✅ Phase 4: Record
**Parallel Tasks:**
- ✔️ Task 005: Record the round-trip results and draft the reporter questions (depends on: 002, 003, 004)

### Post-phase Actions

### Execution Summary
- Total Phases: 4
- Total Tasks: 5

## Execution Summary

**Status**: ✅ Completed Successfully
**Completed Date**: 2026-12-06

### Results
- Issue #11 did not reproduce. With the dev build (`9f7a468`) and with the Flatpak bundle (`308ba1f`, same app code) through the document portal, Joplin Desktop 3.7.24 created the child notebook under its parent and the note with its title and body after one sync (`createLocal: 2`, no `On file` or `Missing required property` lines).
- New regression test `test_createsANewChildNotebookAndANoteInIt` in `tests/tst_sync_folder.qml`. It checks the notebook item file (keys and order, no final newline, time format, mtime, empty `temp/`) and a note created in that notebook in the same session. It passes on unchanged code.
- No source change: no Faristol defect was found (task 4).
- `docs/research/joplin-sync-folder-round-trip.md` has a new section for this run. `reporter-comment-draft.md` in this plan directory has the questions for the reporter. It was not posted.
- `ctest --preset dev` (in the `faristol-ci` container): 33 of 33 tests passed. `qmllint tests/tst_sync_folder.qml`: exit 0.

### Noteworthy Events
- Code review gate result: `{"kind":"skipped","reason":"review-disabled","detail":"Code review is disabled. Set code_review.enabled to true in config/config.yaml or select Enable code review in Customize to opt in.","action":"continue","codeReview":"Skipped; Code review is disabled. Set code_review.enabled to true in config/config.yaml or select Enable code review in Customize to opt in."}`. No findings existed, so none were acted on or ignored.
- `cmake --preset dev` fails on the host because Qt HTTP Server is missing. Tests ran in the `faristol-ci` image with `DAC_OVERRIDE`, `DAC_READ_SEARCH` and `FOWNER` dropped. The round-trip dev build used extracted SDK copies.
- Inside Bubblewrap, `dbus-daemon` needed `<apparmor mode="disabled"/>` and no service activation. The portal FUSE mount does not work in Bubblewrap on this host, so the Flatpak app ran outside it with a private bus, portal, runtime directory and Xvfb. The portal returned a path under the private runtime directory, and the harness wrote the in-sandbox `/run/user/1000/doc/<id>/sync` path into Faristol's settings.
- Joplin 3.7.24 always uses the enhanced basic delta for the File system target. A file with an unknown id is always fetched, so mtime or clock skew cannot hide a new item in that version. This was already recorded, so no new rule was added.

### Necessary follow-ups
- Post the reporter questions (`reporter-comment-draft.md`) on issue #11 after a person checks the Joplin menu names in it.
- Open candidates that need the reporter's input: a different or third-party-synced folder, an unfinished Joplin sync, an older Joplin or another sync target with clock skew, a collapsed parent in Joplin, a failed create that was not seen.
