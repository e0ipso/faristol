# Joplin Folio

A native KDE desktop app for browsing nested Joplin notebooks and editing Markdown notes. It reads the folder that Joplin Desktop synchronises to, on the same computer.

| | |
| --- | --- |
| [![Notebook shelf with six covers](docs/screenshots/shelf-light.png)](docs/screenshots/shelf-light.png)<br>**Library.** Notebooks as covers, with Resume for the last note read. | [![Notebook shelf in Breeze Dark](docs/screenshots/shelf-dark.png)](docs/screenshots/shelf-dark.png)<br>**Dark mode.** Follows the Breeze colour scheme. |
| [![Reader showing a note with an image](docs/screenshots/image-note.png)](docs/screenshots/image-note.png)<br>**Reader.** The notebook's notes beside the rendered note. | [![Reader in Breeze Dark](docs/screenshots/image-note-dark.png)](docs/screenshots/image-note-dark.png)<br>**Reader, dark.** |
| [![WYSIWYG editor with the formatting bar](docs/screenshots/image-editor.png)](docs/screenshots/image-editor.png)<br>**Editor.** WYSIWYG editing that saves Markdown. Press F2. | [![Note with PDF and OpenDocument attachments](docs/screenshots/attachments.png)](docs/screenshots/attachments.png)<br>**Attachments.** Files open in their default apps. |
| [![Search results with a video preview](docs/screenshots/search.png)](docs/screenshots/search.png)<br>**Search.** Find notes and notebooks with Ctrl+K and preview them, videos included. | [![Import wizard, first step](docs/screenshots/import-file-chosen.png)](docs/screenshots/import-file-chosen.png)<br>**Import.** Markdown and Word documents (with pandoc) become notes. Press Ctrl+I. |
| [![Configure Folio settings](docs/screenshots/configure-light.png)](docs/screenshots/configure-light.png)<br>**Settings.** Sync folder, port, card size and sort orders. | [![First-run page](docs/screenshots/first-run.png)](docs/screenshots/first-run.png)<br>**First run.** Choose the sync folder or connect to the Joplin service. |

The [product requirements](PRD.md) separate the working prototype from planned features.

## Use

1. In Joplin Desktop, open the settings: **Tools → Options** on Linux and Windows, or **Joplin → Preferences** on macOS ([Joplin's configuration screen](https://joplinapp.org/help/apps/config_screen)). The File system sync target setting shows the folder Joplin synchronises to.
2. In Folio, choose **Choose sync folder…** on the first-run page and select that folder. To change it later, open **Configure Folio…** (Ctrl+Shift+,).

Folio opens the folder again at every start, and remembers your display settings and the last note read in each library. Folio never shows a sample library.

**Optional: the Web Clipper service.** Folio can also read and edit notes through Joplin Desktop's Web Clipper service. Enable it in Joplin's **Web Clipper** settings, which show the port and token. In Folio, choose **Connect to Joplin service** and enter the token; the port starts at 41184. Folio keeps the token only for the current session and never stores note content. **Disconnect** returns to the sync folder.

To let an agent connect to Folio's HTTPS API, follow the [connection setup guide](docs/api/connection-setup.md) and give the runner the [Folio API skill](skills/folio-api/SKILL.md).

**Scratchpad.** Open Scratchpad to write notes in a temporary notebook separate from your Joplin library. Folio saves its notes and attachments in a private `joplin-folio-scratchpad-<UID>` directory under the system temporary directory (usually `/tmp`). Saved files survive closing Folio. If the system removes that directory, the next Scratchpad session starts empty.

## Build and run

Build with a C++20 compiler, CMake 3.25+, Qt 6.10+, OpenSSL 3+ and the KDE Extra CMake Modules 6 and Kirigami 6 development packages. Install the Qt development files for Widgets, Quick, Quick Controls, QML, Network, HTTP Server, WebSockets, DBus, SQL and Quick Test. Folio uses OpenSSL's development files to build certificate generation and Qt's OpenSSL backend to serve HTTPS.

Install the QML runtime modules for Qt Quick, Controls, Dialogs, Layouts, QtMultimedia, QtTest, Kirigami, the KDE desktop style and kirigami-addons 1.11+ FormCard (`org.kde.kirigamiaddons.formcard`). CMake checks for FormCard and QtMultimedia when it configures.

```sh
cmake --preset dev
cmake --build --preset dev --parallel
ctest --preset dev
./build/dev/bin/joplin-folio
```

To install the app, icon, launcher and AppStream metadata for your user, run `cmake --install build/dev --prefix "$HOME/.local"` and make sure `~/.local/bin` is on your session's PATH.

## Packaging

The CI matrix targets x86-64 packages for Kubuntu 26.04, Fedora 44 and Arch Linux. Install the downloaded file with the matching package manager so it brings in the Qt and KDE dependencies.

| Distribution | Install command |
| --- | --- |
| Kubuntu 26.04 | `sudo apt install ./joplin-folio_*.deb` |
| Fedora 44 | `sudo dnf install ./joplin-folio-*.rpm` |
| Arch Linux | `sudo pacman -U joplin-folio-*.pkg.tar.zst` |

Build and check all three packages locally with Docker and jq.

```sh
packaging/scripts/container-check.sh --version "$(jq -r .version package.json)" --output out/packages
```

Set `FOLIO_COMPILER_CACHE` to a host directory to reuse C++ compilation results across
local package builds. The build logs report cache hits. GitHub Actions caches compiler
results for the desktop and each package format, and runs two CTest entries at a time.

Add `--format kubuntu-deb`, `--format fedora-rpm` or `--format arch-pkg` to check one format. Each format runs CTest during the build and installs and starts Folio in a clean container. Set `FOLIO_CONTAINER_LIMITS="--cpus 2 --memory 3g"` and `FOLIO_PACKAGE_JOBS=2` to limit local resource use.

## License

You may redistribute or modify Joplin Folio under the GNU General Public License, version 3 or (at your option) any later version (`GPL-3.0-or-later`). See [LICENSE](LICENSE) for the full text of version 3.

The [AppStream metadata](data/com.canpicasoft.joplin-folio.metainfo.xml) is available under `CC0-1.0`.

## Contribute

- **Tests.** `ctest --preset dev` runs every suite on the Qt offscreen platform with fixture data. The `folio.color-scheme` test also needs `dbus-run-session` and the KDE Plasma platform theme (plasma-integration).
- **Commits.** Write [Conventional Commits](https://www.conventionalcommits.org/) messages (`fix: …`, `feat: …`) without co-author trailers, AI attribution, or Sift ticket IDs. CI and the commit-msg hook installed by `npm ci` run commitlint.
  For the rollout push to `main` from `a07c3369c78fc381ea34dbd227682e20080f78fe`, CI starts linting at `3741aff5147553761b078ec3856307eb1d7758b3` (inclusive) if the pushed history contains that commit. Pull requests and all other pushes use the event's commit range. If the range base is unavailable, CI lints `HEAD` only.
- **CI.** GitHub Actions runs `packaging/ci/check.sh` (build, QML lint, C++ format, tool checks and `ctest --preset dev`) on every pull request and main push, in the Kubuntu image from `packaging/ci/kubuntu.Dockerfile`, with the clang-format and shellcheck versions pinned in `tools/`. To run it locally: `docker build -f packaging/ci/kubuntu.Dockerfile -t folio-ci tools && docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:$PWD" -w "$PWD" folio-ci packaging/ci/check.sh`. One more CI leg per package format runs `packaging/scripts/container-check.sh` (see [Packaging](#packaging)).
- **Releases.** Each main push with a `feat`, `fix`, `perf`, `refactor`, `revert` or breaking commit gets a `vX.Y.Z` tag, a CHANGELOG.md entry and a GitHub release once CI passes. The release includes the checked native packages and `SHA256SUMS`. CI selects the release version before building the packages. CMake reads the version from `package.json` for local builds and accepts `-DFOLIO_VERSION=<version>` for package builds.
- **Style.** `cmake --build --preset dev --target clang-format` applies KDE's C++ style. The build writes a compilation database in `build/dev` for your IDE.
- **Screenshots.** [docs/tools/design-capture](docs/tools/design-capture/README.md) captures every screen from a fixture library. The images above come from it.
- **Workflow tools.** Tickets (Sift, `.ai/sift`), project knowledge (Kenkeep, `.ai/kenkeep`) and plans (Strikethroo, `.ai/strikethroo`) are npm tools. With Node 22.14+, run `npm ci`, `npm run tools:init` and `npm run tools:check`. The native build does not need them.
