---
id: 1
group: "code-rename"
dependencies: []
status: "completed"
created: 2026-12-05
skills:
  - cmake
  - cpp-qt
complexity_score: 6
complexity_notes: "Mechanical, but it spans the build system, about 70 source files, 40 test files, and the app ID data files. They must change together, because the build does not configure or link with only part of the rename."
execution_profile: "complex-architecture"
---
# Rename the build system, C++/QML sources, tests, and app ID data files to Faristol

## Objective
Remove every `Folio`/`folio`/`FOLIO`/`joplin-folio`/`Joplin Folio`/`JoplinFolio` from `CMakeLists.txt`, `CMakePresets.json`, `cmake/`, `src/`, `tests/`, and `data/`. Rename the matching files with `git mv`. The app must build and all CTest tests must pass under the new names.

## Skills Required
CMake and Qt 6 C++/QML (`qt_add_qml_module`, resources, `QStandardPaths`).

## Acceptance Criteria
- [x] `git grep -n -i folio -- CMakeLists.txt CMakePresets.json cmake src tests data` returns nothing.
- [x] `git ls-files cmake src tests data | grep -i folio` returns nothing.
- [x] `git grep -n -E 'joplin-faristol|Joplin Faristol|JoplinFaristol' -- CMakeLists.txt cmake src tests data` returns nothing.
- [x] `cmake --preset dev --fresh && cmake --build --preset dev && ctest --preset dev --output-on-failure` exits 0.
- [x] `src/main.cpp` sets `applicationName` to `"Faristol"` and `desktopFileName` to `"com.canpicasoft.faristol"`. The organization name and domain do not change.
- [x] `desktop-file-validate data/com.canpicasoft.faristol.desktop` reports no errors.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Files: `CMakeLists.txt`, `CMakePresets.json`, `cmake/FolioVersion.cmake` → `cmake/FaristolVersion.cmake`, `cmake/FolioVersionTest.cmake` → `cmake/FaristolVersionTest.cmake`, `src/Folio*.{h,cpp}` → `src/Faristol*.{h,cpp}`, `src/CMakeLists.txt`, all `src/**/*.qml`, `tests/folioapiservertest.cpp` → `tests/faristolapiservertest.cpp`, `tests/**` (C++, QML, `tests/bench`, `tests/data`, CMake), `data/com.canpicasoft.joplin-folio.{desktop,metainfo.xml,svg}` → `data/com.canpicasoft.faristol.{desktop,metainfo.xml,svg}`.
- Identifiers: `project(JoplinFolio)` → `project(Faristol)`; target `joplin-folio` → `faristol`; `folio-library` → `faristol-library`; `FOLIO_*` → `FARISTOL_*` (includes `FOLIO_VERSION_STRING`, `FOLIO_FLATPAK_THEME`); `folio_*` CMake functions and variables → `faristol_*`; QML URIs `com.canpicasoft.folio` and `com.canpicasoft.folio.markdown` → `com.canpicasoft.faristol` and `com.canpicasoft.faristol.markdown`; resource prefixes `/folio/...` → `/faristol/...`; app ID `com.canpicasoft.joplin-folio` → `com.canpicasoft.faristol`.
- Strings: `tr()`/`qsTr()`/`translate()` text, temporary-file templates (`joplin-folio-download-XXXXXX` → `faristol-download-XXXXXX`, `.folio-tmp` → `.faristol-tmp`), MCP server name, OAuth issuer, TLS subject.
- Metainfo: `<id>`, `<name>`, `<launchable>`, `<binary>`, summary, description, screenshot entries. Repository URLs `github.com/e0ipso/joplin-folio` → `github.com/e0ipso/faristol`. Screenshot media names under `docs/media/` are already `faristol-*` in the working tree.

## Input Dependencies
None. The working tree has an uncommitted change that renames `docs/media/folio-*` to `faristol-*` and updates `docs/screenshots/*` and `README.md`. Do not touch those files and do not restore them.

## Output Artifacts
A tree where the build, code, tests, and data files use only the Faristol names. Task 2 (packaging) and the final verification use these names.

## Implementation Notes
<details>
<summary>Detailed steps</summary>

1. List the files: `git grep -l -i folio -- CMakeLists.txt CMakePresets.json cmake src tests data`.
2. Rename files first with `git mv`:
   - `for f in $(git ls-files src | grep '/Folio'); do git mv "$f" "${f/\/Folio/\/Faristol}"; done`
   - `git mv tests/folioapiservertest.cpp tests/faristolapiservertest.cpp`
   - `git mv cmake/FolioVersion.cmake cmake/FaristolVersion.cmake` and `cmake/FolioVersionTest.cmake` the same way.
   - `git mv data/com.canpicasoft.joplin-folio.X data/com.canpicasoft.faristol.X` for `desktop`, `metainfo.xml`, `svg`.
   - Check for other file names with `folio` in these directories (`git ls-files cmake src tests data | grep -i folio`).
3. Replace content. Do it in THIS ORDER, so you do not create `joplin-faristol`:
   1. `joplin-folio` → `faristol`
   2. `Joplin Folio` → `Faristol`
   3. `JoplinFolio` → `Faristol`
   4. `FOLIO` → `FARISTOL`
   5. `Folio` → `Faristol`
   6. `folio` → `faristol` (includes `folioapiservertest` → `faristolapiservertest`)
   Use `sed -i` with these expressions on the files from step 1 (re-list after the renames). Check text that becomes lowercase in a different context, for example a test that does `.toLower()`.
4. Read the diff for grammar: "a Folio" vs "a Faristol" articles, aligned columns, and line length. Run clang-format via the build's format target if one exists (the build calls `kde_clang_format`), for example `cmake --build --preset dev --target clang-format`, so that changed include order or line length stays formatted.
5. "Joplin" stays where it names the Joplin app, its sync format, or the user's Joplin library. Only the product name changes.
6. Also check case variants after the replacement: `git grep -n -i -E 'folio|joplin-faristol|Joplin Faristol'` in scope must return nothing.
7. Verify with a fresh configure: `cmake --preset dev --fresh`, `cmake --build --preset dev`, `ctest --preset dev --output-on-failure`. Fix assertions only to match renamed text. Never delete or skip a test.
8. If the build directory has stale `joplin-folio` artifacts, the `--fresh` configure handles CMake cache. Do not delete files outside the build directory.
9. Run `desktop-file-validate data/com.canpicasoft.faristol.desktop`.
10. Do not edit `packaging/`, `.github/`, `docs/`, `README.md`, `PRD.md`, `AGENTS.md`, `skills/`, `.ai/`, `package.json`, or `.releaserc.json`. Other tasks own them. Do not commit.

No new tests are needed: this is a rename with no change in behavior, and the existing suite covers it.
</details>
