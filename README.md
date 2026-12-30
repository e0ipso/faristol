# Faristol

**Your Joplin notebooks, at home on KDE Plasma.** Browse a shelf of notebook covers, play a clip inside a note, or sit down to write. Faristol works offline with your local Joplin sync folder, or reads a [self-hosted Joplin Server](#connect-to-self-hosted-joplin-server) account from its local cache. No Faristol account required.

[![Watch the one-minute Faristol film. A video plays inside a Joplin note on Linux KDE.](docs/media/faristol-showcase-poster.webp)](docs/media/faristol-showcase.mp4?raw=true)

**[Watch the film · 1 min](docs/media/faristol-showcase.mp4?raw=true)** · **[Get Faristol for Linux or macOS](#install-faristol)** · **[Connect your AI assistant](#connect-the-ai-assistant-of-your-choice)**

## Pick a shelf. Find the line.

Recognise a notebook by its cover, follow the shelves into a project, or use **Resume** to return to the last note you read. Remember a phrase but forget where you wrote it? Press **Ctrl+K** to search across notebooks and preview the matching note.

[![Six patterned notebook covers beside a full-text search for “chrome”. The result opens a preview of Studio notes.](docs/media/faristol-shelf-search.webp)](docs/media/faristol-shelf-search.webp)

Give a notebook a cover you’ll recognise. Right-click its card on the shelf, choose **Change cover…**, then **Import image…**. Pick a PNG, JPEG, or WebP to use it on the shelf. To remove an imported image, point at it or select it in the picker and click its remove button, or press Delete. Notebooks that used it get their default cover again.

Done with a note or a notebook? Move it to Joplin’s Trash. Right-click a note in a list or in the reader and choose **Move to Trash**, or use the **More actions** menu at the end of the toolbar. For a notebook, choose **Move Notebook to Trash…** from its cover or header menu, or **Move to Trash…** in the notebook tree. You can also select a note, notebook, or cover and press Delete. A note moves at once: click **Undo** or press **Ctrl+Z** to bring it back. A notebook asks first and tells you how many notebooks and notes go with it. Joplin keeps them in its Trash, so you can restore them there later. Read-only libraries and the Scratchpad don’t offer this, and with Joplin’s Web Clipper service you can move notes but not notebooks.

To put a note in another notebook, choose **Move…** next to **Move to Trash**, pick the notebook, and click **Move**. You can also drag the note from the Notes list onto a notebook in the notebook tree. An open note stays open in its new notebook. Save or cancel your draft first. Encrypted and locked notebooks don’t take notes. Shared notebooks take notes only in a Joplin Server library, where the server decides who can write.

You can move a notebook too, and everything inside it comes along. Drag it onto another notebook in the notebook tree, or choose **Move…** next to its Trash item. In the dialog, pick a notebook, or **Top level** to take it out of its parent, and click **Move**. If it holds anything encrypted or locked, nothing moves and Faristol tells you why, though Joplin’s Web Clipper service can hide locked notes from this check. Shared notes and notebooks inside it stop the move too, except in a Joplin Server library. There, a shared notebook can move, but only inside its own share.

Right-click a note or open **More actions** in the toolbar to choose **Show in File Manager**, which isn’t available with Joplin’s Web Clipper service, or **Export as Markdown…**, which saves the note’s text without its attachments.

To give a note or notebook to an agent or an API call, choose **Copy Note ID** from the same menus, or **Copy Notebook ID** from a notebook’s cover menu or the notebook tree. Faristol copies the ID on its own, ready to paste.

| Choose artwork for Motion lab | Find it again by its cover |
| --- | --- |
| ![Cover picker with patterned covers and the Import image button](docs/screenshots/notebook-cover-picker.png) | ![Motion lab on the shelf with the imported iridescent knot as its cover](docs/screenshots/notebook-custom-cover.png) |

## Write it. See it in full colour.

Press **F2** and edit the note where you read it. Format a heading, make a list, or add a link with the toolbar. Press **Ctrl+Shift+M** to edit the Markdown source instead. **Ctrl+S** saves your work as Markdown in Joplin. A new note starts in the text, so you don’t have to name it first. Leave the title empty and Faristol names the note after its first heading or first line. The title field shows that name before you save.

[![Studio notes in the visual editor with an italic blockquote and a CSS code block with a blue left edge. Beside it, the dark reader shows Chromatic study.](docs/media/faristol-editor-reader.webp)](docs/media/faristol-editor-reader.webp)

| Visual editor | Light reader | Dark reader |
| --- | --- | --- |
| ![The full editor with the Chroma notebook, the studio brief in quotation marks, and its CSS palette](docs/screenshots/studio-editor.png) | ![The saved Whiteboard photo note in KDE’s light theme](docs/screenshots/image-note.png) | ![The same sketch and note in KDE’s dark theme](docs/screenshots/image-note-dark.png) |

## Open the proof. Make room.

Play a video inside the note or open an attachment in its usual desktop app. Here, a print proof opens in Okular. Back in Faristol, the note fits into a narrow window beside your other work.

<picture>
  <source media="(prefers-reduced-motion: no-preference)" srcset="docs/media/faristol-proof-and-resize.webp">
  <img src="docs/media/faristol-print-proof.webp" alt="Faristol opens the Chroma print proof in Okular. The Faristol window then narrows around the illustrated note.">
</picture>

![The Warranty papers note with Open buttons beside a PDF and an OpenDocument attachment](docs/screenshots/attachments.png)

## Connect the AI assistant of your choice

“What colour is the type in Studio notes?” In the film, the assistant reads the note and finds **Acid lime**. Ask it to change the entry to **Coral**, then open the same table in Faristol to see the edit.

[![The demo assistant reads “Acid lime” and updates the type colour to “Coral”. A matching outline marks “Coral” in the Faristol note.](docs/media/faristol-assistant-edit.webp)](docs/media/faristol-assistant-edit.webp)

Use an assistant that can call Faristol’s HTTPS API. You choose the notebook it can read, grant write access when you want edits, and revoke access from Faristol. The connection is optional.

### Start or stop the HTTPS server

Open **API Server** in settings (**Ctrl+Shift+,**) and select **Use current library**. For an assistant on this computer, leave the listen address at `127.0.0.1` and click **Start**. Once the HTTPS address appears, export the connection settings for your assistant. Click **Stop** here to take the API offline.

Faristol remembers the address, port and library of the last successful start. To start that server each time Faristol opens, turn on **Start the API server when Faristol opens** on the API Server page. The option is available after the first successful start, and the line below it shows what the next launch uses. At launch, the server starts once the first library has loaded, if that library is the one you served and the stored address is still an address of this computer. If either check fails or the address cannot be bound, the server stays stopped and the API Server page shows the reason. **Stop**, quitting Faristol and switching libraries do not change the option.

**Keep running in the background when the window is closed** in Configure Faristol is on by default. With that setting on, the close button hides the window and the library, HTTPS API and MCP keep running. Turn it off to make the close button quit Faristol; the API then stops and starts again at the next launch as described above. Faristol still asks about unsaved drafts and pending deletes first. A status icon shows the server state. Its menu has **Show Faristol**, the server state (**API server: running at <url>** or **API server: stopped**), **Start API server** or **Stop API server**, and **Quit Faristol**. **Start API server** uses the stored address and port, or 127.0.0.1:8443 if there is none. It stays disabled until you select a library on the API Server page. **Quit Faristol** stops the server. If the desktop has no status icon area, the setting is disabled and closing the window quits Faristol.

| Ready to start | Listening on this computer |
| --- | --- |
| ![Stopped API listener with the loopback address selected and Start available](docs/screenshots/api-listener-stopped.png) | ![Running API listener showing its HTTPS address, Stop, and Export connection settings](docs/screenshots/api-listener-running.png) |

### Choose what your assistant can change

Under **Registered clients**, click **Create client…**, name the assistant, and pick a notebook. This example lets *Studio assistant* read **Chroma** and its subnotebooks. **Allow note writes** lets it edit those notes. **Allow notebook management** grants separate permission to change the notebooks themselves.

| Set notebook permissions | Manage the registered client |
| --- | --- |
| ![Studio assistant scoped to Chroma with note writes checked and notebook management unchecked](docs/screenshots/api-client-permissions.png) | ![The registered assistant with Edit grants, Rotate secret, and Revoke controls](docs/screenshots/api-registered-client.png) |

Save the client ID and one-time secret in your runner’s credential store. The runner exchanges them for an OAuth access token over HTTPS. Return to this screen to edit the grant, rotate the secret, or revoke access.

**[Set up an assistant connection](docs/api/connection-setup.md)** · [Faristol API skill for your runner](skills/faristol-api/SKILL.md)

### Connect an MCP client

MCP is off by default. Open settings (**Ctrl+Shift+,**), choose **API Server**, select **Enable MCP Server**, copy the MCP URL, and approve a notebook when the client requests access. A client you approve this way can only read, and it must run on this computer. A registered client can also connect from another computer. It signs in after you approve it in Faristol's window, or it uses client credentials. It gets the MCP write tools that its grants allow. Turning MCP off revokes its access while HTTPS API clients stay connected. [Connect an MCP client](docs/api/connect-mcp.md)

| MCP switched off | MCP listening on loopback |
| --- | --- |
| ![Faristol’s MCP settings with Enable MCP Server unchecked](docs/screenshots/mcp-off.png) | ![Enable MCP Server checked with the local MCP URL and Copy MCP URL button](docs/screenshots/mcp-on.png) |

## Install Faristol

The current launcher lists the app as **Faristol**, and its packages use the name `faristol`. Download the x86-64 package for your distribution from [GitHub Releases](https://github.com/e0ipso/faristol/releases). From the download directory, run the matching command.

| Distribution | Install command |
| --- | --- |
| Kubuntu 26.04 | `sudo apt install ./faristol_*.deb` |
| Fedora 44 | `sudo dnf install ./faristol-*.rpm` |
| Arch Linux | `sudo pacman -U faristol-*.pkg.tar.zst` |

### Flatpak on KDE Plasma

The x86-64 Flatpak uses KDE Platform 6.11. Each [GitHub release](https://github.com/e0ipso/faristol/releases) attaches `faristol-<version>-x86_64.flatpak`. Download it and `SHA256SUMS` into one directory, then check the file and install it.

```sh
version=0.2.0  # the version you downloaded
sha256sum -c --ignore-missing SHA256SUMS
flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
flatpak install --user --bundle "faristol-$version-x86_64.flatpak"
flatpak run --user com.canpicasoft.faristol
```

The bundle does not include the KDE runtime, so the install pulls it from the Flathub remote. Faristol itself is not on Flathub. To build the bundle yourself, see the [Flatpak build guide](packaging/flatpak/README.md).

### macOS

Faristol for macOS runs on Apple silicon only. Each [GitHub release](https://github.com/e0ipso/faristol/releases) attaches `faristol-<version>-arm64.dmg`. Open the disk image and drag **Faristol** to the **Applications** link.

New releases are signed with a Developer ID and notarized by Apple, so macOS opens them without a warning. Older releases are not signed, and macOS blocks them on first launch. To open one anyway, use one of these:

- Right-click **Faristol** in Applications, choose **Open**, then click **Open** in the dialog.
- Try to open it once, then open **System Settings → Privacy & Security** and click **Open Anyway** next to the Faristol message.

macOS uses the Fusion style and the Breeze icons that Faristol bundles. Linux keeps the KDE theme.

## Use

1. In Joplin Desktop, open **Tools → Options** on Linux or Windows, or **Joplin → Preferences** on macOS. Find the folder listed for the **File system** synchronisation target. [Joplin configuration guide](https://joplinapp.org/help/apps/config_screen)
2. Launch Faristol, click **Choose sync folder…** and select that folder. Your notebooks appear on the shelf. Faristol remembers the folder, your display settings and the last note you read in each library.

Without a Joplin library, click **Start a new library…** instead and choose an empty folder. The folder must be completely empty, hidden files such as `.directory` or `.DS_Store` included, and writable. Faristol makes it a Joplin sync folder and opens it. A new library has no notebooks. Click **New notebook**, on the shelf or under **This library has no notebooks.**, to add the first one. **Choose sync folder…** still refuses an empty folder.

If your notes are on a Joplin Server, click **Sign in to Joplin Server…** instead. See [Connect to self-hosted Joplin Server](#connect-to-self-hosted-joplin-server).

After you upgrade, you may need to choose your library again because some settings keys changed. Choose your sync folder or sign in again.

To load changes that you made in another app, click **Sync** in the toolbar or press **Ctrl+R** or **F5**. The application menu also has **Sync**. The lists, search results and the open note then show the current content. If the open note was removed, Faristol closes it and tells you. If a sync fails, Faristol shows the reason and keeps the library on screen. Sync never replaces a draft. You can't start it while you edit or in the Scratchpad.

With a sync folder, Sync reads what is in the folder. With Joplin's Web Clipper service, it reads what Joplin Desktop has. Sync cannot make Joplin upload its pending changes, so synchronise in Joplin first.

The API stays available while the window is closed because **Keep running in the background when the window is closed** is on by default. On Linux, starting Faristol again shows the running instance instead of a second process. On macOS the menu bar icon replaces the status icon, a click on the Dock icon brings the window back, and the Dock icon stays. **Cmd+Q** quits and stops the server. The next launch starts it again if **Start the API server when Faristol opens** is on.

You can change libraries in settings (**Ctrl+Shift+,**). In the Flatpak, choose the sync folder through KDE's folder chooser. Faristol remembers the access granted by the desktop portal across restarts. If Faristol asks for the folder again, reconnect its drive if needed and use **Choose sync folder…** to select the original folder again.

To bring in a Markdown or Word document as a note, press **Ctrl+I** to open the import wizard and click **Choose File…**. The Flatpak includes Pandoc 3.14 for Word (`.docx`) import. For a native install, install Pandoc on the host for Word import. On macOS, run `brew install pandoc`. Faristol also looks for Pandoc in `/opt/homebrew/bin` and `/usr/local/bin`.

| Open your Joplin library | Import a document |
| --- | --- |
| ![Faristol’s first-run screen with the Choose sync folder button](docs/screenshots/first-run.png) | ![The import wizard with a document selected and its format detected as Markdown](docs/screenshots/import-file-chosen.png) |

### Connect to self-hosted Joplin Server

Faristol works with a self-hosted Joplin Server. Joplin Cloud is not supported yet.

On the first-run screen, click **Sign in to Joplin Server…**. In settings (**Ctrl+Shift+,**), click **Sign in…** in the **Joplin Server** row. Enter the **Server address**, **Email** and **Password**, then click **Sign in**. The address must start with `https://`. Faristol accepts plain `http://` only for a server on this computer (`localhost`, `127.0.0.1` or `::1`).

- **Sign-in storage.** Faristol remembers the address and the email. The system keyring keeps the password and the session. Without a keyring, an owner-only file keeps only the address, email and session, and Faristol asks for the password again when the session ends.
- **Offline.** The library opens, searches and reads from a local cache.
- **Saving.** A save needs the server. Faristol reports it only after the server confirms it and a read-back matches. If you are offline, the save fails and your draft stays. Faristol does not queue writes.
- **Sync.** Faristol also syncs every minute while its window is active, and when the window becomes active. These automatic syncs stay quiet if they fail. A sync that you start shows the reason.
- **Conflicts.** If the note changed elsewhere, Faristol keeps your draft and offers **Reload**.
- **Limits.** An account that uses end-to-end encryption opens read-only. The HTTPS API and MCP work the same as on a sync folder; an attachment removed from a discarded draft stays on the server.
- **Sign out.** Click **Sign out** in the **Joplin Server** row. Faristol deletes the account’s local cache and search index.

For details, see the [product requirements](PRD.md#joplin-server-source) and the [sync protocol research](docs/research/joplin-server-sync.md).

<details>
<summary>Connect through Joplin Desktop’s Web Clipper service</summary>

Enable the service in Joplin Desktop’s **Web Clipper** settings. In Faristol, choose **Connect to Joplin service** and enter the token shown in Joplin. The default port is 41184. Faristol keeps the token only for the current session. **Sync** reads the notebooks and notes from Joplin Desktop again. Choose **Disconnect** to return to the sync folder.

</details>

<details>
<summary>Try a draft in Scratchpad</summary>

Open **Scratchpad** to write outside your Joplin library. The Flatpak keeps Scratchpad notes and attachments in durable app-private storage under `~/.var/app/com.canpicasoft.faristol/data/`, with its settings under `~/.var/app/com.canpicasoft.faristol/config/`.

Native installs keep Scratchpad notes and attachments in a private `faristol-scratchpad-<UID>` directory under the system temporary directory (usually `/tmp`). They survive closing Faristol. If the system clears that directory, Scratchpad opens empty.

On macOS, Scratchpad lives in `$TMPDIR`. macOS purges that directory after about 3 days without use, and then Scratchpad opens empty.

</details>

## Build and run

Build with a C++20 compiler, CMake 3.25+, Qt 6.10+, OpenSSL 3+ and the KDE Extra CMake Modules 6, Kirigami 6 and KSyntaxHighlighting 6 development packages. On Linux, also install the KDBusAddons 6 development package (`libkf6dbusaddons-dev` on Debian and Ubuntu). Install QtKeychain for Qt 6 (`qtkeychain-qt6-dev` on Debian and Ubuntu), which stores the Joplin Server sign-in in the OS keyring. Install the Qt development files for Widgets, Quick, Quick Controls, QML, Network, HTTP Server, WebSockets, DBus, SQL and Quick Test. Faristol uses OpenSSL's development files to build certificate generation and Qt's OpenSSL backend to serve HTTPS.

Install the QML runtime modules for Qt Quick, Controls, Dialogs, Layouts, QtMultimedia, QtTest, Kirigami, the KDE desktop style and kirigami-addons 1.11+ FormCard (`org.kde.kirigamiaddons.formcard`). CMake checks for FormCard and QtMultimedia when it configures.

```sh
cmake --preset dev
cmake --build --preset dev --parallel
ctest --preset dev
./build/dev/bin/faristol
```

To install the app, icon, launcher and AppStream metadata for your user, run `cmake --install build/dev --prefix "$HOME/.local"` and make sure `~/.local/bin` is on your session's PATH.

### Build on macOS

The macOS build uses Qt and the KDE Frameworks from [KDE Craft](https://community.kde.org/Craft), not the `dev` preset. You need Git, Python 3.11 or later as `python3`, the Xcode command line tools and `jq`. Run these from the repository root:

```sh
craft_dir="$HOME/craft"  # Craft uses absolute paths, so keep it at this path
packaging/macos/craft.sh --root "$craft_dir"
packaging/macos/ci-build.sh --craft-root "$craft_dir/macos-clang-arm64" \
  --version "$(jq -r .version package.json)" --build-dir build/macos
open build/macos/bin/Faristol.app
```

`craft.sh` installs the packages in `packaging/macos/craft-packages.txt` with the settings in `packaging/macos/CraftSettings.ini`, and fails if Qt is older than 6.10. The first run takes a long time. Later runs reuse the Craft root. `ci-build.sh` builds a Release build, runs `ctest` without the `benchmark` label, and must not run as root. It calls `packaging/macos/breeze-icons.sh` because Craft's breeze-icons package has no theme files on macOS. The macOS CI job runs the same scripts.

macOS builds compile in the Breeze icons listed in `data/macos/breeze-icons.txt`. The `faristol.breeze-icons` test checks that the list covers the icon names in the QML. When you add an icon name to the QML, add it to that list.

## Packaging

The CI matrix builds the three native packages listed under [Install Faristol](#install-faristol).

Build and check all three packages locally with Docker and jq.

```sh
packaging/scripts/container-check.sh --version "$(jq -r .version package.json)" --output out/packages
```

Set `FARISTOL_COMPILER_CACHE` to a host directory to reuse C++ compilation results across
local package builds. The build logs report cache hits. GitHub Actions caches compiler
results for the desktop and each package format, and runs two CTest entries at a time.

Add `--format kubuntu-deb`, `--format fedora-rpm` or `--format arch-pkg` to check one format. Each format runs CTest during the build and installs and starts Faristol in a clean container. Add `--skip-tests` to leave out CTest; GitHub Actions does this, because its test job already runs the suite. Set `FARISTOL_CONTAINER_LIMITS="--cpus 2 --memory 3g"` and `FARISTOL_PACKAGE_JOBS=2` to limit local resource use.

### Build the macOS disk image

After [Build on macOS](#build-on-macos), make the disk image with `packaging/macos/make-dmg.sh`. It deploys Qt and the KDE Frameworks into the app bundle with `macdeployqt`, checks the bundle, and writes `faristol-<version>-arm64.dmg` to the output directory.

```sh
version="$(jq -r .version package.json)"
packaging/macos/make-dmg.sh --app build/macos/bin/Faristol.app --version "$version" \
  --craft-root "$craft_dir/macos-clang-arm64" --out-dir out/macos
```

The image is signed and notarized only when all six signing values are set in the environment. Without all six, the script prints that signing is skipped and makes an unsigned image. Add `--require-signing` to fail instead. After notarization, the script checks the stapled ticket and the Gatekeeper assessment of the image.

On a push to `main`, the CI `macos` job reads these values from the `macos-signing` GitHub environment and gives `--require-signing`, so a release with a missing value fails and uploads nothing. The environment allows only `main`. Pull requests get no environment and build an unsigned image.

| Name                           | Kind     | Value                                                      |
| ------------------------------ | -------- | ---------------------------------------------------------- |
| `APPLE_CERTIFICATE_P12_BASE64` | secret   | Base64 of the Developer ID Application certificate and key |
| `APPLE_CERTIFICATE_PASSWORD`   | secret   | Password of that `.p12` export                             |
| `APPLE_ID`                     | secret   | Apple ID used for notarization                             |
| `APPLE_APP_SPECIFIC_PASSWORD`  | secret   | App-specific password of that Apple ID                     |
| `APPLE_SIGNING_IDENTITY`       | variable | `Developer ID Application: <name> (<team ID>)`             |
| `APPLE_TEAM_ID`                | variable | Apple Developer team ID                                    |

Create the `.p12` value with `base64 -w0 certificate.p12` on Linux or `base64 -i certificate.p12` on macOS. The script imports the certificate into a temporary keychain and deletes that keychain when it ends.

### Build the Flatpak

[Build the local bundle with Flatpak Builder and the KDE SDK](packaging/flatpak/README.md#build-the-upstream-bundle). GitHub Releases hosts the native packages, the Flatpak bundle and the macOS disk image.

## License

You may redistribute or modify Faristol under the GNU General Public License, version 3 or (at your option) any later version (`GPL-3.0-or-later`). See [LICENSE](LICENSE) for the full text of version 3.

The [AppStream metadata](data/com.canpicasoft.faristol.metainfo.xml) is available under `CC0-1.0`.

The showcase uses “Funky Chunk” by Kevin MacLeod, edited for duration and mixed with sound effects. [Track credit](https://incompetech.com/music/royalty-free/index.html?isrc=USUAN1500054) · [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)

## Contribute

See the [product requirements](PRD.md) for release scope and planned features.

- **Tests.** `ctest --preset dev` runs every suite on the Qt offscreen platform with fixture data. The `faristol.color-scheme` test also needs `dbus-run-session` and the KDE Plasma platform theme (plasma-integration).
- **Commits.** Write [Conventional Commits](https://www.conventionalcommits.org/) messages (`fix: …`, `feat: …`) without co-author trailers, AI attribution, or Sift ticket IDs. CI and the commit-msg hook installed by `npm ci` run commitlint.
  For the rollout push to `main` from `a07c3369c78fc381ea34dbd227682e20080f78fe`, CI starts linting at `3741aff5147553761b078ec3856307eb1d7758b3` (inclusive) if the pushed history contains that commit. Pull requests and all other pushes use the event's commit range. If the range base is unavailable, CI lints `HEAD` only.
- **CI.** GitHub Actions runs `packaging/ci/check.sh` (build, QML lint, C++ format, tool checks and `ctest --preset dev`) on every pull request and main push, in the Kubuntu image from `packaging/ci/kubuntu.Dockerfile`, with the clang-format and shellcheck versions pinned in `tools/`. The [workflow](.github/workflows/ci.yml) shows how to build the image and run the checks under the checkout owner's UID. One more CI leg per package format runs `packaging/scripts/container-check.sh` (see [Packaging](#packaging)).
- **Releases.** Each main push with a `feat`, `fix`, `perf`, `refactor`, `revert` or breaking commit gets a `vX.Y.Z` tag, a CHANGELOG.md entry and a GitHub release once CI passes. The release includes the checked native packages, the checked Flatpak bundle, the checked macOS `.dmg` and `SHA256SUMS`. CI selects the release version before building the packages. CMake reads the version from `package.json` for local builds and accepts `-DFARISTOL_VERSION=<version>` for package builds.
- **Style.** `cmake --build --preset dev --target clang-format` applies KDE's C++ style. The build writes a compilation database in `build/dev` for your IDE.
- **Screenshots.** [docs/tools/design-capture](docs/tools/design-capture/README.md) captures native screens from a fixture library. The tour pairs footage from the showcase with native screenshots from a disposable library.
- **Workflow tools.** Tickets (Sift, `.ai/sift`), project knowledge (Kenkeep, `.ai/kenkeep`) and plans (Strikethroo, `.ai/strikethroo`) are npm tools. With Node 22.14+, run `npm ci`, `npm run tools:init` and `npm run tools:check`. The native build does not need them.
