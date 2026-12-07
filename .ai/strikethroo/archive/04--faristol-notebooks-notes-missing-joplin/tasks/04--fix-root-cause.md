---
id: 4
group: "fix"
dependencies: [1, 2, 3]
status: "completed"
created: 2026-12-06
skills:
  - cpp-qt
  - joplin-sync-format
complexity_score: 5
complexity_notes: "The layer is known only after tasks 1-3. The task is the smallest change at that layer, or a recorded no-op."
---
# Fix the root cause, or record that there is no Faristol defect

## Objective
Correct the Faristol defect that tasks 1-3 expose, at the layer where it lives, with the smallest change that makes the failing step pass. If no task found a defect, make no code change, except a UX change when the evidence shows that a collapsed parent hid the new notebook.

## Skills Required
- `cpp-qt`: Qt 6 C++ and QML in `src/`.
- `joplin-sync-format`: the sync item format and delta rules.

## Acceptance Criteria
- [ ] The `## Result` section of this file names the root cause with evidence (paths to the snapshot, mtimes and Joplin log from tasks 2/3), or states "No Faristol defect found" with the evidence that every build passed.
- [ ] When a fix is made: a test that fails before the fix and passes after it exists (task 1's test, or a new one); `cmake --build --preset dev && ctest --preset dev` passes in full; the failing round trip from task 2 or 3 is run again and passes, including the note-in-existing-notebook step.
- [ ] No Joplin delta behavior change, no delete or rename of existing item files, no Flatpak `--filesystem` permission unless task 3 proved the portal path is the cause (then the reason is recorded here).
- [ ] When no fix is made, `git diff` shows no change under `src/`.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Candidate layers: notebook serialization in `src/SyncFolderSource.cpp` (`newFolderContent`, `storePlannedItem`, `commitItem`, `replaceFile`), the create path in `src/LibraryCreates.cpp` and `src/Library.cpp`, the folder path for the Flatpak build, the write confirmation in `commitItem`, or the notebook tree in `src/Main.qml`.

## Input Dependencies
- Task 1 test results, task 2 and task 3 `## Result` sections and evidence directories.

## Output Artifacts
- Code fix and test (if any), and the `## Result` section in this file.

## Implementation Notes
<details>

Test philosophy: "write a few tests, mostly integration". Write tests for custom logic, critical workflows, edge cases and integration points. Do not test framework functionality, simple CRUD, trivial getters, or obvious behavior. Combine related scenarios.

1. Read the `## Result` sections of tasks 1, 2 and 3.
2. If all passed and no evidence shows a nested-notebook misread, write "No Faristol defect found" with the evidence summary and stop.
3. Otherwise follow RED → GREEN → REFACTOR: make the failing test fail for the right reason, fix, run `ctest --preset dev` in full, then re-run the failing round trip with the task 2/3 harness.
4. Keep the existing note-create round trip working (`test_createsANewNote` unchanged).
</details>

## Result

**No Faristol defect found.** No code change. Every check of the reported flow passed with the current code. There is no failing step to fix, so this task adds no test (pre-task hook: no production code, so no RED step). Task 1's test stays as the regression guard.

Evidence directory: `E=/tmp/claude-1000/-home-e0ipso--t3-worktrees-faristol-t3-280aba4e-fff451255c44f081/ca3f6085-66d5-4765-bc87-10f0af59dfdd/scratchpad`.

- Task 1: `test_createsANewChildNotebookAndANoteInIt` (`tests/tst_sync_folder.qml:632`) passes on unchanged code. The full suite passed, 33 of 33 (task 1 `## Result`).
- Task 2, dev build `9f7a468`: Joplin 3.7.24 log `BasicDelta (enhanced) … "older":0,"newer":2,"equal":10`, `createLocal: 2`, `Total folders: 3`, `Total notes: 6`. `On file`: 0. `Missing required property`: 0. Evidence: `$E/task2/joplin-log/log-final-sync-section.txt`, `$E/task2/checks-after-sync.txt`, snapshot with mtimes `$E/task2/snapshots/03-after-faristol-note-before-joplin-sync/listing.txt`, Data API `$E/task2/data-api/`, sidebar `$E/task2/screenshots/12-joplin-after-sync.png` and `13-joplin-child-notebook-note.png`.
- Task 3, Flatpak bundle through the document portal: the same counts, 0 `On file`, 0 `Missing required property`. The app's portal view and the real folder had the same bytes and mtimes. Evidence: `$E/task3/joplin-log/log-final-sync-section.txt`, `$E/task3/checks-after-sync.txt`, `$E/task3/snapshots/03-after-faristol-note-before-joplin-sync/app-view-vs-real.txt`, `$E/task3/data-api/`, `$E/task3/screenshots/14-joplin-after-sync.png` and `15-joplin-child-notebook-note.png`.
- The release builds use the same write path: `git log v0.1.0..HEAD -- src/SyncFolderSource.cpp src/LibraryCreates.cpp src/Library.cpp src/ApiCreateJournal.cpp` is empty, and `git log v0.2.0..HEAD -- src/` is empty. All three tags contain `6c28358` (notebook creation).

### The six candidate causes

| # | Candidate | Status | Reason |
| --- | --- | --- | --- |
| 1 | Faristol wrote to a folder that Joplin does not sync | Excluded for the Flatpak portal path. Open for a copy or a third-party-synced folder. | Task 3 wrote through the portal into the real folder (`app-view-vs-real.txt`). A portal URI outside `/run/user/<uid>/doc` makes Faristol show an error and write nothing (`$E/task3/screenshots/04-portal-uri-refused.png`). That is a visible failure, not a silent loss. A different folder, a copy, or a folder that Syncthing, Nextcloud or Dropbox syncs between machines was not tested. Needs the folder path that Faristol shows and Joplin's `sync.2.path`. |
| 2 | Joplin had not finished a sync, or logged an error | Open | One sync was enough in both runs. The reporter's Joplin log is unknown. Needs the log lines for the new ids and confirmation that a sync completed. |
| 3 | The new notebook is under a collapsed parent | Not excluded, weak | In both runs the parent showed expanded with the child under it (screenshots 12 and 14). That proves only the default. The harness did no expand action (`grep -i 'collaps\|expand'` in `$E/task2/scripts` and `$E/task3/scripts`: no match). The parent had no child before the sync. In the Joplin 3.7.24 bundle (`app.asar` from the AppImage with SHA-256 `64d544b8…3777584`), the collapse state is the setting `collapsedFolderIds: {value: [], type: Array, public: false}`. It is a local Joplin setting, not a sync item. A parent that the reporter collapsed earlier can hide the child. "All notes" still lists the note, so this cause does not explain a missing note well. **A Faristol-side change cannot help.** Faristol cannot write Joplin's `collapsedFolderIds`, and the Faristol tree in `src/Main.qml` is not where the reporter looked. So no UX change. Needs: did the reporter look under the parent and in "All notes"? |
| 4 | An older Joplin with the classic delta, plus clock or mtime skew | Excluded for Joplin 3.7.24 on the File system target. Open for other versions or targets. | In the 3.7.24 bundle, `enableEnhancedBasicDeltaAlgorithm()` returns true when `sync.target` is `filesystem` (also `docs/research/joplin-filesystem-sync.md:85`). In the enhanced branch, a file whose id has no local item does `u.newer++` and is fetched, whatever its mtime. The classic branch skips a file when `updated_time < context.timestamp`. That can hide a new file only when Faristol's clock is behind the clock of the Joplin machine, for example a folder shared between machines. In both runs the Faristol mtimes were later than the delta timestamp. Needs the Joplin version and the sync target. |
| 5 | A defect in the notebook file or the note-in-new-notebook path | Excluded | Task 1's test passes. Joplin 3.7.24 created both items from the dev build and the Flatpak build, with 0 parse errors. The keys, the key order and the file endings match Joplin's own files (`$E/task2/file-comparison.txt`, `$E/task3/file-comparison.txt`). The released builds have the same write path (see the `git log` result above). |
| 6 | A failed create that the reporter did not see | Open, not reproduced | In both runs Faristol showed "Notebook created" and "Saved", and the files were in Joplin's folder. Needs: what did Faristol show after each step, and does Faristol show the notebook and note after a restart? |

### Acceptance criteria

- No fix was made, so no new failing test, no round-trip rerun, no Joplin delta change, no file delete or rename, and no Flatpak `--filesystem` permission.
- `git diff --stat -- src/` gives no output, and `git diff -- src/ | wc -l` gives 0. `git status --short` lists only this task file. The open candidates 1, 2, 3, 4 and 6 go to the reporter questions in task 5.
