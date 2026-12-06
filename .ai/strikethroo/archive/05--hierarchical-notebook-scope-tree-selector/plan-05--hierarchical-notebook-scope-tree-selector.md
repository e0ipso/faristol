---
id: 5
summary: "Replace the flat Notebook scope ComboBox in the API grant and MCP consent dialogs with one shared hierarchical tree picker"
created: 2026-12-06
---

# Plan: Hierarchical Notebook Scope Tree Selector

## Original Work Order

> Work order for GitHub issue #8 "Use a hierarchical tree for the Notebook scope selector" (https://github.com/e0ipso/faristol/issues/8, labels priority::normal, category::feature).
>
> Objective: Replace the flat Notebook scope ComboBox in the API client grant dialog (src/ApiServerPage.qml, objectName "apiNotebookScope") and the MCP consent dialog (src/Main.qml, objectName "mcpNotebookScope") with one shared hierarchical tree picker that shows the library's parent-child structure, makes clear that a scope includes subnotebooks, and shows the full path of the selection so duplicate titles no longer need an ID suffix.
>
> Scope (in):
> - Extend FaristolApiHost::notebooks() (src/FaristolApiHost.cpp:211-233, Q_PROPERTY in src/FaristolApiHost.h:24) to return depth-first rows with siblings sorted by localeAwareCompare. Each row keeps `value` and `text` and adds `depth`, `parent` and `path`. Notebooks with a missing parent go to the top level. Notebooks in a parent_id cycle must still be listed (promote unreached notebooks to the top level); do not drop them. Data comes from m_library.notebooks()->rows() ({id, parent_id, title}).
> - One new shared QML component registered in QML_FILES in src/CMakeLists.txt:114-138. Build it on src/NotebookTreeRows.js (visibleRows) and the ImportWizard notebook-picker logic (src/ImportWizard.qml:25-45, 94-170, 456-570: insideNotebook, setNotebookExpanded, moveNotebook, treeKey, framed ScrollView/ListView, themed expander and folder icons). Behavior: starts collapsed below the top level and expands the path to the current selection; expand/collapse per notebook with children; highlights the selected subtree; shows the selection path (reuse the app's existing " › " separator from Main.qml:661); keyboard Up/Down/Left/Right (RTL-aware)/Home/End; Down with no selection picks the first row; Accessible.name "Notebook scope"; exposes a currentValue/currentIndex-compatible API so the dialogs' OK gating (ApiServerPage.qml:413, Main.qml:4857) and onAccepted readers keep working; bounded scrolling height, because the grant dialog sits inside the height-capped API Server dialog (Main.qml:4812-4815, clipping from commit 082057f).
> - In edit mode, the grant dialog offers "All notebooks" (empty root = library-wide grant). Show it as a pinned first row above the tree, highlighted as covering everything. Keep the "-" sentinel meaning "no selection". The create flow keeps no "All notebooks" option (PRD.md:135).
> - Keep live updates in the MCP dialog (bound to notebooks) and the snapshot-on-open behavior in the grant dialog. Rebuilding rows must keep expansion and selection, and clear the selection when the selected notebook is deleted.
> - Swap the component into both dialogs, keeping the objectNames apiNotebookScope and mcpNotebookScope on the component.
> - Optional: show the path instead of the raw ID in the "Library access" summary (ApiServerPage.qml:283-298, "Notebook subtree %1").
> - Tests: update tests/tst_configure.qml:205-245 (currently asserts count === 1, Down then currentValue === notebookId, OK enabled, grant root) to the new API, and add a nested fixture covering collapse/expand, initial reveal of the selection path, path label and duplicate titles. Add a C++ unit test for row building in FaristolApiHost, including orphans, cycles and sibling sorting. MCP dialog QML test coverage is optional; there is no harness hook for a pending MCP consent today (tests/connectedtest.cpp:1657-1695).
> - Docs: update docs/api/connection-setup.md:22 and, if wording is affected, docs/api/README.md:19.
>
> Scope (out): a search/filter field; changing grant semantics or orphan API visibility (FaristolApiAccess.cpp:35-48); refactoring ImportWizard or NotebookTree onto the new component; emoji labels; adding "All notebooks" to the create flow.
>
> Context and constraints: Qt >= 6.10, KF6 Kirigami. Follow AGENTS.md: colors, focus indicators, icons and sizing come from the KDE theme (K.Theme, K.Units, themed icon names). QML JS engine limits: no flat/flatMap, matchAll, lookbehind, \p{}; .pragma library scripts cannot see QML enums. Read the kenkeep branches qml-ui, qml-testing and accessibility before implementing. Tests run offscreen at 800x800 with org.kde.desktop style; faristol.configure fails on binding loops; QML tests load product QML from ../src, but C++ changes need a rebuild. Keep both dialogs as C.Dialog. Choose the Accessible roles deliberately (NotebookTree uses Tree/TreeItem; ImportWizard uses List/ListItem); prefer Tree/TreeItem for a hierarchical picker. Build and test with the CMake dev preset in README.md. Commits follow Conventional Commits without co-author trailers or AI attribution.
>
> Success criteria: both dialogs show the same tree component; hierarchy, sorting, initial collapse and reveal, subtree highlight and path label work; keyboard navigation and "Notebook scope" accessible name work; grant create/edit (including "All notebooks" in edit mode) and MCP consent produce the same backend calls as before; orphan and cycle notebooks remain selectable; the full test suite passes with the updated and new tests; docs are updated.

## Plan Clarifications

| Question | Answer |
| --- | --- |
| How does "All notebooks" (empty root, library-wide grant, edit mode only) appear in the tree? | A pinned first row above the tree, highlighted as covering everything. |
| Is backwards compatibility needed for the QML-only `notebooks` property shape (new `depth`/`parent`/`path` fields, no "(id)" suffix on duplicate titles)? | No. It is an internal QML property. Change it and update every caller and test. |
| Does the "Library access" summary ("Notebook subtree <id>") show the notebook path instead of the raw ID? | Yes, include it. |
| Is the proposed scope approved? | Yes. |

## Executive Summary

Both Notebook scope selectors are flat ComboBoxes sorted by title. A library with many or nested notebooks hides where each notebook sits, and duplicate titles get a raw ID suffix. A grant covers the selected notebook and all of its subnotebooks, but the control does not show this. This plan replaces both selectors with one shared QML tree picker and changes the backend data so it carries the hierarchy.

The approach reuses existing parts. `src/NotebookTreeRows.js` already turns depth-first rows into visible rows with expansion state, and the ImportWizard notebook step already has the selection, subtree, expand/collapse and keyboard logic of a tree picker inside a dialog. `FaristolApiHost::notebooks()` gets a new row order (depth-first, siblings sorted by title) and new fields, so the QML side only renders and navigates. The component keeps a `currentValue`/`currentIndex` interface, so each dialog changes only in a few lines.

When the work is done, users see the hierarchy, can expand and collapse it, see the selected subtree highlighted and see the full path of the selection. The "Library access" summary shows the path in place of the raw ID. Keyboard users and screen readers keep the "Notebook scope" control.

## Context

### Current State vs Target State

| Current State | Target State | Why? |
| --- | --- | --- |
| `FaristolApiHost::notebooks()` returns flat `{value, text}` rows sorted by title. Duplicate titles get a "(id)" suffix. | Depth-first rows with siblings sorted by `localeAwareCompare`. Each row has `value`, `text` (plain title), `depth`, `parent` and `path`. | The tree needs the hierarchy, and the path takes over from the ID suffix to tell duplicate titles apart. |
| Notebooks whose parent is missing or that sit in a `parent_id` cycle show in the flat list. | They go to the top level of the tree and stay selectable. | No notebook that the user can select today may disappear. |
| `apiNotebookScope` and `mcpNotebookScope` are two separate ComboBoxes. | One shared tree picker component used in both dialogs, with the same objectNames. | One implementation, one behavior, and existing tests still find the controls. |
| The control does not show that a scope includes subnotebooks. | The selected notebook and its whole subtree are highlighted. | Users must understand what the grant exposes. |
| The selection shows only the title (with an ID suffix for duplicates). | A path label such as "Work › Projects › Faristol" shows the selection. | Location in the hierarchy tells same-titled notebooks apart. |
| In edit mode, "All notebooks" is the first ComboBox entry. | "All notebooks" is a pinned first row above the tree, highlighted as covering everything. | It has no natural place in the tree, and its meaning (whole library) must stay clear. |
| The "Library access" summary shows "Notebook subtree <raw id>". | It shows the notebook path. | Raw IDs mean nothing to users. |
| `docs/api/connection-setup.md` describes picking from a list. | The docs describe the tree. | The docs must match the UI. |

### Background

- **Data source:** `m_library.notebooks()->rows()` returns raw `LibraryModel` maps (`id`, `parent_id`, `title`, …) in source order (`src/LibraryModel.h:8-15`, `src/LibraryModel.cpp:103`). `notebooksChanged` fires on `LibraryModel::revisionChanged` and from `selectCurrentLibrary()`.
- **Grant dialog** (`src/ApiServerPage.qml:402-498`): `choices` is a copy of `host.notebooks` taken in `showFor()`. In edit mode it puts `{value: "", text: "All notebooks"}` first. `notebookId` starts as `client?.grant?.root ?? "-"`; `"-"` selects nothing. `valid` needs `currentIndex >= 0`. `onAccepted` reads `currentValue` and calls `host.createClient` or `host.setClientGrant`. The ComboBox binds `currentIndex` through `findIndex` and restores the binding in `onActivated` (kenkeep ComboBox practice).
- **MCP consent dialog** (`src/Main.qml:4829-4889`): the model is the live binding `win.faristolApiHost?.notebooks ?? []`. OK is enabled by `currentIndex >= 0`. `onAccepted` calls `resolveMcpConsent(currentValue ?? "")`. An empty ID means denial (`FaristolApiHost.cpp:129-134`), and there is no "All notebooks" option.
- **Backend validation does not change:** `makeGrant` accepts an empty ID (library-wide) or an existing ID, and `createClient` rejects an empty ID.
- **Prior art:** `src/NotebookTreeRows.js` (`visibleRows`); the ImportWizard picker (`src/ImportWizard.qml:25-45, 94-170, 456-570`, tested in `tests/tst_import.qml:964`); `src/NotebookTree.qml` (`revealCurrent()`, `Accessible.Tree`/`TreeItem`, theme focus ring); `Main.qml:651-661` (`lineage()`/`path()` with the `"  ›  "` separator). `Main.notebookTree()` drops notebooks in a cycle, so it is not the model to copy for cycle handling.
- **Tests:** `tests/tst_configure.qml:205-245` asserts `Accessible.name === "Notebook scope"`, `count === 1`, Down gives `currentValue === notebookId`, OK is enabled, and the stored grant has `root: notebookId`. No test covers `mcpNotebookScope`. The C++ tests that build a `FaristolApiHost` are in `tests/faristolapiservertest.cpp`.
- **Constraints:** Qt ≥ 6.10, KF6 Kirigami. Theme rules from AGENTS.md. QML JS engine limits (kenkeep `practice-qml-javascript-engine-limits`). `faristol.configure` fails on "Binding loop detected". The grant dialog sits inside the height-capped API Server dialog (`Main.qml:4812-4815`), which has clipped content since commit 082057f.
- **Existing behavior kept:** `visibleNotebookUsing` (`FaristolApiAccess.cpp:35-48`) gives orphan and cycle subtrees an empty API scope. This plan does not change that.

## Architectural Approach

```mermaid
flowchart LR
    LM[LibraryModel rows\nid, parent_id, title] --> NB[FaristolApiHost::notebooks\ndepth-first, sorted,\nvalue/text/depth/parent/path]
    NB -->|copy on open| GD[API grant dialog\nApiServerPage.qml]
    NB -->|live binding| MD[MCP consent dialog\nMain.qml]
    GD --> TP[Shared NotebookScopePicker.qml\nNotebookTreeRows.js]
    MD --> TP
    TP -->|currentValue / currentIndex| GD
    TP -->|currentValue / currentIndex| MD
    NB --> SUM[Library access summary\npath label]
```

### Backend Notebook Rows

**Objective**: Give QML the hierarchy, sorted, so the picker does no tree building of its own.

`FaristolApiHost::notebooks()` builds a child map from `parent_id`. A notebook whose parent ID is empty or not in the library is a top-level root. The function walks the roots depth-first and sorts the siblings at each level with `localeAwareCompare` on the title (ties broken by ID, so the order is stable). It keeps a visited set. After the walk, every notebook that was not reached (a member of a `parent_id` cycle) is promoted to the top level, and the walk runs again from it. With the visited set the walk always ends, and every notebook appears once.

Each row contains:
- `value`: the notebook ID (no change).
- `text`: the plain title, with no ID suffix.
- `depth`: 0 for a top-level row.
- `parent`: the parent ID in the tree as displayed (empty for top-level rows, promoted orphans and promoted cycle members).
- `path`: the titles from the top level down to this notebook, joined with the app's " › " separator.

The property name, the NOTIFY signal and the empty result when no library is selected stay the same. The plan does not keep the old shape (confirmed: no backwards compatibility needed).

### Shared Notebook Scope Picker Component

**Objective**: One tree picker that both dialogs use, with behavior that matches the issue.

A new QML file (for example `src/NotebookScopePicker.qml`) is added to `QML_FILES` in `src/CMakeLists.txt`. It takes the `notebooks` rows and an optional "All notebooks" row flag, and it exposes `currentValue`, `currentIndex`, a settable selected ID, and an `activated`-style signal for user changes. Its root item carries the `objectName` given by each dialog and `Accessible.name: "Notebook scope"`.

Behavior:
- **Rows:** `NotebookTreeRows.js` `visibleRows()` turns the rows and the expanded-ID set into visible rows with `hasChildren` and `expanded`. A row shows a themed expander and a folder icon, indented by `depth` × a `K.Units` step.
- **Initial state:** only the top level is expanded. When the selection is set (on open, or from `notebookId` in edit mode), the picker expands the path to the selected notebook, using the same idea as `NotebookTree.revealCurrent()`.
- **Pinned "All notebooks" row:** shown only when the dialog asks for it (grant dialog, edit mode). It sits above the tree rows, has the value `""`, and when selected, highlights every row as covered.
- **Subtree highlight:** the selected row uses the theme's selection colors. Its descendants (by depth order, as in ImportWizard `insideNotebook()`) get a lighter theme-derived highlight, so it is clear they are part of the scope.
- **Path label:** below the tree, a label shows the selected row's `path`, or "All notebooks", or nothing when there is no selection.
- **Keyboard:** Up/Down move the selection, and Down with no selection picks the first row. Home/End go to the first or last visible row. Right expands or moves to the first child; Left collapses or moves to the parent; both are mirrored for RTL. Collapsing the parent of the selection selects the parent, as in ImportWizard `setNotebookExpanded()`. The list sets `keyNavigationEnabled: false` and the picker handles the keys itself, as ImportWizard does.
- **Accessibility:** the list uses `Accessible.Tree` and the rows use `Accessible.TreeItem`, with `Accessible.selected` and "Expanded"/"Collapsed" state, as in `NotebookTree.qml`. The focus ring uses `K.Theme.focusColor`.
- **Size:** a framed `ScrollView` with a bounded height in grid units, so it scrolls inside the height-capped API Server dialog.
- **Data refresh:** when the rows change, the expanded set and the selection stay. If the selected ID is gone, the selection is cleared (`currentIndex` becomes -1).
- **Empty library:** the dialogs keep their own empty-state text; the picker shows no rows.

The picker uses only JS features that the QML engine supports, and it reads enums only from QML, not from the `.pragma library` script.

### Dialog Integration

**Objective**: Swap the picker into both dialogs with minimal change to their logic.

- **API grant dialog (`ApiServerPage.qml`):** replace `notebookBox` with the picker. `choices` stays a copy taken on open. In edit mode the picker shows the pinned "All notebooks" row instead of putting a fake entry in front of `choices`. `notebookId` and the `"-"` sentinel keep their meaning. `valid`, the focus rules on open, and `onAccepted` read the picker's `currentIndex`/`currentValue`, so `createClient` and `setClientGrant` get the same arguments as before.
- **MCP consent dialog (`Main.qml`):** replace `mcpNotebook` with the picker, bound live to `win.faristolApiHost?.notebooks ?? []`, with no "All notebooks" row. The OK gating and `resolveMcpConsent(currentValue ?? "")` stay the same. `Accessible.description` keeps the message text.
- Both dialogs stay `C.Dialog`, and both keep their objectNames on the picker.

### Library Access Summary Path

**Objective**: Show a readable scope in the client list.

The "Library access" summary (`ApiServerPage.qml:283-298`) shows "Notebook subtree <path>", with the path taken from the `notebooks` row whose `value` is the grant root. If no row matches (for example, the notebook was deleted), it falls back to the raw ID so that the grant is still visible.

### Tests

**Objective**: Prove the new behavior and keep existing coverage.

- **C++ (`tests/faristolapiservertest.cpp`):** test the row building with a fixture library that has nested notebooks, unsorted siblings, duplicate titles in different branches, a notebook whose parent is missing, and a two-notebook `parent_id` cycle. Assert the order, `depth`, `parent`, `path`, and that every notebook appears exactly once.
- **QML (`tests/tst_configure.qml`):** update `test_apiServerControlsAndLibraryConfirmation` to the picker's API (the accessible name, a row count that matches the visible rows, Down then `currentValue === notebookId`, OK enabled, stored grant root). Add a nested fixture test that covers: collapsed below the top level on open; reveal of the selection path in edit mode; expand/collapse with the mouse and with Left/Right; Home/End; subtree highlight; the path label; duplicate titles told apart by path; the pinned "All notebooks" row in edit mode only, which stores an empty root; and the path in the "Library access" summary.
- **MCP dialog:** the shared component is covered through the grant dialog. A QML test of the MCP dialog needs a harness hook that starts a pending consent, which does not exist. The executor adds such a test only if it fits the existing harness without production-code changes made only for tests; otherwise the C++ `resolveMcpConsent` test plus the shared-component test cover it.

## Risk Considerations and Mitigation Strategies

<details>
<summary>Technical Risks</summary>

- **Cycle handling drops or repeats notebooks**: a naive walk from the roots misses cycle members, and a naive promotion can loop.
    - **Mitigation**: a visited set, promotion of unreached notebooks after the first walk, and a C++ test that asserts each notebook appears exactly once.
- **Binding loops**: the selection, expansion and `currentIndex` bindings can form a loop, and `faristol.configure` fails on "Binding loop detected".
    - **Mitigation**: compute `currentIndex` from the selected ID and the visible rows, and change the selection only from user input or explicit setters, following the kenkeep ComboBox/binding practice.
- **Refresh loses state**: the MCP dialog is live, so a library change rebuilds the rows while the dialog is open.
    - **Mitigation**: keep expansion and selection by ID, not by index, and clear only a selection whose ID is gone.
- **QML JS engine limits**: some modern JS methods are not available.
    - **Mitigation**: follow kenkeep `practice-qml-javascript-engine-limits` and reuse `NotebookTreeRows.js`.
</details>

<details>
<summary>Implementation Risks</summary>

- **Test API change**: `tst_configure` uses ComboBox members (`count`, `currentValue`, Down behavior).
    - **Mitigation**: the picker keeps `currentValue`/`currentIndex` and Down-selects-first, and the test is updated for the members that change meaning (`count`).
- **Dialog height**: a tall tree can push the dialog buttons out of the capped API Server dialog.
    - **Mitigation**: bounded picker height with scrolling; check it in the offscreen 800×800 test window.
- **Theme rules**: custom highlight colors can break the KDE theme rule in AGENTS.md.
    - **Mitigation**: take all colors, focus indicators, icons and sizes from `K.Theme`, `K.Units` and themed icon names.
</details>

<details>
<summary>Behavioral Risks</summary>

- **Same-path duplicates**: two siblings with the same title also have the same path.
    - **Mitigation**: none in this plan; the issue does not address it, and the rows still differ by position in the tree.
- **Orphan and cycle subtrees have an empty API scope** (existing behavior in `FaristolApiAccess.cpp:35-48`).
    - **Mitigation**: out of scope. They stay selectable as today; the plan does not change grant semantics.
</details>

## Success Criteria

### Primary Success Criteria
1. Both the API grant dialog and the MCP consent dialog use the same new picker component, which keeps the objectNames `apiNotebookScope` and `mcpNotebookScope` and the accessible name "Notebook scope".
2. The picker shows notebooks as a tree with siblings sorted by title, starts collapsed below the top level, expands the path to the current selection, expands and collapses per notebook, highlights the selected subtree, and shows the selection path.
3. Keyboard navigation (Up/Down/Left/Right with RTL mirroring, Home/End) works, and Down with no selection picks the first row.
4. Grant create, grant edit (including the pinned "All notebooks" row, which stores an empty root) and MCP consent call the backend with the same arguments as before.
5. Notebooks with a missing parent and notebooks in a `parent_id` cycle appear in the tree and can be selected; no notebook is dropped or repeated.
6. The "Library access" summary shows the notebook path, with a raw-ID fallback.
7. `ctest --preset dev` passes, including the updated and new C++ and QML tests, with no binding-loop warnings.
8. `docs/api/connection-setup.md` (and `docs/api/README.md` if affected) describe the tree picker.

## Self Validation

1. Run `cmake --preset dev`, `cmake --build --preset dev` and `ctest --preset dev --output-on-failure`. Confirm that every test passes, including `faristol.headless-api-server` and `faristol.configure`, and that the output has no "Binding loop detected".
2. Run `grep -rn "apiNotebookScope\|mcpNotebookScope" src tests` and confirm that both objectNames are on instances of the new picker component and that no `ComboBox` remains for the notebook scope.
3. Run `grep -n "NotebookScopePicker" src/CMakeLists.txt` (use the actual file name if it differs) and confirm that the new QML file is in `QML_FILES`.
4. Run the dev build against a disposable fixture library with nested notebooks, a duplicate title in two branches, an orphan and a cycle (no real user profile). Open the API Server dialog, add a client, and take screenshots of the grant dialog: the tree is collapsed below the top level, siblings are sorted, the selected subtree is highlighted, and the path label shows the selection. Edit that client and take a screenshot showing that the path to the stored notebook is expanded and the "All notebooks" row is pinned at the top. Check that the dialog buttons stay visible.
5. In the same session, select the orphan and a cycle member and confirm that OK is enabled and that the stored grant root is their ID (read it from the client list summary or the settings file).
6. Use the keyboard only (Tab into the picker, Down, Right, Left, Home, End) and confirm the selection and expansion changes. Run the headless Orca check from the kenkeep accessibility branch, or read the AT-SPI tree, and confirm the control reports "Notebook scope" with tree and tree-item roles.
7. Read `docs/api/connection-setup.md` and confirm that it describes the tree picker and the path label.

## Documentation

This plan needs documentation updates:
- `docs/api/connection-setup.md:22`: describe choosing the Notebook scope from a tree (subnotebooks included, path shown) instead of a list.
- `docs/api/README.md:19`: update only if its MCP approval wording describes a list.
- `AGENTS.md`: no change needed. If implementation finds a non-obvious gotcha (for example a tree picker binding pattern), record it in the kenkeep knowledge base, not in AGENTS.md.

## Resource Requirements

### Development Skills
- Qt 6 C++ (QVariant maps, collation, Q_PROPERTY).
- QML and Kirigami (ListView/ScrollView, keyboard handling, Accessible roles, KDE theme units and colors).
- Qt Quick Test and the project's connected test harness.

### Technical Infrastructure
- CMake dev preset, Qt ≥ 6.10, KF6 Kirigami, the existing `faristol-api-server-tests` and `faristol-connected-tests` executables.
- The headless sway session for screenshots and AT-SPI/Orca checks.

## Integration Strategy

The backend change and the picker can land together, because the `notebooks` property has no consumers outside the two dialogs and the configure test. The ImportWizard and `NotebookTree.qml` are not changed; the new component copies their patterns instead of sharing code with them.

## Notes

- Kenkeep branches to read before implementation: `qml-ui`, `qml-testing`, `accessibility`.
- Commits follow Conventional Commits without co-author trailers, AI attribution or ticket IDs (AGENTS.md).
- The component file name is a suggestion; keep it consistent with the existing `src/` QML naming.

## Task Dependency Diagram

```mermaid
graph TD
    001[Task 1: Build hierarchical notebook rows] --> 003[Task 3: Use the picker in both dialogs]
    002[Task 2: Create NotebookScopePicker] --> 003
    003 --> 004[Task 4: Test the picker in the configure suite]
```

## Execution Blueprint

**Validation Gates:**
- Reference: `.ai/strikethroo/config/hooks/POST_PHASE.md`

### ✅ Phase 1: Backend rows and picker component
**Parallel Tasks:**
- ✔️ Task 1: Build hierarchical notebook rows in FaristolApiHost
- ✔️ Task 2: Create the shared NotebookScopePicker QML component

### ✅ Phase 2: Dialog integration
**Parallel Tasks:**
- ✔️ Task 3: Use the picker in both dialogs, show the path in the summary, update docs (depends on: 1, 2)

### ✅ Phase 3: QML tests
**Parallel Tasks:**
- ✔️ Task 4: Test the picker in the configure QML suite (depends on: 3)

### Post-phase Actions

### Execution Summary
- Total Phases: 3
- Total Tasks: 4

## Execution Summary

**Status**: ✅ Completed Successfully
**Completed Date**: 2026-12-06

### Results
- `FaristolApiHost::notebooks()` returns depth-first rows with siblings sorted by title, then ID. Each row has `value`, `text`, `depth`, `parent` and `path`. Orphans and `parent_id` cycle members go to the top level, and each notebook appears once. A new C++ test, `notebookRowsShowTheTree`, covers this.
- New `src/NotebookScopePicker.qml` replaces the scope ComboBox in the API grant dialog (`apiNotebookScope`) and in the MCP consent dialog (`mcpNotebookScope`). It provides the collapsed start, reveal of the selection, expand and collapse, subtree highlight, the path label, Up/Down/Left/Right (RTL)/Home/End keys, Tree/TreeItem roles, a bounded height, and refresh that keeps state. `reset(id)` starts each dialog afresh.
- "All notebooks" is the first row only when you edit a grant. The "Library access" summary shows the notebook path, and falls back to the raw ID.
- `docs/api/connection-setup.md` describes the tree. `docs/api/README.md` did not describe a list, so it is unchanged.
- `tests/tst_configure.qml` has the updated existing test and a new nested-tree test, `test_apiNotebookScopeTree`.
- Gates: `packaging/ci/check.sh` ran in the `faristol-ci` image. Workflow checks, configure, build, app and test QML lint, C++ format and shell checks passed, and ctest passed 33 of 33. After the last cleanup commit, `all_qmllint` and `faristol.configure` (20 of 20, 0 binding-loop lines) passed again.

### Noteworthy Events
- The host has no Qt6 HttpServer development files, so `cmake --preset dev` fails on the host. All builds and tests ran in the `faristol-ci` Docker image. DAC_OVERRIDE, DAC_READ_SEARCH and FOWNER were dropped, as in plan 4.
- Task 1 differs from its own step 5. Promoted cycle members sort with the other top-level rows; they are not appended at the end. Of a cycle, the member that sorts first is promoted. Appending broke the "siblings sorted" criterion, as the RED test run showed.
- Task 3 found a focus defect in the phase 1 picker. `forceActiveFocus()` did not reach the list, because the ScrollView is a focus scope. The fix is `focus: true` on the ScrollView.
- In review, I found that reopening the grant dialog kept the old expansion and did not reveal the path again. `reset(id)` fixes this. After that, the dialogs' `notebookId` properties had no readers, and the picker's `activated` signal had no listener. I removed all three as dead code. The plan listed an activated-style signal, but no caller needs it.
- At first, "All notebooks" was row 0 of the scrolling list, so it scrolled out of view when a grant was edited on a deep notebook. The code review flagged this, and it is now the list's overlay header. It stays at the top while the notebooks scroll, and it is still index 0 of `currentIndex` and the keys.
- Self-validation, steps 4 and 5: the dev binary needs the container's Qt, so I took screenshots offscreen through `faristol-connected-tests`. I used a temporary script with nested notebooks, a duplicate title, an orphan and a two-notebook cycle, and I deleted the script afterwards. I confirmed these points: the collapsed sorted start; the subtree highlight; the path label; the edit dialog reveals Work › Projects › Faristol with "All notebooks" first; the OK button stays inside the window; a cycle member (Loop B) can be selected and is stored as the root.
- Self-validation, step 6: the keyboard behavior is covered by the QML tests. A throwaway picker harness asserted the Tree/TreeItem roles. The picker root has `Accessible.ignored: true`, so only the tree carries "Notebook scope". Offscreen Qt has no AT-SPI bus. The later smoke run under Xvfb read the AT-SPI tree, and it showed a "Notebook scope" tree with one table-cell item per notebook. I did not run Orca.
- The first run of the review gate was skipped, because this worktree had no `config.yaml`. That file is git-ignored and stays per workspace. Following the user's request, I added it with `code_review.enabled: true` and pinned the codex reviewer to `gpt-6.2-sol`, then ran the gate again.
- Code review gate result (verbatim): `{"kind":"reviewed","harness":"codex","baseCommit":"e5d31bfdbd4f25d021cf22e2a298541681fc8a45","reviewFile":"/home/e0ipso/.t3/worktrees/faristol/t3-830ec879-a45833a419a63e5d/.ai/strikethroo/archive/05--hierarchical-notebook-scope-tree-selector/review/review.xml","verdict":{"kind":"review-recorded"},"counts":{"total":6,"critical":0,"major":2,"minor":4,"info":0,"unlabelled":0},"detail":"The reviewer raised 6 finding(s) (2 major, 4 minor). They are recorded, not applied: read them and decide which to act on. See /home/e0ipso/.t3/worktrees/faristol/t3-830ec879-a45833a419a63e5d/.ai/strikethroo/archive/05--hierarchical-notebook-scope-tree-selector/review/findings.json.","action":"continue","codeReview":"Address; Harness: codex; model: CLI-selected (exact model unknown). Findings: 6."}`
- Findings acted on:
  - `src/ApiServerPage.qml`, minor defect: a title that contains "%1" broke the "Library access" summary, because `arg()` ran again after the path was in. The summary now joins its lines without `arg()`, and the configure test uses an orphan titled "Lost %1".
  - `src/NotebookScopePicker.qml`, major: "All notebooks" was not pinned. It is now the overlay header. The list also scrolls the choice into view after it lays out its rows (`Qt.callLater`); before this, it stayed at the top when it opened on a notebook far down.
  - `src/NotebookScopePicker.qml`, major: the RTL keys followed the ListView's own direction, which ignores the application direction. The keys and the expander arrow now use one `rightToLeft` property, taken from a control's `mirrored` and from `Application.layoutDirection`. With `-reverse`, a left-to-right key check fails as it should.
  - `src/NotebookScopePicker.qml`, minor defect: the path label could wrap without a limit. It is now one line, elided at the start so that the chosen notebook stays visible. The full path is in a tooltip and in the accessible name.
- Findings ignored:
  - `src/FaristolApiHost.cpp`, cycle members: the plan's algorithm promotes an unreached notebook and walks again from it. That walk reaches the rest of the cycle, so only one member per cycle is a top-level row. The others are listed once below it and can be selected; the C++ test and the screenshot run (Loop B stored as the root) show this.
  - `src/NotebookScopePicker.qml`, the activated signal: no caller listens to it, because both dialogs read `currentValue` when they accept. Restoring it would add the dead code that the post-execution cleanup removes.
- Packaging CI on PR #15 failed. The installed HTTPS/OAuth smoke check looked for a "Notebook scope" combo box. It now finds the "Notebook scope" tree and clicks the notebook's item. Qt exposes `Accessible.TreeItem` as an AT-SPI table cell, which a dump of the dialog's AT-SPI tree showed. The check also retries a walk that hits an object which went away during startup; this made Fedora fail once. I ran the smoke check locally against the dev build in the `faristol-ci` image, with Xvfb and an AT-SPI bus, and it passed. This run also showed that the tree reports the "Notebook scope" name to assistive technology.

### Necessary follow-ups
- Run the headless Orca check from the kenkeep accessibility branch to confirm the spoken output. The AT-SPI tree already shows a "Notebook scope" tree with one table-cell item per notebook.
- There is no QML test for the MCP consent dialog, because the harness has no hook to start a pending consent.
