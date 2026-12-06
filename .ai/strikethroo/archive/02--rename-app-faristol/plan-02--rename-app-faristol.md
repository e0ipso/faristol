---
id: 2
summary: "Rename the app from Joplin Folio (Folio) to Faristol across code, build, packaging, docs, and AI guidance"
created: 2026-12-05
---

# Plan: Rename Joplin Folio to Faristol

## Original Work Order

> /st-create-plan to rename the app to Faristol.

## Plan Clarifications

| Question | Answer |
| --- | --- |
| How deep does the rename go? | Everything. Rename the user-facing name, app ID, binary, and packaging. Also rename all internal `Folio` identifiers: C++ classes and files, CMake variables and targets, the QML module URI, the `folio-api` skill, CI names, and media. No mixed naming stays. |
| Is backwards compatibility required? | No. Nothing has been released (version 0.1.0, no tags). Data, cache, and settings paths move with the new app name. There is no migration. Old data stays at the old path. |
| Which identifiers? | App ID `com.canpicasoft.faristol`. Binary, RPM, Debian, and Arch package, and Flatpak command `faristol`. Display name `Faristol`. |
| GitHub repository? | Change the in-repo URLs from `e0ipso/joplin-folio` to `e0ipso/faristol`. The user renames the GitHub repository before merge. The plan does not rename it. |
| AI records under `.ai/`? | Update the kenkeep nodes and the Strikethroo config. Do not change the archived plans. |
| Approval of resolved scope | Approved by the user on 2026-12-05. |

## Executive Summary

The app is now called "Joplin Folio" (short name "Folio"). It becomes "Faristol". The name occurs at four levels: visible text (UI strings, metainfo, docs), platform identifiers (app ID `com.canpicasoft.joplin-folio`, binary `joplin-folio`, package names, Flatpak manifest), build and code identifiers (`Folio*` classes and files, `FOLIO_*` CMake variables, the `folio-library` target, the `com.canpicasoft.folio` QML module and resource prefixes), and tooling (CI image and cache names, the `folio-api` agent skill, kenkeep guidance). The rename covers all four levels, so no stale or mixed naming remains.

This is a mechanical rename with no change in behavior. Do it in layers. Each layer must build and pass its tests before the next layer starts. Then a repository-wide search must find no `folio` outside the allowed exceptions. A layered approach keeps each diff reviewable and makes it easy to find the step that broke a build.

The word "Joplin" stays wherever it names the Joplin application, its sync-folder format, or the user's Joplin library. Faristol is still a Joplin client. Only the product name changes.

## Context

### Current State vs Target State

| Current State | Target State | Why? |
| --- | --- | --- |
| Display name "Joplin Folio", short name "Folio" in UI strings, `tr()`/`qsTr()` text, metainfo, and docs | "Faristol" everywhere | The product is renamed |
| `app.setApplicationName("Joplin Folio")`, `setDesktopFileName("com.canpicasoft.joplin-folio")` in `src/main.cpp` | `"Faristol"`, `"com.canpicasoft.faristol"` | Qt derives data, cache, and settings paths and the window-to-desktop-file mapping from these |
| `data/com.canpicasoft.joplin-folio.{desktop,metainfo.xml,svg}` | `data/com.canpicasoft.faristol.{desktop,metainfo.xml,svg}` | The app ID must match across desktop entry, AppStream, icon, and Flatpak |
| Executable target and binary `joplin-folio`; `project(JoplinFolio)` | Target and binary `faristol`; `project(Faristol)` | Binary and package names follow the product |
| `packaging/flatpak/com.canpicasoft.joplin-folio.json`, `packaging/rpm/joplin-folio.spec`, Debian `control`, Arch `PKGBUILD`, `installed-files.txt`, `formats.tsv` | Faristol names and paths | Distribution packages must install and ship under the new name |
| `src/Folio*.{h,cpp}` classes (`FolioServer`, `FolioMcpTools`, `FolioApiHost`, …), `tests/folioapiservertest.cpp` | `Faristol*` classes and files, `tests/faristolapiservertest.cpp` | No mixed naming in code |
| CMake `FOLIO_VERSION`, `FOLIO_FLATPAK_THEME`, `folio_resolve_version`, `cmake/FolioVersion*.cmake`, `folio-library` target | `FARISTOL_*`, `faristol_*`, `cmake/FaristolVersion*.cmake`, `faristol-library` | Build identifiers follow the product name |
| QML module `com.canpicasoft.folio` (and `.markdown`), resource prefixes `/folio/...` | `com.canpicasoft.faristol`, `/faristol/...` | Internal URIs follow the product name |
| CI names `folio-ci`, `folio-package-*`, `folio-release-*`; container label `com.canpicasoft.folio.*` | `faristol-ci`, `faristol-package-*`, `faristol-release-*`, `com.canpicasoft.faristol.*` | CI and packaging tooling consistency |
| Temporary names `joplin-folio-download-XXXXXX`, `<id>.md.folio-tmp-*` | `faristol-download-XXXXXX`, `<id>.md.faristol-tmp-*` | Files the app writes carry its name |
| `skills/folio-api` with `scripts/folio.py`, `name: folio-api` | `skills/faristol-api` with `scripts/faristol.py`, `name: faristol-api` | The agent-facing skill names the product |
| Repo URLs `github.com/e0ipso/joplin-folio` in README, metainfo, `package.json`, `.releaserc.json`, packaging | `github.com/e0ipso/faristol` | The user renames the repository |
| `package.json` name `joplin-folio-dev` | `faristol-dev` | Tooling name consistency |
| README, PRD, AGENTS.md, `docs/`, packaging READMEs, Strikethroo config, and kenkeep nodes say Folio | Say Faristol | Docs and AI guidance must match the code |
| Working tree has an uncommitted change, not made by this plan: media renamed `docs/media/folio-*` → `faristol-*`, screenshots refreshed, README partly updated | The change is kept and completed | Do not redo or overwrite that work |

### Background

- No release exists, so no installed user base needs a migration. With the new `applicationName`, Qt resolves `AppLocalDataLocation`, `CacheLocation`, and the `QSettings` file under "Faristol". Existing developer data under "Joplin Folio" is ignored. This is accepted.
- `cmake/FolioVersion.cmake` and `cmake/FolioVersionTest.cmake` resolve the version from `package.json` and write it into the AppStream file. The CTest suite runs them. Rename their variables together with the call sites in `CMakeLists.txt`, `src/CMakeLists.txt`, packaging scripts, and the Flatpak manifest.
- `packaging/packaging.test.mjs` and `packaging/ci/*.test.mjs` assert file names, package names, and URLs. These tests must change with the packaging files. Do not weaken them.
- At plan time, about 180 tracked files contain `Folio`/`folio` and 49 contain `joplin-folio`. Most are in `src/`, `tests/`, and `packaging/`.
- The branch `feature/1--flatpak-distribution` and the checkout directory `joplin-folio` are outside this plan's scope.

## Architectural Approach

Rename in layers, from identifiers that other code depends on to text that depends on nothing. Build and test after each layer. Use `git mv` for every file rename so that history follows the files. Use whole-word, case-aware replacements: `Folio` → `Faristol`, `folio` → `faristol`, `FOLIO` → `FARISTOL`, `joplin-folio` → `faristol`, `Joplin Folio` → `Faristol`, `JoplinFolio` → `Faristol`. Review each match against the "Joplin stays" rule. Do the `joplin-folio` and `Joplin Folio` replacements before the plain `folio` replacement. If you do them in the other order, the result is `joplin-faristol`.

```mermaid
flowchart TD
    A[Build system and version modules] --> B[C++ sources, QML module URI, resources]
    B --> C[Tests]
    A --> D[App ID data files and packaging]
    D --> E[CI workflow and release config]
    B --> F[Agent skill folio-api]
    C --> G[Docs, README, PRD, AGENTS.md]
    E --> G
    F --> G
    G --> H[Strikethroo config and kenkeep nodes]
    H --> I[Repository-wide residue check and full verification]
```

### Build System and Version Modules

**Objective**: Rename the identifiers that every other layer references.

Rename `cmake/FolioVersion.cmake` and `cmake/FolioVersionTest.cmake` to `Faristol*`. Rename the `FOLIO_*` cache variables and `folio_*` functions to `FARISTOL_*` and `faristol_*`. Change `project(JoplinFolio)` to `project(Faristol)`. Rename the executable target `joplin-folio` to `faristol` and the library target `folio-library` to `faristol-library`. Update `CMakePresets.json` and `packaging/smoke/CMakeLists.txt` if they reference these names. The compile definition `FOLIO_VERSION_STRING` becomes `FARISTOL_VERSION_STRING`.

### C++ Sources, QML, and Resources

**Objective**: Remove the old name from code, user-visible strings, and runtime identifiers.

- `git mv` each `src/Folio*.{h,cpp}` to `src/Faristol*.{h,cpp}`. Rename the classes, the include guards or `#pragma once` users, the `#include` lines, and the `src/CMakeLists.txt` source lists.
- In `src/main.cpp`, set `applicationName` to `"Faristol"` and `desktopFileName` to `"com.canpicasoft.faristol"`. Keep the organization name and domain.
- Rename the QML module URIs `com.canpicasoft.folio` and `com.canpicasoft.folio.markdown` to `com.canpicasoft.faristol` and `com.canpicasoft.faristol.markdown`, their output directories, every QML `import`, and the resource prefixes `/folio/search` and `/folio/attachments` with their resource names.
- Change every `tr()`, `qsTr()`, and `QCoreApplication::translate()` string that names Folio to name Faristol. Change temporary-file templates (`joplin-folio-download-XXXXXX`, `.folio-tmp`) and any MCP server name, OAuth issuer, or TLS identity subject that contains the old name.

### Tests

**Objective**: Keep the test suite consistent with the renamed code.

Rename `tests/folioapiservertest.cpp` and any test targets, fixtures, expected strings, and `tests/bench` references. Tests that assert user-visible text must assert the new text. Fix assertions so that they match the renamed behavior. Do not delete or skip them.

### App ID Data Files and Packaging

**Objective**: Ship and install the app under `com.canpicasoft.faristol` and `faristol`.

- `git mv` `data/com.canpicasoft.joplin-folio.{desktop,metainfo.xml,svg}` to the `faristol` names. Update `Exec=`, `Icon=`, `Name=`, the AppStream `<id>`, `<name>`, `<launchable>`, `<binary>`, summary and description text, screenshot and URL entries.
- `git mv` `packaging/flatpak/com.canpicasoft.joplin-folio.json` and `packaging/rpm/joplin-folio.spec`. Update the Flatpak `id`, `command`, module names, and build options. Update the RPM `Name`, the Debian `control`/`rules`/`copyright`, the Arch `PKGBUILD`, `installed-files.txt`, `formats.tsv`, `runtime-modules.txt`, the `packaging/scripts/*` and `packaging/ci/*` scripts and Dockerfiles, `packaging/flatpak/build.sh`, and the container label `com.canpicasoft.folio.package-inputs`.
- Update `packaging/packaging.test.mjs` and `packaging/ci/*.test.mjs` with the new expected names.

### CI Workflow and Release Config

**Objective**: CI builds, caches, and publishes under the new name.

In `.github/workflows/ci.yml`, rename the image, user, group, cache keys, and artifact names (`folio-ci`, `folio-package-*`, `folio-release-*`). In `.releaserc.json` and `package.json`, set `repositoryUrl` and other repository URLs to `https://github.com/e0ipso/faristol`, and set the package name to `faristol-dev`. Regenerate `package-lock.json` with `npm install` so that its top-level name matches. Do not edit the lock file by hand.

### Agent Skill

**Objective**: The skill that agents use to reach the app's API has the new name.

`git mv skills/folio-api skills/faristol-api` and `scripts/folio.py` → `scripts/faristol.py`. Update the `name:` frontmatter, the description, the reference docs, and any entry in `skills-lock.json` that points at the local skill.

### Documentation and AI Guidance

**Objective**: Every human-facing and agent-facing document uses the new name.

Update `README.md` (complete the in-progress change; anchors such as `#install-folio` become `#install-faristol`), `PRD.md`, `AGENTS.md`, `docs/**` (API docs, research, design, and tools docs), `packaging/flatpak/README.md`, `.ai/strikethroo/config/STRIKETHROO.md` (the "Joplin Folio development" section), and every `.ai/kenkeep/nodes/**` file and `.ai/kenkeep/*.md` index that names Folio. Regenerate the kenkeep indexes with kenkeep's own tooling if it has an index generator. Do not change `.ai/strikethroo/archive/**`.

## Risk Considerations and Mitigation Strategies

<details>
<summary>Technical Risks</summary>

- **Replacement order produces `joplin-faristol` or breaks "Joplin" references**: A plain `folio` replacement run before the `joplin-folio` replacement corrupts compound names.
    - **Mitigation**: Replace the compound forms first (`joplin-folio`, `Joplin Folio`, `JoplinFolio`), then `Folio`/`folio`/`FOLIO`. After that, search for `joplin-faristol` and `Joplin Faristol`. The search must find nothing.
- **QML module or resource URI mismatch**: A missed `import com.canpicasoft.folio` or `qrc:/folio/...` path compiles but fails at runtime.
    - **Mitigation**: The residue search covers `.qml` files and string literals. The self-validation launches the app and checks the console for QML import or resource errors.
- **Stale build directory hides errors**: Renamed targets and cache variables can leave stale artifacts in `build/` and `out/`.
    - **Mitigation**: Configure a fresh build directory for the final verification.
</details>

<details>
<summary>Implementation Risks</summary>

- **Collision with the uncommitted media and README change**: Another change in the working tree already renames media and parts of the README.
    - **Mitigation**: Before you start, check `git status`. Keep the existing `faristol-*` media and README edits. Only complete what is left. Do not restore the `folio-*` media files.
- **Packaging tests weakened to pass**: An executor can "fix" a failing packaging test by loosening it.
    - **Mitigation**: Change only expected names and paths. The assertions must keep the same structure and strength.
- **GitHub URLs point to a repository that does not exist yet**: The in-repo URLs change before the user renames the repository.
    - **Mitigation**: This is accepted by the user. GitHub redirects old URLs after the rename. Tell the user to rename the repository before merge.
</details>

## Success Criteria

### Primary Success Criteria

1. `git grep -i folio -- ':!.ai/strikethroo/archive' ':!package-lock.json'` returns no matches, except deliberate historical references that the executor lists and justifies in the execution summary. After `npm install` regenerates `package-lock.json`, it also contains no `folio`.
2. `git ls-files | grep -i folio` returns only paths under `.ai/strikethroo/archive/`.
3. `cmake --preset dev`, `cmake --build --preset dev`, and `ctest --preset dev` succeed from a clean build directory.
4. The packaging and CI Node tests (`packaging/**/*.test.mjs`) pass.
5. The built app installs and launches as `faristol`. Its window title, About data, and first-run screen show "Faristol". It writes its data under a `Faristol` directory.
6. The Flatpak manifest, desktop file, metainfo, and icon all use `com.canpicasoft.faristol`, and `appstreamcli validate` (or `appstream-util validate-relax`) accepts the metainfo file.

## Self Validation

After all tasks are complete, run these steps and record the output:

1. Run `git grep -n -i folio -- ':!.ai/strikethroo/archive'` and `git grep -n -E 'joplin-faristol|Joplin Faristol'`. Both must return nothing, or only the justified exceptions.
2. Run `git ls-files | grep -i folio` and confirm that only archive paths remain.
3. Configure a fresh build directory (`cmake --preset dev --fresh`), build it, and run `ctest --preset dev --output-on-failure`. All tests must pass.
4. Run `npm run test:packaging` and `npm run test:release`. All tests must pass.
5. Run `desktop-file-validate data/com.canpicasoft.faristol.desktop` and `appstreamcli validate --no-net` on the built metainfo file. Both must report no errors.
6. Launch the built `faristol` binary on the headless sway session (`WAYLAND_DISPLAY=wayland-headless`) against a disposable profile. Take a screenshot of the first-run screen and the Configure page. Confirm that "Faristol" appears and "Folio" does not. Check stderr for QML import or `qrc:` resource errors.
7. After launch, list `~/.local/share/Can Picasoft/` (or the path that `QStandardPaths::AppLocalDataLocation` gives) and confirm that a `Faristol` directory was created.
8. Run `grep -E '"id"|"command"' packaging/flatpak/com.canpicasoft.faristol.json` and confirm `com.canpicasoft.faristol` and `faristol`.

## Documentation

Yes, this plan must update documentation and AGENTS.md:

- `README.md`: product name, install anchors, repository URLs. Complete the in-progress edits.
- `PRD.md`, `docs/**`, `packaging/flatpak/README.md`: product name, binary name, app ID.
- `AGENTS.md`: every product, target, or skill name that it mentions.
- `.ai/strikethroo/config/STRIKETHROO.md`: rename the "Joplin Folio development" section.
- `.ai/kenkeep/nodes/**` and the kenkeep index files: class names, file names, and product name.
- `skills/faristol-api/**`: skill name, description, and references.

## Resource Requirements

### Development Skills

- CMake and Qt 6 / Kirigami (QML module URIs, `qt_add_qml_module`, resources, `QStandardPaths`).
- Linux packaging: Flatpak manifests, RPM spec, Debian packaging, Arch `PKGBUILD`, AppStream and desktop-entry specs.
- GitHub Actions and semantic-release configuration.

### Technical Infrastructure

- The existing `dev` CMake preset, CTest, and Node for the packaging tests.
- `desktop-file-validate` and `appstreamcli` for metadata validation.
- The headless sway session on this machine for the launch check.

## Notes

- Out of scope: renaming the GitHub repository, the local checkout directory, or the git branch; new logo or artwork (the SVG icon is renamed, not redrawn); any data migration.
- The user must rename `e0ipso/joplin-folio` to `e0ipso/faristol` on GitHub before this work merges.

## Task Dependencies

```mermaid
graph TD
    001[Task 001: Rename build, code, tests, app ID data] --> 002[Task 002: Rename packaging, CI, release config]
    003[Task 003: Rename docs, agent skill, AI guidance]
```

## Execution Blueprint

**Validation Gates:**
- Reference: `/config/hooks/POST_PHASE.md`

### ✅ Phase 1: Code and documentation rename
**Parallel Tasks:**
- ✔️ Task 001: Rename the build system, C++/QML sources, tests, and app ID data files
- ✔️ Task 003: Rename the docs, the agent skill, and the AI guidance

### ✅ Phase 2: Packaging and CI rename
**Parallel Tasks:**
- ✔️ Task 002: Rename packaging, CI, and release configuration (depends on: 001)

### Post-phase Actions

### Execution Summary
- Total Phases: 2
- Total Tasks: 3

## Execution Summary

**Status**: ✅ Completed Successfully
**Completed Date**: 2026-12-06

### Results
Joplin Folio is now Faristol at every level: build system, C++/QML sources, tests, app ID data files (`com.canpicasoft.faristol`), packaging and CI, the `faristol-api` skill, docs, and AI guidance. Commits on `feature/2--rename-app-faristol`: `21e747d` (phase 1, tasks 1 and 3), `b055d25` (phase 2, task 2), `7363d14` (review fixes).

Self Validation evidence:
1. `git grep -n -i folio -- ':!.ai/strikethroo/archive' ':!.ai/strikethroo/plans'` and `git grep -n -E 'joplin-faristol|Joplin Faristol'`: no matches.
2. `git ls-files | grep -i folio`: only `.ai/strikethroo/archive` and this plan's directory.
3. Fresh configure, build, and `ctest --preset dev`: 100% tests passed, 0 failed out of 33 (re-run after the review fixes).
4. `npm run test:packaging`: 11 pass, 0 fail. `npm run test:release`: 38 pass, 0 fail.
5. `desktop-file-validate data/com.canpicasoft.faristol.desktop`: no output, exit 0. `appstreamcli validate --no-net` on the built metainfo: "Validation was successful."
6. `build/dev/bin/faristol` launched on wayland-headless with a disposable profile. The first-run screen shows "Faristol" and "Configure Faristol…". Stderr has no QML import or `qrc:` errors. The Configure page screenshot was not taken (it needs input automation).
7. The app wrote `~/.config/Can Picasoft/Faristol.conf` and `~/.cache/Can Picasoft/Faristol`. No app-data directory appears until a library opens.
8. The Flatpak manifest has `"id": "com.canpicasoft.faristol"` and `"command": "faristol"`.

Justified exceptions to Success Criterion 1:
- This plan and its task files under `.ai/strikethroo/plans/02--rename-app-faristol/` name the old identifiers because they define the rename. They move to the archive, which the criterion excludes.
- `docs/design/Library.png`, `Notebook hierarchy.png`, and `Notebook.png` are design mockups whose title bars show "Joplin Folio". The plan excludes new artwork; they stay as historical design references.

### Noteworthy Events
- The working tree had an uncommitted media, screenshot, and README change outside `.ai/strikethroo`. The user chose to include it in this work. It was stashed for branch creation and restored on the feature branch.
- A T3 server restart interrupted task 1 after its renames. The agent was resumed and finished verification.
- On this host, `cmake --preset dev --fresh` cannot find Qt6HttpServer without four `-D` flags that point at SDK and OpenSSL roots under `/tmp`. The task 1 agent reported that HEAD fails the same way (not independently verified).
- commitlint rejects co-author trailers, so commits carry none.
- Stderr shows two `Main.qml` Shortcut warnings ("Only binding to one of multiple key bindings"). They are not import or resource errors.
- Code review gate result: `{"kind":"reviewed","harness":"codex","baseCommit":"796ec4b823dbce4a83a231b6a6ab096f74322f81","reviewFile":"/home/e0ipso/workspace/apps/joplin-folio/.ai/strikethroo/plans/02--rename-app-faristol/review/review.xml","verdict":{"kind":"review-recorded"},"counts":{"total":7,"critical":0,"major":0,"minor":7,"info":0,"unlabelled":0},"detail":"The reviewer raised 7 finding(s) (7 minor). They are recorded, not applied: read them and decide which to act on. See /home/e0ipso/workspace/apps/joplin-folio/.ai/strikethroo/plans/02--rename-app-faristol/review/findings.json.","action":"continue","codeReview":"Address; Harness: codex; model: CLI-selected (exact model unknown). Findings: 7."}`
- Findings acted on: stale kenkeep indexes (rebuilt), AppStream screenshots pinned to the old commit (repinned to `21e747d`), the research report's `source_application` value (now states the tested revision's app ID without inventing a value), and the attachment fixture length (21 → 24 bytes).
- Findings not acted on: plan and task self-references (recorded as exceptions above); PRD design PNGs (out of scope, recorded above); `package.json` repository URL (the base file had no `repository` field, so adding one is new metadata, not a rename).

### Necessary follow-ups
- Rename the GitHub repository `e0ipso/joplin-folio` to `e0ipso/faristol` before merge.
- Merge without squashing, or repin the AppStream screenshot URLs after merge, so `21e747d` stays reachable.
- `kenkeep doctor` warns that 17 nodes may describe code changed since curation; run `npx kenkeep freshness --verbose`.
