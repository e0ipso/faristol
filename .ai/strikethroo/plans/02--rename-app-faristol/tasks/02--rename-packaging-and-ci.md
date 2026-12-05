---
id: 2
group: "packaging-rename"
dependencies: [1]
status: "completed"
created: 2026-12-05
skills:
  - linux-packaging
  - github-actions
complexity_score: 5
execution_profile: "standard-implementation"
---
# Rename packaging, CI, and release configuration to Faristol

## Objective
Remove every `Folio`/`folio`/`joplin-folio` name from `packaging/`, `.github/`, `.releaserc.json`, `package.json`, and `package-lock.json`. Rename files with `git mv`. Packaging and release tests must pass with unchanged assertion strength.

## Skills Required
Linux packaging (Flatpak, RPM, Debian, Arch, AppStream) and GitHub Actions / semantic-release configuration.

## Acceptance Criteria
- [ ] `git grep -n -i folio -- packaging .github .releaserc.json package.json package-lock.json` returns nothing.
- [ ] `git ls-files packaging .github | grep -i folio` returns nothing.
- [ ] `git grep -n -E 'joplin-faristol|Joplin Faristol' -- packaging .github` returns nothing.
- [ ] `npm run test:packaging` and `npm run test:release` exit 0.
- [ ] `grep -E '"id"|"command"' packaging/flatpak/com.canpicasoft.faristol.json` shows `com.canpicasoft.faristol` and `faristol`.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- `git mv packaging/flatpak/com.canpicasoft.joplin-folio.json packaging/flatpak/com.canpicasoft.faristol.json`; `git mv packaging/rpm/joplin-folio.spec packaging/rpm/faristol.spec`; any other `folio` file name under `packaging/`.
- Flatpak `id`, `command`, module names, build options (`FOLIO_*` → `FARISTOL_*`). RPM `Name`. Debian `control`, `rules`, `copyright`, `install` files. Arch `PKGBUILD`. `installed-files.txt`, `formats.tsv`, `runtime-modules.txt`. `packaging/scripts/*`, `packaging/ci/*` scripts and Dockerfiles, `packaging/flatpak/build.sh`, `packaging/smoke/*`. Container label `com.canpicasoft.folio.package-inputs` → `com.canpicasoft.faristol.package-inputs`.
- `.github/workflows/ci.yml`: image, user, group, cache keys, artifact names (`folio-ci`, `folio-package-*`, `folio-release-*`).
- `.releaserc.json` and `package.json`: repository URLs → `https://github.com/e0ipso/faristol`, package name → `faristol-dev`, description text. Regenerate `package-lock.json` with `npm install` (never edit it by hand).
- `packaging/packaging.test.mjs` and `packaging/ci/*.test.mjs`: change only the expected names and paths.
- Excluded: `packaging/flatpak/README.md` prose is owned by task 3, but update any file names or commands in it that the rename invalidates only if task 3 has not done so. Prefer leaving it to task 3.

## Input Dependencies
Task 1: target `faristol`, app ID `com.canpicasoft.faristol`, data files `data/com.canpicasoft.faristol.*`, CMake variables `FARISTOL_*`.

## Output Artifacts
Packaging and CI that build and ship `faristol` / `com.canpicasoft.faristol`.

## Implementation Notes
<details>
<summary>Detailed steps</summary>

1. List files: `git grep -l -i folio -- packaging .github .releaserc.json package.json`.
2. `git mv` the renamed files first (see Technical Requirements).
3. Replace in THIS ORDER: `joplin-folio` → `faristol`, `Joplin Folio` → `Faristol`, `JoplinFolio` → `Faristol`, `FOLIO` → `FARISTOL`, `Folio` → `Faristol`, `folio` → `faristol`. Use `sed -i` on the listed files. Review the diff: "Joplin" stays where it names the Joplin app or its data.
4. Check the names match what task 1 produced (`git ls-files data`, `grep -n 'add_executable\|project(' CMakeLists.txt src/CMakeLists.txt`, CMake variables in `cmake/FaristolVersion.cmake`).
5. Run `npm install` to regenerate `package-lock.json`. Confirm `git diff package-lock.json` only changes the name fields.
6. Run `npm run test:packaging` and `npm run test:release`. If a test fails, fix the expected names, never the assertion structure. Never skip or delete a test.
7. Do not edit files outside the paths listed here. Do not commit.

No new tests are needed: this is a rename and the existing packaging tests assert the names.
</details>
