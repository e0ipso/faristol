# Build the Folio Flatpak

Install Git, Flatpak and Flatpak Builder on an x86-64 Linux host. Install the
matching KDE runtime and SDK from Flathub.

```sh
flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
flatpak install --user flathub org.kde.Platform/x86_64/6.11 org.kde.Sdk/x86_64/6.11
```

In the Folio checkout, pass the full commit you want to package and an output
directory. This example packages the current commit.

```sh
commit=$(git rev-parse HEAD)
packaging/flatpak/build.sh "$commit" out/flatpak
flatpak install --user "out/flatpak/joplin-folio-$commit-x86_64.flatpak"
```

The script archives that Git commit and fetches the checksum-pinned Pandoc
3.14 inputs. It then builds with Flatpak Builder downloads disabled and
composes AppStream metadata offline in the KDE SDK. CMake reads the Folio
version from the archived `package.json`.

The KDE runtime supplies Qt, Kirigami and FormCard. The manifest points the
CMake version check at the SDK's QML directory.
