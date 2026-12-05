# Folio Flatpak

## Install the upstream bundle

Follow the [Flatpak install steps](../../README.md#flatpak-on-kde-plasma) in a
normal KDE Plasma session with the KDE desktop portal available. To verify the
tested bundle against its recorded SHA-256, run this from its download directory.

```sh
sha256sum --check <<'EOF'
eec3fe4b8d43aea17f50edbdd9de71dbcefc83f53d7c89ef0544ff01478f26c9  joplin-folio-efa6e74b6153957aa9d6721a2cbfbd67c402e5e5-x86_64.flatpak
EOF
```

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

From the Folio repository, create a separate checkout of the tested commit.
Run the build inside that checkout so the manifest and archived code come from
the same commit.

```sh
commit=efa6e74b6153957aa9d6721a2cbfbd67c402e5e5
git worktree add --detach ../joplin-folio-flatpak-build "$commit"
cd ../joplin-folio-flatpak-build
packaging/flatpak/build.sh "$commit" out/flatpak
flatpak install --user --bundle "out/flatpak/joplin-folio-$commit-x86_64.flatpak"
```

The script archives that Git commit and fetches the checksum-pinned Pandoc
3.14 inputs. It then builds with Flatpak Builder downloads disabled and
composes AppStream metadata offline in the KDE SDK. CMake reads the Folio
version from the archived `package.json`.

The KDE runtime supplies Qt, Kirigami and FormCard. The manifest points the
CMake version check at the SDK's QML directory.
