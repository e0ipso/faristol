---
id: 4
group: "qml-trash-ui"
dependencies: [3]
status: "completed"
created: 2026-12-07
skills:
  - qml
complexity_score: 5
---
# Navigation and state cleanup after a trash

## Objective
After a successful trash, never leave the user on a trashed note or notebook, clear stale Resume and search state, and return focus to the list or tree row at the same position.

## Skills Required
QML (navigation state and focus in `src/Main.qml`).

## Acceptance Criteria
- [x] If the open note (`win.current`) was trashed (directly or inside a trashed notebook): open the next note in the same list, else the previous one, else the notebook overview.
- [x] If the open notebook (`win.book`) or one of its ancestors was trashed: go to the nearest live ancestor notebook, else the shelf (top level).
- [x] `lastReadId` and the `resumePrefs` entry are cleared when they point at a trashed note; search results that point at trashed items are removed or the search is refreshed.
- [x] The UI-initiated flow overrides `onApiNoteChanged` (which sets `win.current` to the trashed row): the target is recorded before the call and applied after the result.
- [x] Focus returns to the list or tree row at the same index (clamped) after the trash.
- [x] Undo does not reopen the previous view; it only restores the items through existing model updates.
- [x] `ctest --preset dev -R "sync-folder|notebook-navigation|search" --output-on-failure` still passes.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- File: `src/Main.qml`. Use existing functions: `openNote`, the notebook open/up functions, `closeSearch`, `restoreFocus`, `resumePrefs`, `lastReadId`.
- Determine trashed membership from the models after the result (`library.notes`/`library.notebooks` `has()`), or from the subtree the trash removed.

## Input Dependencies
Task 3: the trash flow and its post-trash hook.

## Output Artifacts
Navigation and cleanup behaviour that task 6 tests.

## Implementation Notes
<details>
<summary>Detailed guidance</summary>

- Build/test natively with the orchestrator's env file.
- Find `function onApiNoteChanged` in Main.qml and read what it does when `note.deleted_time` is set; make UI-initiated trash results win (e.g. a `trashNavigation` record that is consulted there).
- To find "next/previous note in the list", use the list the user acted from (contentRows / sidebar `toc` / shelf Notes list) and the index captured before the call.
- Do not reopen views on Undo.
</details>
