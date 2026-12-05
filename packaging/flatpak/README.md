# Folio Flatpak

## Install the upstream bundle

Build the bundle below, then follow the
[Flatpak install steps](../../README.md#flatpak-on-kde-plasma) from the same
checkout in a normal KDE Plasma session with the KDE desktop portal available.
The [verification record for the original bundle](../../.ai/strikethroo/archive/01--flatpak-distribution/plan-01--flatpak-distribution.md#execution-summary)
records its exact source commit and SHA-256.

Select your Joplin sync folder through **Choose sync folder…**. If Folio loses
access to the folder, reconnect its drive if needed and select the original folder
again to renew the desktop portal grant. Press **Ctrl+I** to open the import
wizard, then click **Choose File…** to select a Markdown or Word (`.docx`)
file in KDE's file chooser. The bundle includes Pandoc 3.14.
Scratchpad and Folio's settings persist under
`~/.var/app/com.canpicasoft.joplin-folio/`.

## Build the upstream bundle

Install Git, Flatpak and Flatpak Builder on an x86-64 Linux host. On a minimal
Debian build host, install `elfutils`, `binutils` and `librsvg2-common` for
Builder's binary tools and AppStream's SVG icon loading. Install the matching
KDE runtime and SDK from Flathub.

```sh
flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
flatpak install --user flathub org.kde.Platform/x86_64/6.11 org.kde.Sdk/x86_64/6.11
```

Run the build from a clean checkout containing this guide and the Flatpak
manifest. This keeps the manifest and archived code at the same commit.

```sh
commit=$(git rev-parse HEAD)
packaging/flatpak/build.sh "$commit" out/flatpak
```

The script archives that Git commit and fetches the checksum-pinned Pandoc
3.14 inputs. It then builds with Flatpak Builder downloads disabled and
composes AppStream metadata offline in the KDE SDK. CMake reads the Folio
version from the archived `package.json`.

The KDE runtime supplies Qt, Kirigami and FormCard. The manifest points the
CMake version check at the SDK's QML directory.
