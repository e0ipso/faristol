---
id: 1
group: "backend-rows"
dependencies: []
status: "completed"
created: 2026-12-06
skills:
  - qt-cpp
  - qt-test
complexity_score: 4
---
# Build hierarchical notebook rows in FaristolApiHost

## Objective
Change `FaristolApiHost::notebooks()` so it returns depth-first rows with sorted siblings and the fields `value`, `text`, `depth`, `parent` and `path`. Orphans and `parent_id` cycle members go to the top level. Every notebook appears exactly once.

## Skills Required
Qt 6 C++ (QVariant maps, `QString::localeAwareCompare`) and Qt Test.

## Acceptance Criteria
- [ ] Rows are depth-first. Siblings at each level are sorted by `localeAwareCompare` on the title, ties broken by ID.
- [ ] Each row has `value` (ID), `text` (plain title, no ID suffix), `depth` (0 at the top level), `parent` (displayed parent ID, empty at the top level) and `path` (titles from the top level joined with `"  ›  "`).
- [ ] A notebook whose `parent_id` is empty or not in the library is a top-level row.
- [ ] Notebooks in a `parent_id` cycle are promoted to the top level and listed with their reachable descendants; no notebook is dropped or repeated.
- [ ] A new C++ test in `tests/faristolapiservertest.cpp` covers nesting, unsorted siblings, duplicate titles in two branches, a missing parent and a two-notebook cycle, and asserts order, `depth`, `parent`, `path` and that each ID appears once.
- [ ] `ctest --preset dev -R faristol.headless-api-server` passes (run inside the `faristol-ci` Docker image; the host lacks Qt HttpServer).

## Technical Requirements
- `src/FaristolApiHost.cpp` (`notebooks()`, around line 211). Data: `m_library.notebooks()->rows()`, a list of maps with `id`, `parent_id`, `title`.
- Keep the Q_PROPERTY name, NOTIFY signal and empty result when no library is selected.
- Separator: `"  ›  "` (two spaces, U+203A, two spaces), the same as `Main.qml` `path()`.

## Input Dependencies
None.

## Output Artifacts
The new `notebooks` row shape that the QML picker (task 2) and the dialogs (task 3) consume.

## Implementation Notes
<details>

Algorithm:
1. Read all rows into a vector of `{id, parentId, title}`; build `QHash<QString, qsizetype> indexById`.
2. Build `QHash<QString, QList<qsizetype>> children` keyed by parent ID. A row whose parent is empty or not in `indexById` goes into a `roots` list.
3. A comparator sorts index lists by `title.localeAwareCompare(...)`, then by ID.
4. Recursive (or explicit-stack) depth-first walk from the sorted roots. Keep a `QSet<QString> visited`. Pass `depth` and the displayed parent ID and the parent path. Skip children already visited.
5. After the walk, collect unvisited rows (cycle members), sort them with the same comparator, and for each one still unvisited walk from it as a new top-level root (depth 0, parent ""). Because of `visited`, this ends and lists each notebook once.
6. Emit `QVariantMap{{"value", id}, {"text", title}, {"depth", depth}, {"parent", parent}, {"path", path}}`.

Remove the old `titleCounts` / `tr("%1 (%2)")` code.

Test: add a private slot `notebookRowsShowTheTree()` to `FaristolApiServerTest`. Seed a sync-folder library as `grantsStayWithSelectedLibrary()` does (files `<id>.md` with `title\n\nid: <id>\nparent_id: <parent>\ntype_: 2`), open it with `selectFixtureLibrary()`, then compare `host.notebooks()` to an expected list. Use 32-character hex IDs.

Test philosophy (copy for test tasks): "write a few tests, mostly integration". Test custom logic, critical workflows, edge cases and integration points. Do not test framework behavior, trivial getters or obvious functionality. Combine related scenarios.

Build and test inside the `faristol-ci` image: the host has no Qt6 HttpServer development files.
</details>
