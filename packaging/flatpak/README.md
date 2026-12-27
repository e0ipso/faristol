# Faristol Flatpak

## Build the upstream bundle

Install Git, jq, Flatpak and Flatpak Builder on an x86-64 Linux host. On a minimal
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
version=$(jq -r .version package.json)
packaging/flatpak/build.sh "$commit" "$version" out/flatpak
```

The script writes `out/flatpak/faristol-$version-x86_64.flatpak`. It
archives the chosen commit, pins the bundled Pandoc 3.14 and QtKeychain 0.18.0
inputs by checksum and disables downloads during the build and AppStream
composition. It passes the version to CMake as `FARISTOL_VERSION`, so the app
and its AppStream release carry that version.

To check the bundle, run `check-bundle.sh`. It needs `flatpak`, `jq`,
`dbus-run-session` and `timeout`, and network access to Flathub. It installs the
bundle and the KDE runtime in a temporary Flatpak installation, so it does not
change your own. It then checks the app's permissions and AppStream version and
starts the app offscreen.

```sh
packaging/flatpak/check-bundle.sh --version "$version" \
  --bundle "out/flatpak/faristol-$version-x86_64.flatpak"
```

The KDE runtime supplies Qt, Kirigami, FormCard, KSyntaxHighlighting and libsecret. The manifest
builds QtKeychain, which the runtime does not have, and points the CMake version check at the
SDK's QML directory.

## Install the upstream bundle

Use a KDE Plasma session with the KDE desktop portal available. If you install
on a second machine, add the Flathub remote as shown above and install
`org.kde.Platform/x86_64/6.11`.

To install a released bundle, see
[Flatpak on KDE Plasma](../../README.md#flatpak-on-kde-plasma). From the
checkout that built the bundle, run the following. If you copied the bundle to
another machine, pass its file path to `flatpak install --user --bundle`.

```sh
version=$(jq -r .version package.json)
flatpak install --user --bundle "out/flatpak/faristol-$version-x86_64.flatpak"
flatpak run --user com.canpicasoft.faristol
```

You can also launch **Faristol** from Plasma's application menu. See
[Use](../../README.md#use) for folder access and recovery, document import,
and Scratchpad storage.

See the archived plan for the
[verified bundle and checksum](../../.ai/strikethroo/archive/01--flatpak-distribution/tasks/04--install-release-bundle.md#final-candidate)
and the [review rebuild](../../.ai/strikethroo/archive/01--flatpak-distribution/plan-01--flatpak-distribution.md#independent-review-follow-up).
