---
id: 8
group: "flatpak-distribution"
dependencies: [5, 6, 7]
status: "completed"
created: 2026-12-05
skills:
  - technical-writing
complexity_score: 3
execution_profile: "docs-and-config"
---
# Document the tested Flatpak distribution

## Objective

Document the tested install and build path and record Flathub readiness.

## Skills Required

technical-writing

## Acceptance Criteria

- [x] README covers the exact install/build commands, chooser recovery and Word import behavior demonstrated by the installed bundle.
- [x] The API guide reflects any sandbox-specific instructions verified by the connection checks.
- [x] The record identifies the native dev and package checks, source pins, offline build, metadata and screenshots, supported architecture, and any outstanding maintainer-owned Flathub checks.

## Technical Requirements

Use verified package and test evidence. Check current Flathub rules independently of the upstream bundle. Lint a submission candidate only when a maintainer-authored one exists.

## Input Dependencies

The exact bundle and results of the library, networking and desktop workflow tasks.

## Output Artifacts

README updates, an API guide update when warranted, and a Flathub readiness entry in this task file.

## Implementation Notes

<details>
<summary>Implementation and verification</summary>

Run the documented native dev configure, build and test commands and the relevant native packaging checks. Record command results. Write install and build instructions using the exact artifact and commands verified earlier. Document the app-private state, re-selection through the chooser, and bundled converter path. Note available architectures and which checks apply to a future maintainer-authored Flathub submission.

</details>

## Verification

The documented x86-64 upstream bundle was built from source commit
`efa6e74b6153957aa9d6721a2cbfbd67c402e5e5`. It is stored at
`out/flatpak/joplin-folio-efa6e74b6153957aa9d6721a2cbfbd67c402e5e5-x86_64.flatpak`.
The SHA-256 is `eec3fe4b8d43aea17f50edbdd9de71dbcefc83f53d7c89ef0544ff01478f26c9`.
The clean install reported OSTree commit
`edf292683ca8c04bd3c99f8b2bcdf2ba3c3360b91419a41a46d2cc422b3bf8fd`.

- `out/flatpak-qa/final-flatpak-build.log` records the build in KDE SDK 6.11.
  The wrapper archives the selected commit and stages the SHA-256-pinned
  Pandoc 3.14 Linux amd64 release archive and license before running Builder
  with `--sandbox --disable-download`. AppStream composition runs with
  `--no-net`. The build wrapper targets x86-64.
- `out/flatpak-qa/final-installed.log` records the clean installation, scoped
  permissions, offline AppStream validation, launcher and runtime probes.
  Both AppStream screenshot URLs are pinned to commit
  `a2177835d2a4c216494bbfcd711226471e99881a` and returned HTTP 200 with
  `image/png`. The installed bundle uses KDE Platform 6.11.
- `out/flatpak-qa/final-library-smoke.log` records recovery by selecting the
  original host directory after the old grant became unavailable.
  `out/flatpak-qa/final-library-restart.log` confirms the renewed grant
  persisted across a Plasma session restart with the same portal data.
- `out/flatpak-qa/final-network.log` records 21 passing observations,
  including the KDE save portal export to a host file, TLS verification with
  the exported public certificate, and certificate and registration
  persistence across restart.
- `out/flatpak-qa/desktop/release-*.log` records the installed desktop
  workflows. The Word import produced the expected text, table and embedded
  image. Scratchpad survived a full app restart in app-private storage.
- `out/flatpak-qa/final-native-dev.log` records the exact-source native
  `cmake --preset dev`, `cmake --build --preset dev --parallel` and
  `ctest --preset dev` checks through `packaging/ci/check.sh` with
  `LANG=en_US.UTF-8` and `LC_ALL=en_US.UTF-8`.
  All 32 CTest entries passed. The release tooling suite passed 38 tests
  and the packaging suite passed 11 tests.
- Native packages use `packaging/scripts/container-check.sh --version 0.1.0
  --output out/flatpak-qa/final-native --format <format>`. Kubuntu DEB
  (`kubuntu-deb`) and Fedora RPM (`fedora-rpm`) both passed all 32 CTest
  entries and the clean installation, QML runtime and certificate-verified
  HTTPS lifecycle checks. See `out/flatpak-qa/final-kubuntu-deb.log` and
  `out/flatpak-qa/final-fedora-rpm.log`.
- Arch (`arch-pkg`) passed all 32 CTest entries, produced
  `joplin-folio-0.1.0-1-x86_64.pkg.tar.zst`, and verified AppStream and
  QML imports in a clean installation. Offscreen startup and the
  certificate-verified HTTPS and OAuth lifecycle checks passed. See
  `out/flatpak-qa/final-arch-pkg.log`.

## Flathub readiness

- The maintainer needs to author and lint a Flathub candidate. Flathub
  prohibits AI assistance in its manifest and in submission PR activity.
  The submitter must identify affected parts and approximate extent for
  generated material included in the application or its Flathub packaging.
  Reviewer discretion applies to disclosed material. [Generative AI policy](https://docs.flathub.org/docs/for-app-authors/requirements#generative-ai-policy)
- The maintainer needs to establish control of `canpicasoft.com`, the domain
  represented by `com.canpicasoft.joplin-folio`, and confirm the project
  association. The domain responded over HTTPS. [Domain control](https://docs.flathub.org/docs/for-app-authors/requirements#control-over-domain-or-repository)
- The maintainer needs to supply a published source reference and an offline
  source build for bundled Pandoc, or obtain an exception for the prebuilt
  dependency. The upstream builder uses a local Folio archive and a prebuilt
  Pandoc release. A candidate also needs review of its architecture
  configuration, sandbox permissions and Joplin naming. [Build and submission requirements](https://docs.flathub.org/docs/for-app-authors/requirements)
- The maintainer needs to validate candidate metadata and check the published
  screenshots against Flathub's quality guidelines. Candidate lint and
  submission are pending a maintainer-authored candidate. [Screenshot rules](https://docs.flathub.org/docs/for-app-authors/metainfo-guidelines#screenshots)

## Noteworthy events

- 2026-12-05. Task 1 reproduced an AppArmor-related `QSaveFile` failure on
  the TUXEDO host. The final bundle was built in a disposable Debian guest
  with stock package permissions. The minimal build host needed
  `elfutils`, `binutils` and the SVG loader from `librsvg2-common`.
- 2026-12-05. The pre-task hook's test-first cycle applies to production
  code. This task changes documentation and verifies it against the release
  checks, with no new test needed.
