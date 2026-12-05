---
id: 4
group: "flatpak-distribution"
dependencies: [1, 2, 3]
status: "completed"
created: 2026-12-05
skills:
  - flatpak
  - kde
complexity_score: 5
execution_profile: "standard-implementation"
---
# Install the pinned bundle on Plasma

## Objective

Produce, install and launch a release candidate bundle built from the committed packaging phase.

## Skills Required

flatpak, kde

## Acceptance Criteria

- [x] The build log and bundle hash identify the exact Folio Git commit, package version, and runtime.
- [x] A clean user installation launches Folio on Plasma. flatpak info shows the declared runtime and scoped permissions, and the launcher, icon and installed metadata are exported.
- [x] The installed app contains a working Pandoc binary, SQLite and TLS plugins, and the Qt/KDE modules used by Folio.

## Technical Requirements

Use a clean user Flatpak installation and a disposable desktop test session. Leave the user’s existing application state alone.

## Input Dependencies

The package entry point, Scratchpad storage, and AppStream changes from phase 1.

## Output Artifacts

An installable .flatpak file with its SHA-256, source commit, and install evidence.

## Implementation Notes

<details>
<summary>Implementation and verification</summary>

Build from the phase 1 Git commit using the source version recorded in package.json. Install the bundle in an isolated user installation with the declared runtime. Launch it in a Plasma session and inspect permissions and installed artifacts. Record the bundle path in the task file for subsequent workflows. Preserve the reusable test installation or record how to re-create it.
Apply these test rules. Write tests for custom business logic and algorithms, critical user workflows and data transformations, edge cases and error conditions in core functionality, integration points, and complex validation or calculation logic. Omit tests for third-party framework functionality, simple CRUD without custom logic, trivial getters and setters, static configuration, and obvious functionality that fails immediately. Combine related scenarios into one task and favor integration and critical-path coverage over per-method coverage.

</details>

## Release candidate

Folio 0.1.0 built on ext4 in a disposable Debian 13.8 VM using Flatpak
1.16.6 and Flatpak Builder 1.4.4. A verified Git bundle supplied the
requested checkout. The build used the committed packaging entry point
and the system-installed KDE Platform and SDK.

| Item | Value |
|---|---|
| Folio Git commit | `42f6313472cc79fb183f4a7cc65962283c029bf9` |
| App ref | `app/com.canpicasoft.joplin-folio/x86_64/stable` |
| Build repository and installed app commit | `d0d5366b39c71147a7b8c8fdaef346692163d6c317fd1caa22c9f72e5fde1bc7` |
| Build repository debug ref commit | `9678a5935a11c9d796a8960fc4de958f809ab29a80207a365dc54b92f7621a06` |
| Runtime `org.kde.Platform/x86_64/6.11` | `2c059c881e5059ea801dc963cc970b83d775de03b98e9f570b31790e1f92ab5d` |
| SDK `org.kde.Sdk/x86_64/6.11` | `adaeaaee6a28c26b393d6484e1a6331c85a3fb1869804e3d6eb2db5a42fb976f` |
| Bundle SHA-256 | `23f38364ef4802242ae4bb89d12ad0bb77f840e642e1ac0840107af3768c02d8` |
| Bundle size | 22,837,216 bytes |

The verified workspace artifact is
`out/flatpak/joplin-folio-42f6313472cc79fb183f4a7cc65962283c029bf9-x86_64.flatpak`.
The guest's phase 3 copy is
`/opt/folio-test/joplin-folio-42f6313472cc79fb183f4a7cc65962283c029bf9-x86_64.flatpak`.
The guest copy has mode 0644. The workspace copy and all three dedicated
guest accounts returned the same SHA-256.

## Verification commands and results

The release build used the pinned guest checkout.

```sh
cd ~/folio-phase1
pin=42f6313472cc79fb183f4a7cc65962283c029bf9
git rev-parse HEAD
git show "$pin:package.json"
flatpak info --system --show-commit org.kde.Platform//6.11
flatpak info --system --show-commit org.kde.Sdk//6.11
packaging/flatpak/build.sh "$pin" ~/folio-rc-output
bundle=~/folio-rc-output/joplin-folio-$pin-x86_64.flatpak
sha256sum "$bundle"
```

The build exited 0 after offline AppStream composition and export. The
build log reported `Bundle:` followed by the path above. The clean
`folio` user installation confirmed the ref, version 0.1.0, runtime,
and `Subject: Folio source commit 42f6313472cc79fb183f4a7cc65962283c029bf9`.

```sh
app_id=com.canpicasoft.joplin-folio
flatpak list --user --app --columns=ref
flatpak install --user --noninteractive --bundle "$bundle"
flatpak info --user "$app_id" stable
flatpak info --user --show-permissions "$app_id" stable
exports="$HOME/.local/share/flatpak/exports/share"
desktop-file-validate "$exports/applications/$app_id.desktop"
appstreamcli validate --no-net "$exports/metainfo/$app_id.metainfo.xml"
```

Flatpak reported these installed permissions.

```ini
[Context]
shared=network;ipc;
sockets=x11;wayland;pulseaudio;fallback-x11;
devices=dri;
filesystems=xdg-config/kdeglobals:ro;

[Session Bus Policy]
com.canonical.AppMenu.Registrar=talk
org.kde.kconfig.notify=talk
org.kde.KGlobalSettings=talk
```

The user installation exported the desktop file, hicolor SVG icon and
AppStream metainfo. Desktop file validation exited 0 and AppStream returned
`Validation was successful.` The metainfo and installed
`files/share/app-info/xmls/com.canpicasoft.joplin-folio.xml.gz` both reported
Folio 0.1.0 and named the exported launcher.

The installed smoke check reused the Qt probe from task 1. The script
used `flatpak run --user --command=sh` for `ldd`, `pandoc --version` and
the Markdown–DOCX–Markdown round trip. It loaded the Qt probe in the same
sandbox and read the module list from `packaging/runtime-modules.txt`.

```text
Linked dependencies resolved for /app/bin/joplin-folio
Linked dependencies resolved for /usr/lib/plugins/sqldrivers/libqsqlite.so
Linked dependencies resolved for /usr/lib/plugins/tls/libqopensslbackend.so
Linked dependencies resolved for /usr/lib/plugins/iconengines/libqsvgicon.so
Linked dependencies resolved for /usr/lib/plugins/multimedia/libffmpegmediaplugin.so
pandoc 3.14
Word round trip.
SQLite 3.50.4
OpenSSL TLS backend: OpenSSL 3.5.9 29 Sep 2026
Imported 14 Qt and KDE QML modules.
```

The desktop check used `/opt/folio-test/plasma-session.sh` and ran
`gio launch "$exports/applications/$app_id.desktop"` on the isolated X11
session. FileChooser reported version 4. KWin and plasmashell were
running when the app mapped its main window. The script ended the Folio
instance and the helper closed the test desktop.

```text
plasma-workspace 4:6.3.6-2
_NET_WM_NAME(UTF8_STRING) = "KWin"
_NET_WM_NAME(UTF8_STRING) = "Notebooks — Joplin Folio"
WM_CLASS(STRING) = "joplin-folio", "Joplin Folio"
window state: Normal
Folio closed in the disposable Plasma session.
```

The existing `npm run test:packaging` suite passed 11 tests. Full logs and
probe scripts are in `out/flatpak/evidence/`. The `folio` installation
remains in the guest. For a fresh install and launch in a separate guest
account, run the following there.

```sh
pin=42f6313472cc79fb183f4a7cc65962283c029bf9
flatpak install --user --noninteractive --bundle "/opt/folio-test/joplin-folio-$pin-x86_64.flatpak"
session_dir=$(mktemp -d)
/opt/folio-test/plasma-session.sh "$session_dir" flatpak run --user com.canpicasoft.joplin-folio
```

## Noteworthy events

- 2026-12-05. The minimal Debian guest lacked `eu-strip` and the
  GdkPixbuf SVG loader. The first build stopped during stripping and the
  second stopped when the export validator could not recognize the SVG.
  Debian's `elfutils` and `librsvg2-common` supplied the missing tools.
  `libgdk-pixbuf2.0-bin` supplied the thumbnail probe, which rendered the
  pinned SVG at 128 × 128. Flatpak's own sandboxed validator then
  identified the original icon as `format=svg` and `width=64`. The
  successful build used those stock packages and `binutils`.
- 2026-12-05. The offscreen probe started the guest account's default-session
  document portal before the first Plasma check. That launch check
  ended before invoking the desktop entry. Stopping the probe's portal
  and opening a fresh isolated session allowed the verification to pass.

## Final candidate

After the attachment and live Plasma theme fixes, the same committed build
command produced `out/flatpak/joplin-folio-efa6e74b6153957aa9d6721a2cbfbd67c402e5e5-x86_64.flatpak`.
The host and guest copies both had SHA-256
`eec3fe4b8d43aea17f50edbdd9de71dbcefc83f53d7c89ef0544ff01478f26c9`.
The installed OSTree commit was
`edf292683ca8c04bd3c99f8b2bcdf2ba3c3360b91419a41a46d2cc422b3bf8fd`.

A fresh guest user installation verified the OSTree source subject, KDE
Platform 6.11, exported launcher and icon, AppStream version and screenshots,
and the same scoped permissions as the first candidate. The launcher opened
a normal Folio window through `gio` in Plasma 6.3.6. A separate sandbox probe
reported Pandoc 3.14, SQLite 3.50.4, OpenSSL 3.5.9, and all 14 required QML
imports. See `out/flatpak-qa/final-flatpak-build.log` and
`out/flatpak-qa/final-installed.log`.
