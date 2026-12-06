---
id: 4
group: "docs"
dependencies: [1, 3]
status: "completed"
created: 2026-12-06
skills:
  - technical-writing
complexity_score: 3
execution_profile: "docs-and-config"
---
# Document the Flatpak release asset and the new build interface

## Objective
Update `README.md` and `packaging/flatpak/README.md` so users install the Flatpak from GitHub Releases and contributors use the new `build.sh <commit> <version> <outdir>` form and the check script. Check `AGENTS.md`.

## Skills Required
Technical writing (Markdown).

## Acceptance Criteria
- [x] `README.md` "Flatpak on KDE Plasma" tells users to add Flathub for the runtime and run `flatpak install --user --bundle faristol-<version>-x86_64.flatpak` from the GitHub release, verify with `SHA256SUMS` (`sha256sum -c --ignore-missing SHA256SUMS`), and links the local build guide for contributors.
- [x] `README.md` build section says GitHub Releases hosts the native packages and the Flatpak bundle.
- [x] `packaging/flatpak/README.md` shows `packaging/flatpak/build.sh "$commit" "$version" out/flatpak` (e.g. `version=$(jq -r .version package.json)`), the bundle name `faristol-$version-x86_64.flatpak`, that the version is passed to CMake as `FARISTOL_VERSION`, and how to run the check script. Install commands use the version-based name. No text still says the bundle is named by commit or that CMake reads `package.json`.
- [x] `git grep -n 'faristol-\$commit\|build.sh "\$commit" out' -- '*.md'` (excluding `.ai/`) returns nothing.
- [x] `AGENTS.md` is checked; update it only if it documents the release asset list or `build.sh` arguments, and state which.
- [x] Flathub is not mentioned as a distribution channel.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
Keep the existing tone: short, direct sentences. Follow the repo's documentation style. Check links resolve to existing anchors/files.

## Input Dependencies
Task 1 (script names and arguments), task 3 (asset label and file name).

## Output Artifacts
Updated `README.md`, `packaging/flatpak/README.md`, possibly `AGENTS.md`.

## Implementation Notes
<details>
<summary>Detailed guidance</summary>

- Read the current `README.md` sections around "Flatpak on KDE Plasma" and "Build the Flatpak", and all of `packaging/flatpak/README.md`.
- Read the final `packaging/flatpak/build.sh` and check script from task 1 to get exact usage.
- The links to the archived plan 01 in `packaging/flatpak/README.md` can stay.
</details>
