---
id: 2
group: "qml-picker"
dependencies: []
status: "completed"
created: 2026-12-06
skills:
  - qml-kirigami
  - accessibility
complexity_score: 6
complexity_notes: "One new file with many behaviors (expansion, reveal, subtree highlight, keyboard, refresh). It is not split because the behaviors share one state model; most logic is copied from ImportWizard."
---
# Create the shared NotebookScopePicker QML component

## Objective
Add `src/NotebookScopePicker.qml`, a tree picker for a notebook scope that both the API grant dialog and the MCP consent dialog can use.

## Skills Required
QML and Kirigami (ListView, ScrollView, keys, theme), and Qt Quick accessibility roles.

## Acceptance Criteria
- [ ] `src/NotebookScopePicker.qml` exists and is listed in `QML_FILES` in `src/CMakeLists.txt`.
- [ ] API: `property var notebooks` (rows from task 1), `property bool allowAll` (shows the pinned "All notebooks" row with value `""`), `property string selectedId` (`"-"` or any unknown ID means no selection), read-only `currentIndex` (index in the shown rows, pinned row = 0 when shown; -1 when nothing is selected), read-only `currentValue` (selected ID, `""` for All, `undefined` when none), read-only `count` (shown rows, pinned row included), `signal activated(string value)` on user selection, and `readonly property string currentPath`.
- [ ] Only top-level rows show at first; setting `selectedId` (or a change of `notebooks` that contains it) expands the ancestors of the selection.
- [ ] Expander per row with children (mouse tap and Left/Right). Collapsing an ancestor of the selection selects that ancestor.
- [ ] Selected row uses theme selection colors; its descendants get a lighter theme-derived highlight; with "All notebooks" selected every row gets that highlight.
- [ ] A path label below the frame shows `currentPath` (the row's `path`, "All notebooks", or empty).
- [ ] Keys: Up/Down; Down with no selection picks the first row; Home/End; Right/Left expand/collapse or move to child/parent, mirrored in RTL.
- [ ] `Accessible.name: "Notebook scope"` on the root focus item; list `Accessible.Tree`, rows `Accessible.TreeItem` with `Accessible.selected` and "Expanded"/"Collapsed" description.
- [ ] Framed `ScrollView` with bounded height in grid units.
- [ ] When `notebooks` changes, expansion and selection are kept by ID; a selection whose ID is gone becomes no selection.
- [ ] Colors, icons, sizes from `K.Theme`, `K.Units` and themed icon names only. No binding loops.
- [ ] `qmllint` on the file gives no new warnings (the build runs `qmllint` via the `all_qmllint` target if configured; at least `cmake --build --preset dev` succeeds).

## Technical Requirements
- Reuse `src/NotebookTreeRows.js` `visibleRows(rows, isExpanded)`. It expects rows with `id`, `label`, `depth`; map `value`→`id`, `text`→`label`.
- Copy patterns from `src/ImportWizard.qml` lines 94-170 and 495-570 (`insideNotebook`, `setNotebookExpanded`, `moveNotebook`, `treeKey`, the framed ScrollView/ListView and delegate) and from `src/NotebookTree.qml` (`revealCurrent`, Tree/TreeItem roles, focus ring with `K.Theme.focusColor`).
- QML JS engine limits: no `flat`/`flatMap`, `matchAll`, lookbehind, `\p{}`.

## Input Dependencies
Row shape from task 1 (`value`, `text`, `depth`, `parent`, `path`). The component can be written in parallel because the shape is fixed in the plan.

## Output Artifacts
`src/NotebookScopePicker.qml` registered in the QML module, used by task 3.

## Implementation Notes
<details>

State:
- `property var expanded: ({})` keyed by ID (true = expanded). Default: nothing expanded, so only depth 0 shows.
- `readonly property var treeRows: notebooks.map(r => ({id: r.value, label: r.text, depth: r.depth, path: r.path}))`.
- `readonly property var rows: NotebookTreeRows.visibleRows(treeRows, id => !!expanded[id])`.
- `readonly property var shown: allowAll ? [{id: "", label: qsTr("All notebooks"), depth: 0, hasChildren: false, expanded: false, all: true}].concat(rows) : rows`.
- `readonly property bool hasSelection: (allowAll && selectedId === "") || treeRows.some(r => r.id === selectedId)`.
- `readonly property int currentIndex: hasSelection ? shown.findIndex(r => r.id === selectedId) : -1`. Note: if the selection is inside a collapsed branch, `currentIndex` would be -1; the reveal logic makes sure ancestors are expanded whenever `selectedId` is set, and collapsing an ancestor moves the selection to it, so the selection is always shown.
- `readonly property var currentValue: currentIndex >= 0 ? selectedId : undefined`.
- `readonly property int count: shown.length`.

Reveal: function `reveal()` walks `parent` links in `notebooks` (use a map value→row; guard with a Set against cycles) from `selectedId` and adds each ancestor to a copy of `expanded`; assign only if something changed (avoid binding loops). Call it from `onSelectedIdChanged`, `onNotebooksChanged` and `Component.onCompleted`. In `onNotebooksChanged`, if `selectedId` is not `""`/"-" and not in the new rows, set `selectedId = "-"` (only if `allowAll && selectedId === ""` is false).

User selection: `function choose(id) { selectedId = id; activated(id) }`. Dialogs bind/assign `selectedId`; the picker writes it on user input. Because the dialog sets `selectedId` imperatively (`picker.selectedId = x`) and the picker writes it too, the dialog must not bind it with a binding that the picker breaks — task 3 assigns it from `showFor()` / `onOpened` and reads `currentValue` back.

Subtree highlight: a row is "covered" when `selectedId === ""` && allowAll && hasSelection (all rows), or the row is a descendant of the selected row: compute `readonly property var coveredIds` as a Set-like object from the full `treeRows` list (index of selected, then following rows with depth > selected depth). Delegate background for covered rows: `Qt.rgba(K.Theme.highlightColor.r, g, b, 0.25)` or `K.ColorUtils.tintWithAlpha(K.Theme.backgroundColor, K.Theme.highlightColor, 0.2)`; the selected row uses `highlighted: true` of `C.ItemDelegate`.

Keys on the ListView (`keyNavigationEnabled: false`, `activeFocusOnTab: true`): Up/Down move within `shown`; if `currentIndex < 0` Down/Up pick index 0; Home/End go to 0 / last. Right/Left via a `treeKey(event)` like ImportWizard, with `inward = (event.key === Qt.Key_Right) !== (list.effectiveLayoutDirection === Qt.RightToLeft)`. The pinned row has no children and no parent. Moving to the parent: search backwards for depth < row depth within `rows` (not the pinned row).

Accessibility: put `Accessible.name: qsTr("Notebook scope")` and `Accessible.role: Accessible.Tree` on the ListView; the root item forwards focus (`forceActiveFocus` on the root should give focus to the list: make the root a `FocusScope` with `focus: true` on the list, or expose a function). Expose the root `Accessible.name` too, because tests read `scopes.Accessible.name` on the object with the objectName (the dialog puts the objectName on the component root). Let the root accept `Accessible.description` from the dialog and pass it to the list.

Size: `C.ScrollView { K.StyleHints.showFramedBackground: true; Layout.preferredHeight: Math.min(contentHeight + padding, 10 * K.Units.gridUnit); Layout.minimumHeight: 4 * K.Units.gridUnit }`. Avoid binding to the list's height in a way that loops; prefer a fixed preferred height like `8 * K.Units.gridUnit`.

Path label: `C.Label { objectName: "notebookScopePath"; text: root.currentPath; elide or wrap; textFormat: Text.PlainText }`. `currentPath`: `""` when no selection, `qsTr("All notebooks")` for All, else the row's `path`.

Expose `objectName`s inside for tests: list `notebookScopeList`, delegate `notebookScopeRow`, expander icon `notebookScopeExpander`, path label `notebookScopePath`. Expose read-only `coveredIds` or a function `isCovered(id)` so tests can check the highlight; delegates also expose `readonly property bool covered`.

`refreshingIcons` is ImportWizard-specific; not needed here.
</details>
