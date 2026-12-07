---
id: 6
group: "qml-trash-ui"
dependencies: [5]
status: "pending"
created: 2026-12-07
skills:
  - qml-testing
complexity_score: 6
complexity_notes: "Many UI scenarios, but one suite built on the existing sync-folder harness."
---
# QML tests for trash in the UI

## Objective
Prove the UI acceptance criteria with a Qt Quick Test suite on a sync-folder fixture, plus read-only hiding.

## Skills Required
Qt Quick Test with the project's connected-test harness.

## Acceptance Criteria
- [ ] New `tests/tst_trash.qml` (based on `tests/tst_sync_folder.qml`) registered in `tests/CMakeLists.txt`: `add_test(NAME faristol.trash ...)`, added to the `ENVIRONMENT` list and to the `FAIL_REGULAR_EXPRESSION "Binding loop detected"` list.
- [ ] Covers: each entry point (cover menu, tree menu, note-row menu in sidebar and shelf list, reader menu, toolbar overflow); a note goes to the trash without a dialog and shows `trashUndo`; the notebook dialog shows the counts, Cancel is the default and Escape closes it without trashing; Undo after the notebook dialog restores the subtree (files have `deleted_time: 0` again); the Delete key in the note list, tree and shelf; editing with a changed draft opens the discard dialog first and nothing is trashed on Cancel; navigation after trashing the open note (next note opens) and the open notebook (parent or shelf); `lastReadId` is cleared.
- [ ] `tests/tst_read_only.qml` checks that trash items are hidden (or absent) in a read-only library; the Scratchpad test (or tst_trash) checks they are hidden in the Scratchpad.
- [ ] `ctest --preset dev -R "faristol.trash|faristol.read-only" --output-on-failure` passes, and `/usr/lib/qt6/bin/qmllint tests/tst_trash.qml tests/tst_read_only.qml` has no warnings.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Harness: `faristol-connected-tests` (tests/connectedtest.cpp). Copy the sync-folder fixture to a temporary directory as `tst_sync_folder.qml` does.
- Read `.ai/kenkeep/nodes/qml-testing/index.md` and its leaves first.

## Input Dependencies
Tasks 3, 4 and 5 (objectNames listed there).

## Output Artifacts
A passing `faristol.trash` suite and updated `faristol.read-only` suite.

## Implementation Notes
<details>
<summary>Detailed guidance</summary>

Test philosophy ("write a few tests, mostly integration"):
- Write tests for custom business logic, critical workflows, edge cases and error conditions in core functionality, and integration points.
- Do not write tests for third-party/framework behaviour, simple CRUD without custom logic, trivial getters/setters, or obvious functionality.
- Combine related scenarios into few test functions; favour integration and critical paths.

- Build/test natively with the orchestrator's env file.
- Offscreen `StandardKey` values can differ from KDE's; send `Qt.Key_Delete` and check it matches `StandardKey.Delete` in that platform, or skip with a clear message if not.
- Wait for restored focus and for menus to close (`tryCompare`) before the next step.
- Read the item `.md` files in the temporary sync folder to check `deleted_time`.
- If a test reveals a bug in tasks 3–5, fix the production code (root cause), not the test.
</details>
