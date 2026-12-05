---
id: 7
group: "flatpak-distribution"
dependencies: [4]
status: "completed"
created: 2026-12-05
skills:
  - kde
  - desktop-testing
complexity_score: 5
execution_profile: "standard-implementation"
---
# Verify installed desktop workflows

## Objective

Check Folio’s desktop and document workflows on the installed package.

## Skills Required

kde, desktop-testing

## Acceptance Criteria

- [x] A Plasma color and icon theme change applies to the open Folio window, and keyboard focus follows the theme.
- [x] Folio plays a fixture video with audio and hands a PDF to the host viewer through its attachment action.
- [x] Markdown and Word files import through the chooser. A Scratchpad note remains after the last Folio instance exits and the app relaunches.

## Technical Requirements

Use the live installed application and disposable state, keeping shared user theme settings outside the test.

## Input Dependencies

The bundle from task 4, local Folio fixtures and the Qt/KDE runtime.

## Output Artifacts

Observed desktop-workflow results and any focused fix with regression evidence.

## Implementation Notes

<details>
<summary>Implementation and verification</summary>

Launch with a clean profile in a dedicated Plasma test session. Change color and icon theme in that session. Tab through visible controls, play the media fixture, and hand off a PDF. Import Markdown and a DOCX with recognisable body text and check resulting notes. Restart the entire app and confirm the Scratchpad note. Record the exact bundle and any missing desktop capability.
Apply these test rules. Write tests for custom business logic and algorithms, critical user workflows and data transformations, edge cases and error conditions in core functionality, integration points, and complex validation or calculation logic. Omit tests for third-party framework functionality, simple CRUD without custom logic, trivial getters and setters, static configuration, and obvious functionality that fails immediately. Combine related scenarios into one task and favor integration and critical-path coverage over per-method coverage.

</details>

## Installed desktop evidence

The initial test used Folio 0.1.0 at source commit
`42f6313472cc79fb183f4a7cc65962283c029bf9`, installed app commit
`d0d5366b39c71147a7b8c8fdaef346692163d6c317fd1caa22c9f72e5fde1bc7`,
and bundle SHA-256
`23f38364ef4802242ae4bb89d12ad0bb77f840e642e1ac0840107af3768c02d8`.
The disposable Debian 13 guest used Plasma 6.3.6 over X11. The
`folio-desktop` test account had no Folio data at install time.
All application launches ran inside `/opt/folio-test/plasma-session.sh`.
`flatpak override --user --show com.canpicasoft.joplin-folio` returned no
overrides. Exact test actions and logs are in `out/flatpak-qa/desktop/`,
including the request scripts and the disposable loopback fixture.

```sh
bundle=/opt/folio-test/joplin-folio-42f6313472cc79fb183f4a7cc65962283c029bf9-x86_64.flatpak
sha256sum "$bundle"
flatpak install --user --bundle -y "$bundle"
flatpak info --user --show-commit com.canpicasoft.joplin-folio
session_dir=$(mktemp -d)
/opt/folio-test/plasma-session.sh "$session_dir" \
    bash "$HOME/folio-desktop-qa/session-driver.sh" "$HOME/folio-desktop-qa"
```

### Media and documents

- The `audio-video.webm` fixture contains VP8 video and Opus audio.
  Folio displayed different video frames at 0:01 and 0:04 of the eight-second clip.
  `pactl list sink-inputs` identified a Folio-owned, unmuted PipeWire stream
  routed to the private `folio_qa` null sink. The monitor recorded 294,912
  samples with RMS 1923.98 and peak 2930 on a signed 16-bit scale.
  Evidence includes `media-pdf.log`, `video-playing-1.png`,
  `video-playing-2.png`, and `video-pipewire-stream.txt`.
- Ctrl+I opened Folio's import wizard. Choose File opened the native
  FileChooser portal, which returned a Documents path in both cases.
  The Markdown import saved and displayed the note “Installed Markdown
  import” and the sentence “The Markdown chooser delivered this sentence
  to Folio.” The Word import converted `report.docx` to a note titled
  “Quarterly report” with the sentence “Read the full plan before the
  meeting.”, the goals list, the scores table, and the embedded image.
  The writable loopback fixture recorded the resulting notes.
  Evidence includes `import-dbus.log`, `import-markdown.log` and
  `import-word.log`, the two `*-result.png` screenshots, and the
  `imported-*.json` fixture records.
- Folio saved “Scratchpad restart check” with body “The offline notebook
  survives a full Folio relaunch.” The JSON was mode 0600 in the 0700
  Scratchpad directory under the Flatpak app's private data directory.
  Clicking the window close button ended the original instance
  `3931330906`. `flatpak ps --columns=application` returned no running
  Folio instance before launch `3152461812`. Open Scratchpad displayed
  the same title and body, and `sha256sum -c` verified the saved JSON was
  byte-identical. See `scratchpad-before-close.png`,
  `scratchpad-after-restart.png`, `scratchpad-before.sha256`, and
  `fixture-connect.log`.

### PDF handoff diagnosis

The baseline `Open warranty.pdf` action sent a readable PDF file
descriptor to `org.freedesktop.portal.OpenURI.OpenFile`. The portal
replied with response code 2 before opening the chooser.
`flatpak enter` identified the same inode as the file in Folio's
sandbox-only `/tmp`. The file was absent at that path on the host.
A diagnostic launch with
`--env=TMPDIR=$HOME/.var/app/com.canpicasoft.joplin-folio/cache/tmp`
sent a host-visible file with the same SHA-256
`33c2ea98e5957b379d0ae18dc7115d6ebea0866dfcf672ad876318b3db9007bc`.
The portal passed that file to KDE's application chooser, which named
`okularApplication_pdf` among its handlers. See
`pdf-handoff.log`, `pdf-fd-storage.log`, and `pdf-cache-ab.log`.

The cache repair in source commit
`cb912cfaec646762fc5e839c3299481bea51c7dc` was verified with the
`79f64178fc3daf9508e567a10e192cfd6b0e9e3c4c744593447089cbee93d8e9`
bundle and installed commit
`0f53e69ba474a10a6a24f1cbdf69f4931ed47b641535d0752be2325b6a4e29af`.
The session launched with `flatpak run --user com.canpicasoft.joplin-folio`.
The process had no `TMPDIR` override. Clicking Folio's Open action and
selecting Okular in the KDE chooser produced the portal's response 0
and opened the host window “warranty.pdf — Okular”. The host viewer
received the SHA-matched PDF from Folio's private app cache.
Closing Folio removed its session copy. See `pdf-fixed-confirm.log`,
`pdf-fixed-open-dbus.log`, `pdf-fixed-okular.png`, and
`close-pdf-fixed-session.log`.

### Live theme diagnosis

The original bundle saw the KDE Settings portal's `ColorScheme`
notification and requested fresh settings. The live client stayed
pixel-identical when Plasma changed from Breeze Light to Breeze Dark.
Its read-only `kdeglobals` mount still pointed to the old inode after
Plasma replaced the file. The result matched the failure reported in
[KDE bug 472629](https://bugs.kde.org/show_bug.cgi?id=472629#c5).
See `live-theme-dbus.log`, `live-theme-session.log`, and the
`live-breeze-*.png` screenshots.

The Flatpak build now reads KDE's actual palette and icon settings
through the existing desktop portal. A private per-process color
scheme snapshot supplies KDE's application palette and color sets.
The icon change reconfigures KDE's icon loader inside Folio. The
manifest adds the KDE SDK build option without changing permissions.

The production C++ service compiled against the pinned SDK and passed
a diagnostic live run in Folio. `KIconLoader` resolved the dark theme's
`/usr/share/icons/breeze-dark/places/22/folder.svg` after the theme
change. With the notebook shelf open, the cover's paper changed from
RGB `185,215,212` to `140,162,160` and its motif colors changed with
it. A custom KDE scheme changed the keyboard focus outline from
RGB `61,174,233` to `195,65,148`. See
`production-theme-pixels.log`, `folio-production-theme-probe.log`,
and `cover-card-light.png` / `cover-card-dark.png`.

### Combined bundle

The final stock bundle built from
`efa6e74b6153957aa9d6721a2cbfbd67c402e5e5` installed as
`edf292683ca8c04bd3c99f8b2bcdf2ba3c3360b91419a41a46d2cc422b3bf8fd`
with SHA-256
`eec3fe4b8d43aea17f50edbdd9de71dbcefc83f53d7c89ef0544ff01478f26c9`.
The guest's existing disposable Folio data was set aside before this
run. The test launched the app with its default environment under
the updated private Plasma session helper.

```sh
plasma-apply-lookandfeel --apply org.kde.breeze.desktop
flatpak run --user com.canpicasoft.joplin-folio
plasma-apply-lookandfeel --apply org.kde.breezedark.desktop
plasma-apply-colorscheme FolioDesktopQa
```

`FolioDesktopQa` was a temporary copy of Breeze Dark with a
distinct focus color. The script checked the same mapped Folio client
through both transitions. Its background changed from RGB
`239,240,241` to `32,35,38`. The button's light icon foreground
changed from RGB `35,38,41` to `252,252,252`. Tab moved focus to
the help label and Shift+Tab restored it to Open Scratchpad. The
custom scheme changed the visible focus outline from RGB
`61,174,233` to `195,65,148`. See `release-theme-retry.log`,
`release-theme-dbus.log`, `release-breeze-light.png`,
`release-breeze-dark.png`, and `release-breeze-accent.png`.

The final bundle also saved and reopened “Release Scratchpad check”
with the body “This note persisted after every Folio instance exited.”
The original Flatpak instance `2395397998` exited and the readback ran
in instance `2967923294`. The app-private JSON and directory stayed
mode 0600 and 0700, and the JSON checksum matched after restart.
See `release-scratchpad.log` and `release-scratch-reopened.png`.

The final PDF action reached the host Okular viewer, with the
fixture's SHA-256 verified against the cache copy. Its portal
response code was 0. See `release-pdf-retry.log`,
`release-pdf-dbus.log`, and `release-pdf-okular.png`.

The final video playback advanced from 0:06 to 0:08 and changed the
picture pixels. The Folio PipeWire stream delivered 294,912 samples
to the private sink monitor with an RMS of 1877.99.
See `release-video.log` and `release-video-playing-*.png`.

The final Markdown and Word imports both selected a host file in
KDE's FileChooser and received a Documents path. The app saved both
notes in the disposable loopback notebook and displayed the expected
sentences. The Word note also contained the converted table and
embedded image. See `release-imports.log`, `release-import-dbus.log`,
and `release-import-*-result.png`.

The final cleanup closed Folio, confirmed its session PDF copy
was removed, and stopped the private fixture and Plasma session.
`npm run test:packaging` passed 11 tests. See
`release-cleanup.log` and `packaging-suite.log`.

## Noteworthy events

- 2026-12-05. The minimal Xvfb helper needed Plasma's normal
  `XDG_CONFIG_DIRS` and `XDG_MENU_PREFIX` for KDE Settings and the
  application chooser. The helper also lacked KGlobalAccel, so the
  restart test used KWin's window close button.
