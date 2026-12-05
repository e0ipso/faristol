---
id: 1
group: "flatpak-distribution"
dependencies: []
status: "completed"
created: 2026-12-05
skills:
  - flatpak
  - cmake
complexity_score: 6
complexity_notes: The app and converter share one manifest and build entry point. The SDK and source pin checks define the build boundary.
execution_profile: "complex-architecture"
---
# Package Folio and its Word converter

## Objective

Add an upstream x86-64 Flatpak build that produces a local bundle from a pinned Folio source commit.

## Skills Required

flatpak, cmake

## Acceptance Criteria

- [x] The documented build command takes a full Git commit, stages pinned inputs, builds offline after fetching, and produces an installable .flatpak bundle.
- [x] The exported metadata identifies the existing app ID and matching KDE 6.11 runtime and SDK. The permissions list includes standard network, display, graphics, and audio access and omits broad filesystem and bus access.
- [x] In a sandbox shell, pandoc --version reports the pinned converter version and the runtime resolves the application libraries, SQL and TLS plugins, and QML runtime modules.

## Technical Requirements

Use the existing CMake install target and version rules, disabling build tests in the packaged app. Check Flatpak Builder availability and confirm the KDE SDK and runtime actually provide the required modules. Use a maintained upstream converter artifact with a checksum when available.

## Input Dependencies

The repository checkout and the package and CMake conventions in README.md.

## Output Artifacts

An upstream manifest and build entry point under packaging/flatpak, with build evidence in the task file.

## Implementation Notes

<details>
<summary>Implementation and verification</summary>

Inspect the current native build/package entry points. Build from a full source commit with its committed version, and allow the caller to choose which release commit to package. Fetch network inputs before the build. Pin the upstream Pandoc binary with its published checksum. Keep build output outside tracked source. Bundle with flatpak build-bundle and inspect the resulting metadata. Report the exact runtime and any dependency gap. Keep this manifest for upstream bundles only.

</details>

## Verification commands

The test installation is under `/tmp/folio-flatpak.9q60NYEf`. Flatpak was
1.16.6 and Flatpak Builder was 1.4.2, extracted from the Ubuntu Noble package
`flatpak-builder_1.4.2-1build2_amd64.deb` in the disposable directory.
The installed KDE Platform commit is
`2c059c881e5059ea801dc963cc970b83d775de03b98e9f570b31790e1f92ab5d`.
The installed KDE SDK commit is
`adaeaaee6a28c26b393d6484e1a6331c85a3fb1869804e3d6eb2db5a42fb976f`.
Both are the `x86_64/6.11` refs from Flathub.

```sh
test_root=/tmp/folio-flatpak.9q60NYEf
export FLATPAK_USER_DIR="$test_root/flatpak"
export PATH="$test_root/builder/usr/bin:$PATH"
commit=f722fbcc30c045aabe527c2397bbc52a63f5e3c2

flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
flatpak install --user --noninteractive flathub org.kde.Platform/x86_64/6.11 org.kde.Sdk/x86_64/6.11
packaging/flatpak/build.sh "$commit" "$test_root/build-fuse/bundles"
"$test_root/smoke/verify-bundle.sh" "$commit"
```

The scratch build test at `$test_root/test-build-entry.sh` first failed when
the new entry point was absent. It then passed against a disposable Git
repository with a newer HEAD, a dirty `package.json`, and an untracked file.
It verified that the build reads the selected commit's version and invokes the
download, offline build and bundle stages in that order. It rejected a branch
name, abbreviated hash, tree hash and missing commit before any build work.
It also rejected an output directory occupying the final bundle path.

## Verification results

- The build exited 0 with Folio 0.1.0 from
  `f722fbcc30c045aabe527c2397bbc52a63f5e3c2`. The bundle is
  `/tmp/folio-flatpak.9q60NYEf/build-fuse/bundles/joplin-folio-f722fbcc30c045aabe527c2397bbc52a63f5e3c2-x86_64.flatpak`.
  Its SHA-256 is `f16aecfe3795d7e7d3779019417052a2597ac46c2c464e866c8bfe53f09df2bb`.
  The same bytes remain under `build-backing/bundles/` after teardown of
  the disposable `build-fuse` mount.
  The deployed OSTree commit is
  `f671862aa452e64f88b5756b36d22e0bcef41644304180ba000918b1d6e7dea6`.
- `flatpak info` identified `com.canpicasoft.joplin-folio/x86_64/stable`
  and the pinned Folio source commit in the OSTree subject. The launcher,
  icon and AppStream catalog exported, and AppStream and desktop file
  validation passed. The installed metadata includes network, IPC, Wayland
  with X11 fallback, PulseAudio and DRI. The platform supplies read-only
  `xdg-config/kdeglobals` and three named session bus policies for the menu
  registrar and KDE notifications.
- In the installed sandbox, `pandoc --version` reported 3.14. A Markdown to
  DOCX to Markdown round trip preserved the fixture text. Dynamic linking
  resolved the app binary and the SQLite, OpenSSL, FFmpeg and SVG plugins.
  The Qt probe queried SQLite 3.50.4, activated the OpenSSL 3.5.9 backend,
  and imported all 14 Qt and KDE QML modules in `packaging/runtime-modules.txt`.
- Folio ran for the 10-second offscreen startup check and was stopped by
  `timeout`. It emitted two QML shortcut warnings and no module or library
  load errors. The test profile was moved from the app's private directory
  to `/tmp/folio-flatpak.9q60NYEf/phase-one-profile`.
- Build, runtime smoke and launch logs are in `$test_root/build-fuse.log`,
  `$test_root/smoke/verify-bundle.log`, and `$test_root/smoke/startup.log`.

## Noteworthy Events

- 2026-12-05. The KDE SDK and Platform both include Kirigami Addons/FormCard
  1.16.1 and Qt Multimedia. ECM found the FormCard files but initially missed
  `kde-qmlmodule.version` because Folio installs to `/app`. Setting
  `KDE_INSTALL_QMLDIR` to `/usr/lib/qml` let ECM validate the version.
- 2026-12-05. On the local TUXEDO OS host, a Qt 6.11.3 `QSaveFile` probe
  failed with `ENOENT` on ext4 inside Flatpak. The host linked an unnamed
  temporary file through `/proc/self/fd` successfully, and the sandbox refused
  the same operation. That stopped `qmltyperegistrar` before compilation
  finished. A user-owned bindfs mount in the test directory made Qt select its
  named temporary-file path, which supports the same atomic replacement. The
  test mount can be recreated with the extracted Ubuntu Noble `bindfs` package
  by running `"$test_root/bindfs/usr/bin/bindfs" --no-allow-other "$test_root/build-backing" "$test_root/build-fuse"`.
  This kept the host AppArmor policy and package permissions in place.
  [Upstream report with the same failure](https://github.com/hluk/CopyQ/issues/3780)
