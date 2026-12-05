# Folio Flatpak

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

The script writes `out/flatpak/joplin-folio-$commit-x86_64.flatpak`. It
archives the chosen commit, pins the bundled Pandoc 3.14 inputs by checksum and
disables downloads during the build and AppStream composition. CMake reads
the Folio version from the archived `package.json`.

The KDE runtime supplies Qt, Kirigami and FormCard. The manifest points the
CMake version check at the SDK's QML directory.

## Install the upstream bundle

Use a KDE Plasma session with the KDE desktop portal available. If you install
on a second machine, add the Flathub remote as shown above and install
`org.kde.Platform/x86_64/6.11`.

From the checkout that built the bundle, run the following. If you copied the
bundle to another machine, pass its file path to `flatpak install --user --bundle`.

```sh
commit=$(git rev-parse HEAD)
flatpak install --user --bundle "out/flatpak/joplin-folio-$commit-x86_64.flatpak"
flatpak run --user com.canpicasoft.joplin-folio
```

You can also launch **Joplin Folio** from Plasma's application menu. See
[Use](../../README.md#use) for folder access and recovery, document import,
and Scratchpad storage.

See the archived plan for the
[verified bundle and checksum](../../.ai/strikethroo/archive/01--flatpak-distribution/tasks/04--install-release-bundle.md#final-candidate)
and the [review rebuild](../../.ai/strikethroo/archive/01--flatpak-distribution/plan-01--flatpak-distribution.md#independent-review-follow-up).
