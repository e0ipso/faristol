# Joplin Folio

A native KDE desktop app for browsing nested Joplin notebooks and editing Markdown notes. When no library is open, Folio asks you to choose the sync folder of Joplin Desktop or to connect to its Web Clipper service. Both apps run on the same computer. To use the service:

1. In Joplin Desktop, open the Web Clipper section of the settings: **Tools → Options → Web Clipper** on Linux and Windows, or **Joplin → Preferences → Web Clipper** on macOS.
2. Enable the service. The same section shows its port and authorization token.
3. In Folio, choose **Connect Joplin** and enter the token. The port starts at 41184, Joplin's usual port. Change it if Joplin shows a different one.

Folio keeps the token only for the current session, so after a restart you enter it again. It remembers the port of the last successful connection and offers it next time; the port starts at 41184 until then. Folio never connects on its own at start-up. **Disconnect** forgets the token and shows the choice of a sync folder or the service again.

The [product requirements](PRD.md) distinguish the working prototype from planned features. The [sidebar](<docs/design/Sidebar mockup.html>) and [search](<docs/design/Search mockup.html>) designs open locally in a browser.

## Build and run

Install a C++20 compiler, CMake 3.25+, Qt 6.6+ development files for Widgets, Quick, Quick Controls, QML, Network, DBus and Quick Test, KDE Extra CMake Modules 6, and the Kirigami 6 development package. Install the Qt Quick, Controls, Dialogs, Layouts, QtTest, Kirigami and KDE desktop style QML runtime modules, and the kirigami-addons 1.11+ FormCard QML module (`org.kde.kirigamiaddons.formcard`). Folio needs only the kirigami-addons QML modules, not its development package. CMake checks for the FormCard module when it configures the build. The default CMake generator on Linux uses Make where no other generator is configured.

```sh
cmake --preset dev
cmake --build --preset dev --parallel
ctest --preset dev
./build/dev/bin/joplin-folio
```

The development build writes a compilation database in `build/dev`. Open the root CMake project in your IDE. With clang-format installed, `cmake --build --preset dev --target clang-format` applies KDE's C++ style. The tests use the Qt offscreen platform and sample data. The `folio.color-scheme` test also needs `dbus-run-session` and the KDE Plasma platform theme (plasma-integration): it switches a disposable kdeglobals between Breeze Light and Breeze Dark on a private session bus.

To install the executable, icon, desktop launcher and AppStream metadata for your user, run `cmake --install build/dev --prefix "$HOME/.local"`. Make sure `~/.local/bin` is on your desktop session's PATH.

## Development tools

The Codex workflow skills are included in the repository. On a fresh checkout, use Node 22.14 or newer and run:

```sh
npm ci
npm run tools:init
npm run tools:check
```

- **Sift** manages local Markdown tickets in `.ai/sift`. The permanent prefix is `JOPL` and the initial milestone is `backlog`. The initializer restores the tracker in a new checkout. Drain worktrees install the locked npm dependencies.
- **Kenkeep** stores reviewed project knowledge in `.ai/kenkeep`. Its Codex hooks and skills are registered for this project. In a new Codex session, open `/hooks` and trust the Kenkeep entries to enable capture. Session transcripts and logs are ignored by Git.
- **Strikethroo** keeps planning templates, hooks and plans in `.ai/strikethroo`. Start with the `st-create-plan` skill and use `npm exec -- strikethroo validate` to check the workspace.

The native build and application run independently of the npm tools. Tool versions are pinned in `package-lock.json`, with Sift and Strikethroo skill revisions recorded in `skills-lock.json`.
