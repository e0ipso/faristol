---
id: 2
group: "flatpak-distribution"
dependencies: []
status: "completed"
created: 2026-12-05
skills:
  - qt
  - testing
complexity_score: 5
execution_profile: "standard-implementation"
---
# Keep Scratchpad notes across sandbox restarts

## Objective

Keep Flatpak Scratchpad notes in app-private persistent storage.

## Skills Required

qt, testing

## Acceptance Criteria

- [x] A Flatpak launch writes the Scratchpad library under app-private data, and a second launch after the first exits opens the same note.
  - Verified in the focused subprocess test and in the installed final bundle during task 7.
- [x] The existing CMake dev Scratchpad suite passes, including a focused regression check for any newly introduced path decision.

## Technical Requirements

Use QStandardPaths app data for persistent sandbox state. Follow existing path handling and preserve native behavior and any fixture paths.

## Input Dependencies

The Scratchpad implementation and tests. The final installed restart check is part of the desktop workflow task.

## Output Artifacts

The minimal Scratchpad storage change if the sandbox currently loses it, plus regression evidence.

## Implementation Notes

<details>
<summary>Implementation and verification</summary>

Locate the Scratchpad path and its existing regression tests. Confirm Flatpak private temporary storage is instance-bound. Before modifying code, run a focused failing test for the persistent location if a new path decision is needed. Retain the current native location and the lifetime of unrelated temporary files. Use the existing app data location policy for sandbox state.
Apply these test rules. Write tests for custom business logic and algorithms, critical user workflows and data transformations, edge cases and error conditions in core functionality, integration points, and complex validation or calculation logic. Omit tests for third-party framework functionality, simple CRUD without custom logic, trivial getters and setters, static configuration, and obvious functionality that fails immediately. Combine related scenarios into one task and favor integration and critical-path coverage over per-method coverage.

</details>

## Verification

- Flatpak provides `FLATPAK_ID` and points `XDG_DATA_HOME` into the app's private data directory. It puts the private `/tmp` under its runtime directory, where Flatpak can garbage-collect it once the app is no longer running. [Flatpak command reference](https://docs.flatpak.org/en/latest/flatpak-command-reference.html) · [Flatpak temporary directory implementation](https://github.com/flatpak/flatpak/blob/main/common/flatpak-instance.c)
- The new `folio.scratchpad-storage` test saved a note in one process and read the same ID, title and body from a second process. Before the fix, the native case passed and the Flatpak case failed because its note was absent from app data. With the fix, both cases passed, including removal and recreation of the simulated Flatpak `TMPDIR` between processes.
- `ctest --preset dev -R '^folio\.(scratchpad(-storage)?|first-run|cover-override)$'` passed all four suites. The CMake dev app build, `all_qmllint`, and C++ format check passed.
- Task 7 saved a Scratchpad note under `~/.var/app/com.canpicasoft.joplin-folio/data/Can Picasoft/Joplin Folio/scratchpad`. The exact final bundle reopened the note after all Folio instances exited, and the JSON checksum matched before and after the restart. See `out/flatpak-qa/desktop/release-scratchpad.log`.
