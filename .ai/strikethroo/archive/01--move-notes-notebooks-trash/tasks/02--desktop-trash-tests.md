---
id: 2
group: "desktop-trash-backend"
dependencies: [1]
status: "completed"
created: 2026-12-07
skills:
  - qt-testing
complexity_score: 5
---
# C++ tests for the desktop trash wrapper

## Objective
Prove the `Library` trash wrapper on the sync-folder and Clipper backends with a QtTest suite.

## Skills Required
QtTest with the project's backend fixtures.

## Acceptance Criteria
- [x] A new QtTest executable (for example `faristol-desktop-trash-tests` from `tests/librarytrashtest.cpp`) links `faristol-desktop-library` and is registered with `add_test` in `tests/CMakeLists.txt`.
- [x] Sync folder: trash a note → `trashFinished` ok, the note's `.md` file still exists with non-zero `deleted_time`; restore with the returned etag → `deleted_time` is `0`.
- [x] Sync folder: trash a nested notebook (notebook → child notebook → notes) → every member has non-zero `deleted_time`; an item trashed earlier stays trashed after restore; restore brings back only the batch.
- [x] `inspectTrash` returns the right `notebooks`/`notes` counts for the nested notebook, and a `blockedReason` when the subtree has an unwritable note (for example encrypted or a conflict copy, whatever `FaristolTrashTree::writable` refuses).
- [x] Clipper fixture: note trash and restore succeed; notebook trash fails with a non-empty reason; `inspectTrash` of a notebook returns a non-empty `blockedReason`.
- [x] A read-only sync folder and the fixture source report `canTrash == false`; a writable sync folder reports true.
- [x] Same retry key replays: calling `moveToTrash` twice with the same key gives the same outcome and does not trash twice.
- [x] `ctest --preset dev -R <new test name> --output-on-failure` passes.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Fixtures: `tests/apicreatetest.cpp` (`HttpsLibraryFixture`, `addLibraryBackendRows`, `httpsTrashAndRestore`), `tests/clipperfixture.h`, `tests/librarycovertest.cpp` for a `Library`-level target.
- Build natively with the orchestrator's env file: `source <env.sh>; cmake --preset dev $FARISTOL_CMAKE_ARGS && cmake --build --preset dev --parallel 12 && ctest --preset dev -R <name> --output-on-failure`.

## Input Dependencies
Task 1: `Library::moveToTrash`, `restoreFromTrash`, `inspectTrash`, `canTrash`, `trashFinished`, `trashInspected`.

## Output Artifacts
A passing C++ test suite registered in ctest.

## Implementation Notes
<details>
<summary>Detailed guidance</summary>

Test philosophy ("write a few tests, mostly integration"):
- Write tests for custom business logic, critical workflows, edge cases and error conditions in core functionality, and integration points.
- Do not write tests for third-party/framework behaviour, simple CRUD without custom logic, trivial getters/setters, or obvious functionality.
- Combine related scenarios into few test functions; favour integration and critical paths.

- Use `QSignalSpy` and `QTRY_*`/`spy.wait()` for the asynchronous signals.
- Read the sync folder files directly (`deleted_time: <n>` line in the item `.md` metadata footer) to check soft delete.
- Reuse existing helpers by including or copying minimal fixture code; prefer including `clipperfixture.h`. If a helper in `apicreatetest.cpp` is needed and not in a header, copy the minimal part rather than restructuring that file.
- `Library` constructor takes `(Api *service, QObject *parent, const QString &indexDirectory)`; use a `QTemporaryDir` for the index directory. For Clipper, see how other tests build an `Api` against `ClipperFixture` and call `connectService`.
- Run `clang-format --dry-run --Werror` on the new test file.
</details>
