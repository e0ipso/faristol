---
id: 1
group: "flatpak-build"
dependencies: []
status: "completed"
created: 2026-12-06
skills:
  - bash
  - flatpak
complexity_score: 5
execution_profile: "standard-implementation"
---
# Version the Flatpak build and add the bundle install check

## Objective
Change `packaging/flatpak/build.sh` to `build.sh <commit> <version> <outdir>`, build with `-DFARISTOL_VERSION=<version>` and write `faristol-<version>-x86_64.flatpak`. Add a check script beside it that installs a bundle into a fresh Flatpak user installation and checks metadata, permissions, the metainfo release version and an offscreen start. Add packaging tests for the new `build.sh` argument handling.

## Skills Required
Bash and Flatpak (`flatpak-builder`, `flatpak build-bundle`, `flatpak install --bundle`, `flatpak info`).

## Acceptance Criteria
- [x] `packaging/flatpak/build.sh "$(git rev-parse HEAD)"` (two args) exits 2 with a usage message naming `<full Git commit> <version> <output directory>`.
- [x] `build.sh <commit> 1.2 out/x` and `build.sh <commit> 1.2.0+b out/x` exit 2 before any flatpak-builder call; validation uses `packaging/scripts/native-version.sh`.
- [x] The working-copy manifest (not the checked-in one) has `-DFARISTOL_VERSION=<version>` in the `faristol` module's `config-opts`; the checked-in manifest is unchanged (`git diff --exit-code packaging/flatpak/com.canpicasoft.faristol.json`).
- [x] On this host (flatpak-builder and KDE 6.11 SDK are installed): `packaging/flatpak/build.sh "$(git rev-parse HEAD)" 0.0.0-test out/flatpak-validate` exits 0 and writes `out/flatpak-validate/faristol-0.0.0-test-x86_64.flatpak`.
- [x] `packaging/flatpak/check-bundle.sh --version 0.0.0-test --bundle out/flatpak-validate/faristol-0.0.0-test-x86_64.flatpak` exits 0 and prints `ok:` lines for metadata, permissions, metainfo release version and offscreen start. It does not touch the user's real Flatpak installation (uses a temporary `FLATPAK_USER_DIR` and `HOME`).
- [x] `npm run test:packaging` passes, including new tests for the `build.sh` usage errors and for the manifest version injection, without running flatpak-builder.
- [x] `shellcheck` (version from `tools/shellcheck.txt` if present, else the host one) reports nothing on both scripts.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- `build.sh`: three positional args. Keep the commit validation. Validate version with `packaging/scripts/native-version.sh "$version" >/dev/null` (exit 2 on failure). Make the manifest injection a separate, testable step: e.g. `jq` (check it is available, or use a small `python3`/`node` one-liner—prefer `jq` since `select` in CI already uses it) to append `-DFARISTOL_VERSION=$version` to the `config-opts` of the module whose `name` is `faristol`. Bundle name `faristol-$version-x86_64.flatpak`. Subject line can mention commit and version. Remove the two-argument form; no compatibility path.
- For testability of injection without flatpak-builder, choose one: a `--manifest-only` style is NOT wanted in production; instead factor the injection into a small script or function invocable on its own (e.g. `packaging/flatpak/versioned-manifest.sh <version> <in> <out>`), called by `build.sh`, and test that script directly. Tests must not need flatpak tools; the tool check in `build.sh` must come after argument validation so usage tests work on hosts without flatpak.
- `check-bundle.sh --version <semver> --bundle <file>` (exit 0 pass, 1 check failed, 2 usage), modelled on `packaging/scripts/check-package.sh` (`fail`/`pass` helpers, `timeout --kill-after=10 "$seconds"`, status 124 = success, same log error regex):
  1. Temporary `HOME`, `XDG_RUNTIME_DIR` (0700), `FLATPAK_USER_DIR`; clean up with a trap.
  2. Add Flathub user remote in that installation and install `org.kde.Platform//6.11` for x86_64 if needed. To avoid re-downloading the runtime, allow an optional env var (e.g. `FARISTOL_FLATPAK_RUNTIME_REPO`) is NOT required; simplest is installing from Flathub with `--noninteractive`. Alternatively, if a system installation already provides the runtime, `flatpak install --user --bundle` will use it — document whichever works.
  3. `flatpak install --user --noninteractive --bundle <file>`.
  4. `flatpak info --user com.canpicasoft.faristol` names the app, branch `stable`, arch `x86_64`.
  5. `flatpak info --user --show-permissions com.canpicasoft.faristol` matches the manifest's `finish-args` (read from `packaging/flatpak/com.canpicasoft.faristol.json` with jq): shared network+ipc; sockets fallback-x11, wayland, pulseaudio; devices dri; no `filesystems=` entry; no session/system bus `talk`/`own` beyond none. Compare normalised sets, not raw text.
  6. The exported metainfo (`$FLATPAK_USER_DIR/app/com.canpicasoft.faristol/current/active/files/share/metainfo/com.canpicasoft.faristol.metainfo.xml`) contains `<release version="$version"`.
  7. Start offscreen: `dbus-run-session -- flatpak run --user --env=QT_QPA_PLATFORM=offscreen --env=QT_QUICK_BACKEND=software com.canpicasoft.faristol` under `timeout`; 124 = pass; then grep the log with the `check-package.sh` error regex.
- Check whether the metainfo release version comes from `FARISTOL_VERSION` (see `cmake/FaristolVersion.cmake` and `data/*.metainfo.xml*`). If metainfo releases are a fixed list in the source file, confirm how the native check passes with `FARISTOL_VERSION` and mirror it.

## Input Dependencies
None.

## Output Artifacts
- `packaging/flatpak/build.sh` (new interface), the injection helper, `packaging/flatpak/check-bundle.sh`, tests in `packaging/packaging.test.mjs`.
- Task 3 calls `build.sh "$GITHUB_SHA" "$VERSION" <dir>` and `check-bundle.sh --version "$VERSION" --bundle <file>`. Report the exact paths and arguments.

## Implementation Notes
<details>
<summary>Detailed guidance</summary>

- Read `packaging/scripts/check-package.sh`, `packaging/scripts/native-version.sh` and the existing tests in `packaging/packaging.test.mjs` first and match their style (header comment documenting usage and exit codes, `set -euo pipefail`).
- Test philosophy: write a few tests, mostly integration. Test the usage errors (missing version, invalid version, two args) and that the injection helper produces a manifest whose `faristol` module has the version flag while other modules are untouched. Do not test flatpak itself; do not add tests for trivial things. `formats.tsv` stays at three formats.
- The real build takes a while (minutes). Run it once, in the background if needed, and keep its output dir `out/flatpak-validate` (ignored by git — confirm with `git check-ignore out/`).
- Do not change manifest runtime, sources or permissions.
- Do not edit docs; task 4 does.
</details>
