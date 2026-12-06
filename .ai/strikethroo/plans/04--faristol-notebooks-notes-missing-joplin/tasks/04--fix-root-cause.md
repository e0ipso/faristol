---
id: 4
group: "fix"
dependencies: [1, 2, 3]
status: "pending"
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
