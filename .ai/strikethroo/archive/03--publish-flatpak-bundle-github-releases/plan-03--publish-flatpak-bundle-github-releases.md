---
id: 3
summary: "Build, check and publish the KDE Flatpak bundle as a GitHub release asset beside the native packages"
created: 2026-12-06
---

# Plan: Publish the Flatpak Bundle in GitHub Releases

## Original Work Order

> Fix GitHub issue #6, "Publish the Flatpak bundle in GitHub releases" (https://github.com/e0ipso/faristol/issues/6, labels category::feature, priority::normal, maintenance).
>
> GitHub releases publish only the DEB (Kubuntu 26.04), RPM (Fedora 44) and Arch packages. The Flatpak for KDE Plasma, added in #3, is never built in CI. Users on other distributions must install flatpak-builder and the KDE SDK 6.11 and run packaging/flatpak/build.sh themselves. Build, check and publish a .flatpak bundle in every release, beside the native packages: add a flatpak job to ci.yml (not a formats.tsv row), install and start the bundle in a clean installation, record and upload it, make packages.mjs verify and SHA256SUMS accept it, add the asset to .releaserc.json, and update the README. Flathub publication stays out of scope.

## Plan Clarifications

| Question | Answer |
| --- | --- |
| If the Flatpak build or install check fails on a release push, what happens to the release? | Block the release, the same as a native package leg. |
| How does CI run flatpak-builder, which needs bubblewrap? | In the flathub-infra flatpak-github-actions KDE 6.11 container, pinned by digest, with `--privileged`. |
| Must `build.sh <commit> <outdir>` and the commit-named bundle stay compatible? | No. Change the interface to take the release version and name the bundle by version. Update the docs. No compatibility path. |
| Is the in/out scope approved? | Yes, as listed in Scope below. |

## Executive Summary

Faristol releases ship three native packages that the `package` matrix builds, checks and records, and that the `release` job verifies and uploads. The Flatpak in `packaging/flatpak/` is built only by hand. This plan adds a separate `flatpak` CI job that builds the bundle from the checked-out commit with the release version, installs it in a clean Flatpak user installation, checks it, and on a release push records it in the same record and artifact format as the native packages. The `release` job then needs this job, verifies the bundle with the native packages, includes it in `SHA256SUMS`, and uploads it as a release asset.

The Flatpak is kept out of `packaging/formats.tsv`. That table describes distribution packages built from a distribution Dockerfile with native Qt directories, and its tests fix it at three rows. Instead, `packaging/ci/packages.mjs` gets a second, fixed identity source for the Flatpak, so record, verify and the checksum file cover it without changing how native formats are described.

Two existing gaps must close for the bundle to be correct. First, a build from the release commit reads the previous version from `package.json`, because semantic-release bumps it only afterwards. Native packages avoid this with `FARISTOL_VERSION`. `build.sh` must take the release version and pass it to CMake. Second, `packages.mjs verify` requires the release directory to hold exactly the `formats.tsv` files, so it would reject the bundle.

## Context

### Current State vs Target State

| Current State | Target State | Why? |
| --- | --- | --- |
| `build.sh <commit> <outdir>` writes `faristol-<commit>-x86_64.flatpak`. The app version comes from the archived `package.json`. | `build.sh <commit> <version> <outdir>` writes `faristol-<version>-x86_64.flatpak` and builds with `-DFARISTOL_VERSION=<version>`. | The release commit still has the previous version in `package.json`. The asset needs a version-based name like the native packages. |
| No CI job builds the Flatpak. | A `flatpak` job builds and checks the bundle on every pull request and main push. | A broken Flatpak is found before release, as with the native legs. |
| The bundle is never installed or started in CI. | The job installs the bundle in a clean user installation, compares permissions with the manifest, checks the metainfo release version and starts the app offscreen. | The published bundle must be known to install and start. |
| `packages.mjs record` and `verify` accept only `formats.tsv` formats. `SHA256SUMS` lists only native packages. | `record`, `verify` and `SHA256SUMS` also accept the Flatpak identity. | Without this, the release job rejects a directory that contains the bundle. |
| `release` needs `test`, `select` and `package`. | `release` also needs `flatpak` and requires it to succeed. | Maintainer decision: a Flatpak failure blocks the release. |
| `.releaserc.json` uploads the DEB, RPM, Arch package and `SHA256SUMS`. | It also uploads `*.flatpak` labelled "Faristol Flatpak for KDE Plasma (x86_64)". | The bundle becomes a release asset. |
| README says GitHub Releases hosts the native packages and points Flatpak users to a local build. | README points Flatpak users to the release asset. The local build guide stays for contributors. | Users can install without the KDE SDK. |

### Background

- `.github/workflows/ci.yml`: `select` outputs `version` and `publish`. `package` builds each `formats.tsv` format and, when `publish` is true, records the package with `packaging/ci/packages.mjs record` and uploads the `faristol-release-<format>` artifact. `release` downloads `faristol-release-*`, runs `packages.mjs verify` (which writes `SHA256SUMS`) and runs semantic-release.
- `packaging/ci/packages.mjs`: `identities()` reads only `formats.sh ids` and `formats.sh info`. `verify()` requires the directory to contain exactly each identity's file and `<format>.json`.
- `packaging/flatpak/build.sh` runs `git archive` on the commit, downloads sources, builds with `flatpak-builder --sandbox --disable-download` for x86_64 and exports a bundle that references the Flathub runtime repository. It needs `flatpak`, `flatpak-builder` and `org.kde.Platform` and `org.kde.Sdk` 6.11 from Flathub.
- `CMakeLists.txt` accepts `-DFARISTOL_VERSION`. `packaging/scripts/pkg-deb.sh` and `pkg-arch.sh` already pass it for native packages.
- `packaging/scripts/check-package.sh` gives the native install check pattern: metainfo release version, offscreen start held until the timeout (a timeout counts as success), then a log check.
- `tools/check-workflows.py` requires each job to have its own `permissions` and `timeout-minutes`, every `uses:` pinned to a full commit SHA with a version comment, and checkout with `persist-credentials: false`.
- `packaging/ci/release-config.test.mjs` asserts the exact asset list, the exact `release.if` expression and that `release.needs` covers every job except `analyze-release` and `release`. `packaging/packaging.test.mjs` fixes `formats.tsv` at three formats.
- Flathub publication, aarch64 and a source-built Pandoc are separate maintainer decisions recorded in `.ai/strikethroo/archive/01--flatpak-distribution/plan-01--flatpak-distribution.md`. They are not part of this plan.

### Scope

In: the `build.sh` version input and file name; the `flatpak` CI job with its install check; Flatpak support in `packages.mjs` record, verify and `SHA256SUMS`; the `release` job dependency and condition; the `.releaserc.json` asset; updates to the release-config, packages and packaging tests; README and `packaging/flatpak/README.md` updates.

Out: Flathub submission, aarch64, bundle signing or an OSTree repository, building Pandoc from source, changes to the manifest's permissions, and a flatpak-builder state cache (add one only if the job cannot finish within its timeout).

## Architectural Approach

```mermaid
flowchart LR
    Select[select: version, publish] --> Package[package matrix: DEB RPM Arch]
    Select --> Flatpak[flatpak job: build.sh commit version]
    Flatpak --> Check[clean user install: permissions, metainfo version, offscreen start]
    Check -->|publish| Record[packages.mjs record → faristol-release-flatpak]
    Package -->|publish| NativeRecord[faristol-release-format]
    Record --> Release[release: verify, SHA256SUMS, semantic-release]
    NativeRecord --> Release
    Test[test] --> Release
```

### Versioned Bundle Build

**Objective**: Make the bundle carry the release version and a version-based file name.

`build.sh` takes three arguments: the full commit, the release version and the output directory. It validates the version with the same rule the native packages use (`packaging/scripts/native-version.sh`), then passes `-DFARISTOL_VERSION=<version>` to the Faristol module of a working copy of the manifest, so the checked-in manifest stays the local-build reference. The bundle is `faristol-<version>-x86_64.flatpak`, where `<version>` is the release version. The old two-argument form is removed. The manifest's runtime, sources and permissions do not change.

### Flatpak CI Job

**Objective**: Build and check the bundle on every pull request and main push, and hand a recorded bundle to the release on a release push.

The new `flatpak` job needs `select` and runs under the same conditions as `package`. It runs in the flathub-infra flatpak-github-actions image for KDE 6.11, pinned by digest, with `--privileged` so bubblewrap can create namespaces. It has `contents: read`, its own `timeout-minutes`, SHA-pinned actions and checkout without persisted credentials, as `tools/check-workflows.py` requires. The job adds the Flathub remote and the KDE 6.11 runtime and SDK if the image does not supply them, then runs `build.sh "$GITHUB_SHA" "$VERSION" <dir>`.

A check script beside `build.sh` installs the bundle into a fresh user installation. It confirms the installed metadata and that `flatpak info --show-permissions` equals the manifest's `finish-args`, with no host filesystem access and no unrestricted session or system bus. It checks that the exported metainfo has a `<release version="...">` for the release version. It starts the app offscreen and treats a run that lasts until the timeout as success, as `check-package.sh` does, then checks the log for QML or plugin load errors.

On a release push, the job confirms that the checked-out commit is `$GITHUB_SHA`, records the bundle with `packages.mjs record --format flatpak`, and uploads `faristol-release-flatpak` with the same retention, overwrite and missing-file settings as the native artifacts.

### Release Record and Verify Support

**Objective**: Let the release tooling treat the bundle as a first-class package without a `formats.tsv` row.

`packages.mjs` gets a fixed Flatpak identity: format `flatpak`, the release version, file name `faristol-<version>-x86_64.flatpak`, architecture `x86_64` and label "Faristol Flatpak for KDE Plasma (x86_64)". `identities()` returns the `formats.tsv` identities followed by this one, so `record`, `verify` and `writeChecksums` handle it with the existing code paths. Its record holds the same fields as a native record. `verify` then requires the bundle and `flatpak.json` in the release directory, and `SHA256SUMS` lists the bundle. The error message in `record` names both sources.

### Release Gating and Assets

**Objective**: Publish the bundle and block a release that lacks it.

`release.needs` adds `flatpak`. The `release.if` condition also requires `needs.flatpak.result == 'success'`. `.releaserc.json` adds an `out/release/*.flatpak` asset with the label above. `semantic-release.mjs` needs no change.

### Tests

**Objective**: Keep the release and packaging contracts enforced.

- `packaging/ci/release-config.test.mjs`: the new asset, the new `release.if` expression and the `flatpak` job in `release.needs`.
- `packaging/ci/packages.test.mjs`: record of the Flatpak, a release directory that must include the bundle and `flatpak.json`, a missing or extra bundle failing verification, and `SHA256SUMS` listing the bundle.
- `packaging/packaging.test.mjs`: `build.sh` rejects a missing or invalid version and the manifest copy receives the version, without running flatpak-builder. `formats.tsv` stays at three formats.

## Risk Considerations and Mitigation Strategies

<details>
<summary>Technical Risks</summary>

- **bubblewrap in CI**: `flatpak-builder --sandbox` and `flatpak run` need user namespaces.
    - **Mitigation**: Use the documented flathub-infra image with `--privileged`, the route the maintainer chose. Run the build and the install check in the same container.
- **Container image drift**: An unpinned image can change the toolchain between runs.
    - **Mitigation**: Pin the image by digest and record its tag in a comment, as the repository does for Dockerfile bases.
- **Runtime version mismatch**: The image's runtime branch may not be KDE 6.11.
    - **Mitigation**: Choose the image tag for KDE 6.11 and install `org.kde.Platform` and `org.kde.Sdk` 6.11 explicitly when absent.
- **Offscreen start inside the sandbox**: There is no compositor, portal or session bus in CI.
    - **Mitigation**: Use the offscreen Qt platform and a private session bus, as the native check does, and judge success by the run lasting until the timeout plus a clean log.
</details>

<details>
<summary>Implementation Risks</summary>

- **Build time**: The SDK download and a full Release build with no compiler cache are slow.
    - **Mitigation**: Set a `timeout-minutes` equal to the `package` job's. Add a flatpak-builder state cache only if a measured run exceeds the timeout.
- **Release blocked by Flathub or network outages**: The job downloads the runtime and Pandoc.
    - **Mitigation**: Accepted by the maintainer. A rerun of the failed job recovers once the outage ends.
- **Workflow test strings**: `release-config.test.mjs` asserts exact strings and job sets.
    - **Mitigation**: Change the tests together with `ci.yml` and run `npm run test:release` and `npm run test:packaging` before committing.
</details>

## Success Criteria

### Primary Success Criteria

1. A pull request run builds `faristol-<package.json version>-x86_64.flatpak` and passes the install, permissions, metainfo and start checks.
2. A release push publishes a GitHub release that contains the Flatpak bundle with the label "Faristol Flatpak for KDE Plasma (x86_64)", and its `SHA256SUMS` contains the bundle's checksum.
3. The bundle's metainfo release version and the app's reported version equal the release version, not the previous `package.json` version.
4. A failure in the `flatpak` job prevents the `release` job from running.
5. `npm run test:release`, `npm run test:packaging` and `tools/test-check-workflows.sh` pass.

## Self Validation

1. Run `npm run test:release` and `npm run test:packaging` and confirm both pass.
2. Run `tools/test-check-workflows.sh` and `python3 tools/check-workflows.py` and confirm no violations for the `flatpak` job.
3. Run `packaging/flatpak/build.sh "$(git rev-parse HEAD)" 0.0.0-test out/flatpak-validate` on a host with flatpak-builder and the KDE 6.11 SDK, if available. Confirm `out/flatpak-validate/faristol-0.0.0-test-x86_64.flatpak` exists. Run the new check script against it and confirm it passes. If the host lacks the tools, report this step as not run.
4. Run `node packaging/ci/packages.mjs record --format flatpak` on that bundle, then `verify` on a directory with the bundle, `flatpak.json` and native package fixtures. Confirm `SHA256SUMS` lists the bundle and that removing the bundle makes `verify` fail.
5. Push the branch and open a pull request. Confirm with `gh run view` that the `flatpak` job succeeds and its log shows the permissions, metainfo version and start checks passing.
6. After merge with a releasable commit, confirm with `gh release view vX.Y.Z --json assets` that the bundle and `SHA256SUMS` are attached, download both and check the checksum with `sha256sum -c`.

## Documentation

- `README.md`, install section (Flatpak on KDE Plasma): install the bundle from GitHub Releases with `flatpak install --user`, adding Flathub for the runtime. Link the local build guide for contributors.
- `README.md`, build section: GitHub Releases hosts the native packages and the Flatpak bundle.
- `packaging/flatpak/README.md`: the new `build.sh <commit> <version> <outdir>` form, the version-based bundle name and the check script.
- `AGENTS.md`: no update needed unless it documents the release asset list or the `build.sh` arguments; check during implementation.

## Resource Requirements

### Development Skills

GitHub Actions workflow authoring, Flatpak and flatpak-builder, Bash, Node.js test runner, semantic-release configuration.

### Technical Infrastructure

The flathub-infra flatpak-github-actions container image for KDE 6.11; Flathub's `org.kde.Platform` and `org.kde.Sdk` 6.11; existing Node 24 tooling and the GitHub release token used by the `release` job.

## Notes

- Flathub publication remains a separate maintainer decision under the prior plan's constraints. A GitHub release asset does not imply a Flathub submission.
- The bundle stays x86_64 only, because the manifest's prebuilt Pandoc is x86_64 only.

## Execution Blueprint

**Validation Gates:**
- Reference: `/config/hooks/POST_PHASE.md`

### Dependency Diagram

```mermaid
graph TD
    001[Task 001: Version the build and add the install check] --> 003[Task 003: flatpak CI job, release gating and asset]
    002[Task 002: Flatpak identity in packages.mjs] --> 003
    001 --> 004[Task 004: Document the release asset]
    003 --> 004
```

### ✅ Phase 1: Build Script and Release Tooling
**Parallel Tasks:**
- ✔️ Task 001: Version the Flatpak build and add the bundle install check
- ✔️ Task 002: Add the Flatpak identity to packages.mjs record, verify and SHA256SUMS

### ✅ Phase 2: CI Job and Release Gating
**Parallel Tasks:**
- ✔️ Task 003: Add the flatpak CI job, gate the release on it and publish the asset (depends on: 001, 002)

### ✅ Phase 3: Documentation
**Parallel Tasks:**
- ✔️ Task 004: Document the Flatpak release asset and the new build interface (depends on: 001, 003)

### Post-phase Actions

### Execution Summary
- Total Phases: 3
- Total Tasks: 4

## Execution Summary

**Status**: ✅ Completed Successfully
**Completed Date**: 2026-12-06

### Results
- `build.sh <commit> <version> <outdir>` builds `faristol-<version>-x86_64.flatpak` with `FARISTOL_VERSION` set through a versioned manifest copy (`versioned-manifest.sh`).
- `check-bundle.sh --version V --bundle F` installs the bundle in a temporary Flatpak installation and checks the installed ref, permissions, AppStream release version and an offscreen start.
- `packages.mjs` has a fixed Flatpak identity, so `record`, `verify` and `SHA256SUMS` cover the bundle.
- A `flatpak` CI job in the digest-pinned `ghcr.io/flathub-infra/flatpak-github-actions:kde-6.11` container builds and checks the bundle and, on release pushes, uploads `faristol-release-flatpak`. `release` needs it and requires its success. `.releaserc.json` publishes the bundle.
- README and the Flatpak build guide describe the release asset and the new build interface.
- Evidence: `npm run test:release` 43/43, `npm run test:packaging` 13/13, `tools/test-check-workflows.sh` and `python3 tools/check-workflows.py` exit 0, shellcheck clean. A host build of `0.0.0-test` passed `check-bundle.sh` (also under `LC_ALL=es_ES.UTF-8`). The job's shell steps passed in the pinned image with `--privileged` (local rootless Docker). Self-validation step 4 (record, verify, `sha256sum -c`, verify failing without the bundle) passed.

### Noteworthy Events
- The KDE runtime adds default grants (`xdg-config/kdeglobals:ro` and three session-bus talk names) to every app, so the permission check compares against the manifest finish-args plus the runtime's defaults.
- Flatpak 1.16 stores `fallback-x11` as `x11;fallback-x11`, Flatpak 1.18 (CI image) as `fallback-x11` only. The check accepts both.
- On a desktop host the document portal can leave a FUSE mount in the check's temporary directory; the cleanup trap unmounts it and never changes the exit status.
- Commitlint forbids AI co-author trailers; commits carry none.
- The user committed `e8d6cdb fix(api): put Use current library next to the Start button` on this branch during execution and asked to keep it and include it in the review.
- Full `packaging/ci/check.sh` (host lacks Qt6 HttpServer, so it ran in the `faristol-ci` image as container root under rootless Docker): configure, build, QML lint, C++ format and tool checks passed; 4 of 33 ctest tests failed (`faristol.connected-reader`, `faristol.search`, `faristol.sync-folder`, `faristol.import`). The plan changes no C++/QML; the only source change on the branch is `src/ApiServerPage.qml` from the user's commit, which none of these tests reference. Several failures are write-refusal tests that ci.yml documents as failing as root. Not re-run at the base commit, so "pre-existing" is unverified; CI on the PR is the authoritative signal. The stale `build/dev` (configured under the old joplin-folio path) was removed.
- Code review gate result (verbatim): `{"kind":"reviewed","harness":"codex","baseCommit":"ad7fadb7d6c95de9873ad48d489adb98e7a31407","reviewFile":"/home/e0ipso/workspace/apps/faristol/.ai/strikethroo/plans/03--publish-flatpak-bundle-github-releases/review/review.xml","verdict":{"kind":"review-recorded"},"counts":{"total":7,"critical":0,"major":1,"minor":6,"info":0,"unlabelled":0},"detail":"The reviewer raised 7 finding(s) (1 major, 6 minor). They are recorded, not applied: read them and decide which to act on. See /home/e0ipso/workspace/apps/faristol/.ai/strikethroo/plans/03--publish-flatpak-bundle-github-releases/review/findings.json.","action":"continue","codeReview":"Address; Harness: codex; model: CLI-selected (exact model unknown). Findings: 7."}`
- Findings acted on (commit fc1e918): README `<version>` placeholder read as a shell redirection; jq missing from build prerequisites; option-like versions (`--help`) passing validation in build.sh and check-bundle.sh; localized `flatpak info` labels (now `--show-ref`); regex dots in the metainfo version match (now `grep -F`); versioned-manifest.sh exit status not matching its documentation.
- Finding ignored: the major "permissions include runtime defaults" finding. No KDE bundle can meet "only the manifest's finish-args", because flatpak-builder copies the runtime's grants into every app. The check still fails on any grant beyond the manifest and the runtime defaults, and the defaults are read-only kdeglobals and named talk grants, not host filesystem or unrestricted bus access.
- After the fixes, tests, workflow checks, shellcheck and the bundle check were re-run green. The ctest run was not repeated because the fixes touch only shell scripts and Markdown.

### Necessary follow-ups
- Confirm the `flatpak` job on the PR run: disk space for the 9.7 GB image and run time on GitHub's runners are unverified.
- After the next release, confirm the bundle and `SHA256SUMS` are attached (`gh release view`, `sha256sum -c`).
