---
id: 3
group: "dialog-integration"
dependencies: [1, 2]
status: "completed"
created: 2026-12-06
skills:
  - qml-kirigami
  - technical-writing
complexity_score: 4
---
# Use the picker in both dialogs, show the path in the summary, update docs

## Objective
Replace the ComboBoxes `apiNotebookScope` (ApiServerPage.qml) and `mcpNotebookScope` (Main.qml) with `NotebookScopePicker`, show the notebook path in the "Library access" summary, and update the API docs.

## Skills Required
QML and technical writing.

## Acceptance Criteria
- [ ] `grep -rn "apiNotebookScope\|mcpNotebookScope" src` shows both objectNames on `NotebookScopePicker` instances; no `ComboBox` remains for the scope.
- [ ] Grant dialog: `choices` stays a snapshot of `page.host.notebooks` taken in `showFor()`; edit mode sets `allowAll: true` instead of prepending a fake row; `notebookId` and `"-"` keep their meaning; `valid`, focus on open and `onAccepted` use the picker's `currentIndex`/`currentValue`. `createClient`/`setClientGrant` get the same arguments as before.
- [ ] MCP dialog: picker bound live to `win.faristolApiHost?.notebooks ?? []`, no All row; OK enabled by `currentIndex >= 0`; `resolveMcpConsent(currentValue ?? "")`; `Accessible.description` keeps the message text; `mcpConsent.notebookId = ""` on open resets the selection.
- [ ] "Library access" summary shows `Notebook subtree <path>` using the row of `page.host.notebooks` whose `value` is the grant root, and falls back to the raw ID when no row matches.
- [ ] `docs/api/connection-setup.md` describes picking from a tree (subnotebooks included, path shown); `docs/api/README.md` changes only if its wording describes a list.
- [ ] Both dialogs stay `C.Dialog`. The existing `faristol.configure` test may need task 4 updates; `cmake --build --preset dev` succeeds.

## Technical Requirements
- `src/ApiServerPage.qml` lines 283-298 (summary) and 402-498 (grant dialog).
- `src/Main.qml` lines 4829-4889 (MCP dialog).
- `docs/api/connection-setup.md:22`, `docs/api/README.md:19`.

## Input Dependencies
Task 1 (row shape with `path`), task 2 (`NotebookScopePicker` API: `notebooks`, `allowAll`, `selectedId`, `currentIndex`, `currentValue`, `activated`).

## Output Artifacts
Both dialogs use the picker; summary shows paths; docs updated.

## Implementation Notes
<details>

Grant dialog:
- `showFor()`: `choices = page.host.notebooks` (no concat), then `notebookId = client?.grant?.root ?? "-"`, then `notebookPicker.selectedId = notebookId` (assignment, so the picker reveals the path).
- Picker: `NotebookScopePicker { id: notebookPicker; objectName: "apiNotebookScope"; Layout.fillWidth: true; notebooks: grantDialog.choices; allowAll: !grantDialog.creating; onActivated: value => grantDialog.notebookId = value }`.
- The empty-state label: `grantDialog.choices.length === 0` keeps "Create a notebook in the selected library first.". The label "Notebook scope" stays.
- `valid`: `notebookPicker.currentIndex >= 0`. `onAccepted`: `const id = notebookPicker.currentValue`.
- Edit mode focus: `notebookPicker.forceActiveFocus(Qt.TabFocusReason)`.

MCP dialog:
- `NotebookScopePicker { id: mcpNotebook; objectName: "mcpNotebookScope"; notebooks: win.faristolApiHost?.notebooks ?? []; Accessible.description: mcpConsentMessage.text; onActivated: value => mcpConsent.notebookId = value }`.
- In the `onMcpConsentChanged` handler: set `mcpConsent.notebookId = ""` and `mcpNotebook.selectedId = "-"` before `open()`.
- Keep the "Notebook scope" label.

Summary: `const row = (page.host?.notebooks ?? []).find(entry => entry.value === grant.root)`; `qsTr("Notebook subtree %1").arg(row ? row.path : grant.root)`.

Docs: rewrite the sentence at `docs/api/connection-setup.md:22` to say the Notebook scope is chosen from a tree of the library's notebooks, expanding a notebook shows its subnotebooks, the chosen notebook and its subnotebooks are highlighted as included, and the full path shows below the tree; in edit mode "All notebooks" at the top gives library-wide access. Check `docs/api/README.md:19` and change only if it describes a list. Write plain, short sentences.
</details>
