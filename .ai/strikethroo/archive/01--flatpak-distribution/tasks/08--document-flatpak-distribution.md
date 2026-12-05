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

The [build and install record](04--install-release-bundle.md#final-candidate)
identifies the x86-64 bundle, commits, SHA-256, runtime and clean-install
results. The [build procedure](../../../../../packaging/flatpak/README.md#build-the-upstream-bundle)
explains the source pins and offline build. Both commit-pinned AppStream
screenshot URLs returned HTTP 200 with `image/png`.

The final candidate logs are listed in the
[library recovery and restart check](05--verify-library-portal.md#final-candidate),
[connection checks](06--verify-sandbox-connections.md#final-candidate), and
[desktop workflow checks](07--verify-desktop-workflows.md#combined-bundle).

Native checks used the same source commit as the verified bundle.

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
