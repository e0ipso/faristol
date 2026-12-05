---
id: 1
summary: "Flatpak distribution"
created: 2026-12-05
---

# Plan: Distribute Joplin Folio as a Flatpak

## Original Work Order

> Create a StrikeThrough plan and make sure you find out about any of the missing gaps like reading from the user selected folder etc.

## Executive Summary

Build an installable Folio Flatpak alongside the existing native packages. The package should use the KDE runtime for Qt, Kirigami, and Plasma integration. Folio should open and edit a user-selected Joplin File system sync target through the desktop portal. A single standard Flatpak network grant covers outgoing Web Clipper requests and incoming connections to Folio's HTTPS API and its read-only MCP route.

The folder access mechanism has been tested with a disposable Documents portal grant. Folio's sync-target suite and six selected sync-folder cases passed through the grant. The remaining release gate is an installed Flatpak round trip using Folio's actual chooser, private cache, and a disposable Joplin profile. Deliver a locally installable release bundle and record Flathub readiness. Flathub publication is a separate maintainer decision.

## Context

### Current State vs Target State

| Area | Current state | Target state | Why it matters |
| --- | --- | --- | --- |
| Build and release | CMake installs the executable, launcher, icon, and generated AppStream metadata. The release pipeline builds DEB, RPM, and Arch packages. | An additional Flatpak builds from a pinned Folio release source against the current supported KDE SDK and can be installed from a local bundle. | One package can reach distributions beyond the native package matrix. |
| Sync folder | Folio's Qt folder chooser stores an absolute local path. File operations use `info.json`, item files, `.resource`, and `temp`. Folder reads and writes passed against a scoped portal mount. | The installed app obtains a persistent writable grant through its chooser, restores it after restart, and handles a missing or revoked grant by letting the user select the folder again. | The file-based library is the primary workflow. A read-only grant would hide failures until the first edit or attachment. |
| HTTPS, MCP, and Web Clipper | Folio uses one HTTPS listener for its API and MCP. Web Clipper uses its own local port. | Both directions of loopback communication work with the package's standard network grant and existing Folio authentication and consent. Configured LAN or tailnet addresses retain the existing TLS behavior. | Users can connect their existing local Joplin or assistant processes to the sandboxed app. |
| Desktop integration and state | Folio uses KDE controls, the platform theme, host attachment opening, and Qt standard cache/data paths. Scratchpad currently uses a temporary directory. | Active Plasma styling, theme changes, playback, and attachment handoff work. Scratchpad notes survive a normal restart. Search, settings, and service credentials and certificates use the app's private storage. | Filesystem grants should cover the library alone. Core workflows must survive sandbox boundaries and restarts. |
| Import and store metadata | Word import discovers `pandoc` on `PATH`. The installed AppStream file validates locally. Its description emphasizes the Web Clipper path and it has no screenshots. | Word import has a supported in-sandbox dependency path. The listing describes local folder use, shows representative screenshots, and passes the relevant Flathub checks. | A typical native `pandoc` install is outside the sandbox, and basic AppStream validation differs from store catalog validation. |

### Background

On Flatpak 1.16.6 with XDG Desktop Portal 1.20.3, a transient app-specific read/write grant exposed a disposable folder with spaces and a non-ASCII character in its name. The grant's path resolved, existing notes and `.resource` were visible, and the host saw both an atomic note replacement and an attachment renamed from `temp` into `.resource`. The parent directory's unshared file stayed outside the grant, and revocation made the app-specific path unavailable. A separate read-only grant allowed reading and refused overwrite with `EACCES`, preserving the host file.

Folio's existing `folio.sync-target` suite and six offscreen sync-folder cases passed through the writable mount, covering notebook loading, note reading, editing, creation, attachment import, and reopening an externally changed folder. The test harness also put its temporary SQLite index on the FUSE mount and logged I/O warnings, so this run establishes sync-folder access and leaves full-text search to the installed-package check with the normal private cache.

The Qt portal helper requests directory selection, and the file chooser portal exports selected directories to sandboxed apps with write access by default where the selected directory permits it. The direct grant probe established filesystem behavior. The installed picker, persistent grant, and host Joplin sync still need verification. [Qt portal helper](https://raw.githubusercontent.com/qt/qtbase/6.11/src/plugins/platformthemes/xdgdesktopportal/qxdgdesktopportalfiledialog.cpp) · [File chooser implementation](https://github.com/flatpak/xdg-desktop-portal/blob/main/desktop-portal/file-chooser.c) · [Documents portal](https://flatpak.github.io/xdg-desktop-portal/docs/doc-org.freedesktop.portal.Documents.html)

Flathub currently offers `org.kde.Platform` and `org.kde.Sdk` 6.11. The KDE recipe includes Qt HTTP Server, WebSockets, Multimedia, Kirigami Addons, and the desktop style. The published runtime metadata exposes `kdeglobals` read-only and permits selected KDE theme notifications. The app ID `com.canpicasoft.joplin-folio` matches the existing launcher, icon, and AppStream ID. Its last-component dash fits the published ID rules. A Flathub submission using this ID depends on the maintainer's control of `canpicasoft.com`. [KDE runtime recipe](https://github.com/KDE/flatpak-kde-runtime/blob/qt6.11/org.kde.Sdk.json.in) · [Flathub application ID requirements](https://docs.flathub.org/docs/for-app-authors/requirements#application-id)

## Architectural Approach

### Package and permissions

Reuse the existing CMake install entry point, app ID, version metadata, and KDE/Qt modules. Pair matching KDE Platform and SDK branches and confirm the installed runtime modules, SQLite, TLS backend, and multimedia codecs in the build. Keep the Flatpak additive to the native packages. A user can select the same existing Joplin sync target in the new install. Each install uses its own settings, index, drafts, and API credentials. Run one Folio write owner per library during verification.

Use the standard network grant at runtime and keep the existing listener stopped at first launch, with `127.0.0.1` as the default. Keep the display, graphics, and audio permissions as narrow as the tested desktop paths allow. Let the chooser grant access to the selected sync directory and let the desktop portal open attachments externally. Package the sandbox without broad home or host filesystem access, arbitrary host command execution, or unrestricted D-Bus access. [Flatpak sandbox permissions](https://docs.flatpak.org/en/latest/sandbox-permissions.html) · [Qt and KDE portals](https://docs.flatpak.org/en/latest/portals.html#portal-support-in-qt-and-kde)

### Library access and private state

Use the portal URI as the accessible directory and keep Folio's existing target validation, write preflight, and atomic rename behavior. Confirm the selected folder and its grant remain usable after the app exits. Exercise re-selection after revocation and check how the stored path affects Resume, drafts, cache identity, and library-scoped API grants. The old grant must never confer access to a different library. Keep search databases and other state on app-private XDG paths. If the private `/tmp` loses Scratchpad across the last instance's exit, give the Flatpak a persistent app-private Scratchpad location. Ordinary conversion and attachment staging can remain temporary. [Flatpak temporary directory implementation](https://github.com/flatpak/flatpak/blob/main/common/flatpak-run.c)

### Optional integrations and distribution

Exercise Web Clipper against a host-side loopback fixture. Exercise HTTPS and MCP against the same Flatpak listener from host clients, with the actual connection export and certificate verification. Check that the existing default, start/stop behavior, notebook scope, and MCP opt-in still hold. A cloud-only client still needs an address it can reach and a compatible trust setup.

For Word import, test an in-sandbox `pandoc` build or maintained compatible dependency and document the support path. If a viable dependency path is unavailable, bring the Word-import release decision to the maintainer before calling the bundle feature-complete. A host install command should never be presented as a remedy when it leaves `pandoc` invisible to Folio.

Use the bundle as the release candidate. For possible Flathub submission, check source pinning and offline builds, screenshots, accurate metadata, verification of the publishing identity, and the supported architecture. The Flathub manifest and submission must be maintainer-authored under its generative AI policy. The maintainer must assess disclosure of any known AI-generated material included in the app or packaging. [Flatpak bundles](https://docs.flatpak.org/en/latest/single-file-bundles.html) · [Flathub requirements](https://docs.flathub.org/docs/for-app-authors/requirements)

```mermaid
flowchart LR
    Source[Folio release source] --> Builder[Flatpak Builder and KDE SDK]
    Builder --> Folio[Installed Folio Flatpak]
    Folio --> Portal[Desktop and Documents portals]
    Portal --> Folder[Selected Joplin sync folder]
    Folder <--> Joplin[Disposable Joplin profile]
    Folio --> Clipper[Host Web Clipper fixture]
    Client[Host HTTPS and MCP clients] --> Folio
    Folio --> State[Private app data and cache]
```

## Risk Considerations and Mitigation Strategies

<details>
<summary>Technical risks</summary>

- **A picker grant can be missing, read-only, or revoked.** Test the normal picker on Plasma with a writable target and a deliberately inaccessible target. Verify that Folio never reports a successful write when the target is unavailable, and that re-selection recovers without broadening the grant.
- **A directory grant changes the path used for library identity.** Select the same folder again and also select another folder. Check restored context, draft recovery, and API grant isolation. Keep SQLite on private local storage, where the normal cache resides.
- **Sandboxed desktop integration may differ from native behavior.** Test live theme and icon changes, audio/video, and handing a PDF to Okular. Inspect the active KDE runtime permissions first and add grants only for reproduced gaps.
- **Sandbox lifetime and host tools differ.** Verify Scratchpad restart persistence and establish a supported Word converter in the sandbox. Never require access to host `/tmp` or the host shell to preserve those features.

</details>

<details>
<summary>Implementation risks</summary>

- **Local test infrastructure differs from a release installation.** The current environment has Flatpak and working portals but no installed KDE Flatpak runtime or standalone `flatpak-builder`. Use the KDE SDK and Flatpak Builder on a Plasma test environment for artifact-level acceptance. Use a disposable Joplin profile or a loopback fixture for every integration check.
- **Store rules and package maintenance are separate dependencies.** Check the current runtime and store policy before submission. Record any package, metadata, or disclosure issue before investing in publication. Keep the existing native release path available.

</details>

## Success Criteria

### Primary Success Criteria

1. A bundle built from the pinned release installs and launches on Plasma with its declared KDE runtime. Permission inspection shows neither broad host filesystem access nor an unrestricted session or system bus.
2. With the normal folder chooser and no user overrides, Folio reads a disposable Joplin library, edits a note, writes and opens an attachment, and lets Joplin sync the result. Reopening preserves the library and full-text search. Revoking and reselecting the grant gives a clear recovery path.
3. The installed Flatpak connects to a host Web Clipper fixture. A host HTTPS client verifies the exported certificate and exercises the API. A host MCP client gains read access only after Folio consent. Stopping Folio's listener ends access and restarting preserves the expected client and certificate configuration.
4. Plasma theme changes, media playback, external attachment opening, Scratchpad restart persistence, Markdown import, and the agreed Word-import support path pass inside the installation.
5. The native dev and package checks still pass. The install instructions and store metadata reflect the tested Flatpak. Flathub readiness has a documented status independent of submission or approval.

## Self Validation

1. Run the configure, build, and CTest commands for the CMake `dev` preset and the existing native packaging checks relevant to any changed files. Build the Flatpak from pinned sources, install its bundle in a clean user installation, launch it with Flatpak, and inspect its runtime, exported launcher, icon, AppStream metadata, and effective permissions with `flatpak info --show-permissions`.
2. In a disposable Joplin profile, sync a notebook, note, and attachment to a writable folder outside the Flatpak's private data, using a path with spaces. Before selection, confirm the sandbox cannot read the host path or its unrelated neighbor. Select the folder in Folio, then read the note, edit it, and attach a file. Verify the host file changed with the expected Joplin item timestamps and the attachment appeared under `.resource`. Sync again in Joplin and open the changed note and attachment there. Make a Joplin-side edit and confirm Folio sees it after restart and finds a body-only search term with its private cache.
3. Confirm Folio opens the same library after all Flatpak instances exit. Revoke the grant for the disposable folder alone, relaunch, and check the reported recovery route. Reselect the same folder, then select a different fixture and confirm an old API grant cannot read it. Also check the behavior of a read-only target and confirm rejected writes preserve the existing files.
4. Connect Folio to the host loopback Web Clipper fixture and read a note. Separately, confirm the fresh HTTPS listener is stopped, start it on loopback, export the connection settings to a host-selected path, and use the documented TLS-verified client credentials flow to read the approved test notebook. Enable MCP, confirm the in-app approval and scoped read from a host client, turn MCP off, and confirm the HTTPS API still responds. Stop the listener and verify both services are unreachable. Restart with the same address and confirm certificate and client registration persistence. If a LAN or tailnet setup is available, repeat the HTTPS check from a peer using the matching exported address and certificate.
5. Change Plasma's active color scheme and icon theme with Folio open, tab through the controls, play a fixture video with audio, and open a PDF in the host viewer. Import a Markdown file and a Word fixture through the chooser. Create a Scratchpad note, close all instances, reopen, and check the note. Run AppStream validation on the installed metadata and apply the Flathub linter to a maintainer-authored submission candidate when one exists.

## Documentation

Update README's installation and packaging sections with the tested Flatpak route, folder selection and recovery, and Word import behavior. Update the existing AppStream source to describe the actual standalone library workflow and point to representative screenshots. Amend the API setup guide only where sandboxed usage differs. The current AGENTS.md already covers the build preset, KDE theme, and disposable integration fixtures.

## Resource Requirements

### Development Skills

Flatpak packaging, Qt/Qt Quick and KDE desktop integration, Joplin File system sync, and functional HTTPS/OAuth and MCP client testing.

### Technical Infrastructure

Flatpak Builder, a matching supported KDE Platform and SDK, a Plasma session with working portal backends, AppStream validation, a disposable Joplin profile and loopback fixture, and a host-side HTTPS and MCP client. The first bundle can follow the existing x86-64 release baseline. A Flathub submission must verify aarch64 or declare the supported architecture in its submission configuration.

## Integration Strategy

Keep the existing release version as the source of truth. Build the Flatpak as a separate artifact and validate it from a clean installation alongside the native checks. The Flatpak reuses Joplin's sync data and the existing public API and MCP contracts. A native-to-Flatpak settings or credentials migration is outside this additive distribution plan.

## Execution Blueprint

### Dependency Diagram

```mermaid
graph TD
    T1[Task 001 Package Folio] --> T4[Task 004 Install the pinned bundle]
    T2[Task 002 Persist Scratchpad] --> T4
    T3[Task 003 Update AppStream] --> T4
    T4 --> T5[Task 005 Verify the library]
    T4 --> T6[Task 006 Verify connections]
    T4 --> T7[Task 007 Verify desktop workflows]
    T5 --> T8[Task 008 Document distribution]
    T6 --> T8
    T7 --> T8
```

**Validation Gates:**

- Reference: `config/hooks/POST_PHASE.md`
- Finish each phase with the acceptance evidence recorded in its task files.

### ✅ Phase 1: Package inputs

**Status:** completed

**Parallel Tasks:**

- ✔️ Task 001: Package Folio and its Word converter
- ✔️ Task 002: Keep Scratchpad notes across sandbox restarts
- ✔️ Task 003: Describe Folio in AppStream

Phase commit: `42f6313472cc79fb183f4a7cc65962283c029bf9`. Task 7
later verified Scratchpad persistence in the installed bundle.

### ✅ Phase 2: Release candidate

**Status:** completed

**Parallel Tasks:**

- ✔️ Task 004: Install the pinned bundle on Plasma (depends on: 001, 002, 003)

Phase evidence commit: `edb1bb9`. The candidate installed and launched on Plasma 6.3.6 with KDE Platform 6.11.

### ✅ Phase 3: Installed workflows

**Status:** completed

**Parallel Tasks:**

- ✔️ Task 005: Verify the installed library round trip (depends on: 004)
- ✔️ Task 006: Verify installed loopback connections (depends on: 004)
- ✔️ Task 007: Verify installed desktop workflows (depends on: 004)

Phase evidence commit: `ddeaff6`. The final bundle was built from `efa6e74`.
It passed clean installation, folder recovery and search, the loopback
connection suite, and the desktop workflow retest.

### ✅ Phase 4: Distribution documentation

**Status:** completed

**Parallel Tasks:**

- ✔️ Task 008: Document the tested Flatpak distribution (depends on: 005, 006, 007)

Phase commit: `06b5d6f`. The install and build guides cover the verified
upstream bundle. Task 8 records native package checks and the remaining
requirements for a future Flathub submission.

### Post-phase Actions

Record the build commit, runtime, artifact checksum, test results and any
maintainer decisions required for Flathub. Apply the full post-execution
validation before the cumulative review gate.

### Execution Summary

- Total Phases: 4
- Total Tasks: 8

## Previous execution attempt

**Status**: Halted

**Completed Date**: Pending

### Results

Generated eight tasks across four phases, validated their dependencies, and
created branch `feature/1--flatpak-distribution` with review base
`f722fbcc30c045aabe527c2397bbc52a63f5e3c2`. Phase 1 passed its readiness
check. Its three tasks remain pending because dispatch stopped before a
worker started.

**Code Review**: Failed (Review was not run. Phase 1 dispatch was blocked by
unavailable Codex model IDs.)

### Noteworthy Events

The task resolver returned `gpt-sol` with `xhigh` and `high` effort for tasks
1 and 2, and `gpt-terra` with `low` effort for task 3. T3 rejected the first
dispatch with `model_unavailable` and listed Codex model IDs that exclude both
configured values. No packaging changes, bundle, or installed-package test
results were produced.

### Necessary follow-ups

Obtain authorization to use supported Codex model IDs in the local routing
configuration, then resume at phase 1.

## Execution Summary

**Status**: ✅ Completed Successfully

**Completed Date**: 2026-12-05

### Results

- Built and verified the upstream x86-64 Folio 0.1.0 bundle on Plasma 6.3.6
  with KDE Platform 6.11. The source commit is
  `efa6e74b6153957aa9d6721a2cbfbd67c402e5e5`, the installed OSTree commit is
  `edf292683ca8c04bd3c99f8b2bcdf2ba3c3360b91419a41a46d2cc422b3bf8fd`,
  and the bundle at
  `out/flatpak/joplin-folio-efa6e74b6153957aa9d6721a2cbfbd67c402e5e5-x86_64.flatpak`
  has SHA-256 `eec3fe4b8d43aea17f50edbdd9de71dbcefc83f53d7c89ef0544ff01478f26c9`.
- Verified two-way sync with a disposable Joplin Desktop profile, read-only
  write safety and API library scope in the initial candidate. The final
  bundle passed clean installation, folder recovery and search after a
  Plasma session restart, all 21 network checks, live theme and icon
  changes, keyboard focus, media playback, PDF handoff, Markdown and Word
  import, and Scratchpad restart persistence.
- The native dev preset and all three clean package targets passed their 32
  CTest entries. Release and packaging tooling passed 38 and 11 tests,
  respectively. AppStream validation, lint, formatting, and the Strikethroo
  workspace check passed.

**Code Review**: Address. Claude Opus 5.5 (`claude-opus-5-5`, `xhigh`)
reported three minor findings, each with medium confidence.

### Noteworthy Events

- Resumed with the requested `gpt-6.2-sol` model for the three task profiles
  and retained their configured reasoning effort levels.
- The local host's AppArmor profile blocked the SDK's atomic file save in
  Flatpak Builder. The final candidate used a disposable Debian Plasma VM
  with standard package permissions. Native tests used the project's
  `en_US.UTF-8` CI locale for consistent sorting.
- Live testing exposed two integration failures. Folio stages files for
  OpenURI in its Flatpak cache so the host can open the same bytes. The
  Flatpak build follows the KDE Settings portal when Plasma replaces its
  palette or icon settings while Folio is open.
- The independent review was disabled during the original execution. That
  run recorded the following outcome.

```json
{"kind":"skipped","reason":"review-disabled","detail":"Code review is disabled. Set code_review.enabled to true in config/config.yaml or select Enable code review in Customize to opt in.","action":"continue","codeReview":"Skipped; Code review is disabled. Set code_review.enabled to true in config/config.yaml or select Enable code review in Customize to opt in."}
```

### Independent review follow-up

Code review was enabled at the maintainer's request. The task runner
confirmed Claude Opus 5.5 for this run, and the bundled Strikethroo gate
validated the delegated XML. The gate's JSON uses its generic CLI model label.

```json
{"kind":"reviewed","harness":"claude","baseCommit":"f722fbcc30c045aabe527c2397bbc52a63f5e3c2","reviewFile":"/home/e0ipso/workspace/apps/joplin-folio/.ai/strikethroo/archive/01--flatpak-distribution/review/review.xml","verdict":{"kind":"review-recorded"},"counts":{"total":3,"critical":0,"major":0,"minor":3,"info":0,"unlabelled":0},"detail":"The reviewer raised 3 finding(s) (3 minor). They are recorded, not applied: read them and decide which to act on. See /home/e0ipso/workspace/apps/joplin-folio/.ai/strikethroo/archive/01--flatpak-distribution/review/findings.json.","action":"continue","codeReview":"Address; Harness: claude; model: CLI-selected (exact model unknown). Findings: 3."}
```

The findings concern attachment cache cleanup after abnormal exit, the
missing Flatpak link under README's Packaging section, and build
instructions that depend on a commit unavailable on origin at review time.

Commit `3621c47397d5cef68003371a9266b93093b67016` addresses all three
findings. Folio stages portal attachments in a managed cache and uses a
kernel lock for each session. Startup removes abandoned sessions and keeps
copies held by another running Folio instance. Copies from the earlier
bundle remain in their original cache directories because that bundle used
no session locks. The README's Packaging section now links to the Flatpak
build and the build guide uses the commit in the current checkout.

The focused regression failed before the fix and passed afterward. It
loads a fixture PDF in two Folio processes, kills one process, and checks
that the next startup removes that copy and retains the other one. The
CMake dev CI run passed all 33 tests and lint checks. The packaging tooling
passed all 11 tests. These runs are recorded in
`out/flatpak-qa/attachment-cache-{red,green,dev-ci,packaging-tests}.log`.

The rebuilt x86-64 Flatpak uses source commit `3621c47` and installed
OSTree commit `ee7ce488b4d17b21d7ee631dd50a51d2272f8bf9c7fc33e55e3194029f6614bc`.
Its SHA-256 is `68d93aa809747f08aaa214ee3b0de75f8109d56772f01ce84a83ba495c995631`.
It passed clean installation and launch on Plasma with the standard
permissions. Host Okular opened the PDF through OpenURI and received the
same bytes as the fixture. The installed Folio left the copy after a forced
exit and removed it on its next launch. See
`out/flatpak-qa/attachment-cache-{build,installed,plasma}.log`.

### Necessary follow-ups

- A maintainer can prepare a Flathub submission by authoring its manifest,
  confirming publishing identity and architecture, and addressing the
  Pandoc source-build and disclosure requirements documented in task 8.
