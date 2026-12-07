---
id: 2
group: "desktop-move-backend"
dependencies: [1]
status: "completed"
created: 2026-12-07
skills:
  - qt-cpp
  - qtest
complexity_score: 5
---
# C++ tests for the desktop move wrapper

## Objective
Prove `Library::moveNote` on a writable sync folder and on the Clipper (Joplin service) fixture, including refusals and a same-key retry.

## Skills Required
Qt 6 C++ and QtTest with the project's fixtures.

## Acceptance Criteria
- [x] A new `tests/librarymovetest.cpp` (or new cases in `tests/librarytrashtest.cpp`) is registered in `tests/CMakeLists.txt` as a ctest suite whose name contains `move` (for example `faristol.headless-desktop-move`), with the same env unsets as `faristol.headless-desktop-trash`.
- [x] Sync folder: a move writes the new `parent_id` to the note's `.md` file and its `updated_time` is later than before; `LibraryModel` notebook counts move from the source to the destination; `noteMoveFinished` reports `ok` with an empty reason.
- [x] Clipper fixture: a move sends a `PUT /notes/<id>` with `parent_id` and reports `ok`. Extend `tests/clipperfixture.h` so `GET /folders/<id>` returns `parent_id` if `verifyApiNotebookPath` needs it.
- [x] Refusals with a non-empty reason and no file change: the current notebook, a trashed destination, an encrypted or shared destination (at least one of the two), a read-only sync folder, and a note in a pending trash batch (or explain in the test why this case is covered elsewhere).
- [x] A second call with the same retry key after success reports `ok` again without a second write.
- [x] `ctest --preset dev -R 'move|headless-desktop-trash' --output-on-failure` passes and `clang-format --dry-run --Werror` on the test files prints nothing.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Prior art: `tests/librarytrashtest.cpp`, `tests/clipperfixture.h`.

## Input Dependencies
Task 1 (`Library::moveNote`, `noteMoveFinished`).

## Output Artifacts
A passing C++ suite that covers both backends.

## Implementation Notes
<details>
<summary>Detailed guidance</summary>

Test philosophy: write a few tests, mostly integration. Write tests for custom logic, critical workflows, edge cases and error conditions in core functionality, and integration points. Do not write tests for third-party or framework behaviour, simple CRUD, trivial getters and setters, or obvious functionality. Combine related scenarios; favour integration and critical-path coverage over per-method unit tests.

- Build and run with the orchestrator's env file (`source <env.sh>`), then `ctest --preset dev -R <suite>`. Run only the suites you touch.
- Copy the sync-folder setup, `QSignalSpy` waits and Clipper fixture use from `tests/librarytrashtest.cpp`.
- Sync-folder `updated_time` must move forward (kenkeep): compare the value in the file before and after.
- If a case cannot be built with the existing fixtures without large changes, cover it with the closest observable case and state why in a test comment.
</details>
