---
id: 4
group: "qml-tests"
dependencies: [3]
status: "completed"
created: 2026-12-06
skills:
  - qml-testing
complexity_score: 5
---
# Test the picker in the configure QML suite

## Objective
Update `tests/tst_configure.qml` for the picker API and add a nested-library test that covers the tree behavior through the grant dialog.

## Skills Required
Qt Quick Test with the connected test harness.

## Acceptance Criteria
- [ ] `test_apiServerControlsAndLibraryConfirmation` uses the picker: accessible name "Notebook scope", `count` matches shown rows (1 for the one-notebook fixture), Down then `currentValue === notebookId`, OK enabled, stored grant root unchanged.
- [ ] New test with a nested fixture library (at least: two top-level notebooks, a child and a grandchild, a duplicate title in two branches, an orphan with a missing parent) that checks: only top-level rows at first (create flow); expand/collapse with the mouse on the expander and with Right/Left; Home/End; subtree highlight of the selection's descendants; the path label; duplicate titles told apart by the path; edit mode reveals the stored notebook's path and shows the pinned "All notebooks" row, which stores an empty root; the create flow has no All row; the "Library access" summary shows the path.
- [ ] `ctest --preset dev -R faristol.configure` passes with no "Binding loop detected" (run inside the `faristol-ci` image).

## Technical Requirements
- `tests/tst_configure.qml`; harness helpers `apiLibrary()`, `fixture.makeSyncFolder`, `fixture.writeSyncFile`, `apiFixture.createApiSettingsFixture()`.
- Read kenkeep `qml-testing` leaves: wait for polish before clicks; `tryVerify` with fresh reads for reassigned arrays.

## Input Dependencies
Tasks 1-3.

## Output Artifacts
Updated and new QML tests.

## Implementation Notes
<details>

Test philosophy: "write a few tests, mostly integration". Test custom logic, critical workflows, edge cases and integration points. Do not test framework behavior, trivial getters or obvious functionality. Combine related scenarios into one test function.

- Add a helper that writes several notebooks into one sync folder: `fixture.writeSyncFile(folder, id + ".md", `${title}\n\nid: ${id}\nparent_id: ${parent}\ntype_: 2`)`.
- Open the API Server dialog the same way as the existing test (configure shortcut → `apiServerSettings` → `apiUseCurrentLibrary`). The server does not need to start to create a client, only a selected library (`valid` requires `selectedLibrary`). Check how the existing test creates a client; `apiCreateClient` must be enabled.
- Find rows with `findChild(picker, ...)` or by reading the picker's `shown` property; prefer reading model properties (`picker.count`, `picker.shown`) plus one or two real clicks on an expander (`notebookScopeExpander`) with `mouseClick` after `waitForPolish(win)`.
- The picker's list gets focus via `picker.forceActiveFocus(Qt.TabFocusReason)`; then use `keyClick(Qt.Key_Down)` etc.
- Fixture IDs: 32 hex chars, distinct per notebook.
- MCP dialog QML test: optional; there is no harness hook to start a pending consent. Skip it unless it fits without production changes.
</details>
