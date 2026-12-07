---
id: 5
group: "move-tests"
dependencies: [3, 4]
status: "completed"
created: 2026-12-07
skills:
  - qml-quicktest
  - technical-writing
complexity_score: 6
complexity_notes: "Several UI paths in one suite plus a harness helper; the README paragraph is a small adjacent deliverable merged here."
---
# QML tests for Move and the README paragraph

## Objective
Cover each move UI path in a new QuickTest suite, extend the read-only suite, and document the feature in the README.

## Skills Required
QML QuickTest with the project harness; end-user documentation.

## Acceptance Criteria
- [x] New `tests/tst_move.qml` (modeled on `tests/tst_trash.qml`, disposable sync folders) registered as `faristol.move` in `tests/CMakeLists.txt`, in the same property lists as `faristol.trash` including the binding-loop `FAIL_REGULAR_EXPRESSION`.
- [x] It covers: **Move…** in each `noteMenu` entry point (sidebar, shelf, reader) and in the toolbar overflow, directly before **Move to Trash**; OK disabled on the current notebook and enabled on another; OK moves the note (file `parent_id` changes) and the open note stays open in the destination; Cancel changes nothing; a tree drop moves the note; a drop on the current notebook and a drop while editing are refused; the highlight shows and clears; a failed write shows the error and leaves the note.
- [x] Drops use `fixture.dragMimeData`. If the harness `sendDrag` reports only `Qt.CopyAction`, add a helper in `tests/connectedtest.cpp` that reports the accepted action, or assert by side effects.
- [x] `tests/tst_read_only.qml` checks that **Move…** follows the trash item's hidden or disabled state for a read-only folder and the sample library.
- [x] README.md has a short paragraph next to the Move to Trash text (~line 17) describing **Move…** and dragging a note onto a notebook in the tree.
- [x] `ctest --preset dev -R 'move|trash|read-only' --output-on-failure` passes; `qmllint` on the changed test files exits 0; `clang-format --dry-run --Werror tests/connectedtest.cpp` prints nothing.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Files: `tests/tst_move.qml`, `tests/tst_read_only.qml`, `tests/CMakeLists.txt`, possibly `tests/connectedtest.cpp`, `README.md`.

## Input Dependencies
Tasks 3 and 4.

## Output Artifacts
Passing QML suites and the README paragraph.

## Implementation Notes
<details>
<summary>Detailed guidance</summary>

Test philosophy: write a few tests, mostly integration. Write tests for custom logic, critical workflows, edge cases and error conditions in core functionality, and integration points. Do not write tests for third-party or framework behaviour, simple CRUD, trivial getters and setters, or obvious functionality. Combine related scenarios; favour integration and critical-path coverage over per-method unit tests.

- QML `Drag` never reaches a `DropArea` under QuickTest offscreen (kenkeep); use `fixture.dragMimeData`.
- Fixture and Scratchpad libraries return `supportsApiWrites() == false`; use disposable sync folders.
- Use `waitForPolish` where the trash suite does.
- To force a failed write, make the destination unwritable between opening the dialog and pressing OK, or use the approach `tst_trash.qml` uses for its error test.
- Keep the README text short, plain and user-facing.
</details>
