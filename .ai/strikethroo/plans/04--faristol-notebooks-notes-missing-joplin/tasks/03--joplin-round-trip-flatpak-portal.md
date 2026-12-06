---
id: 3
group: "reproduction"
dependencies: [2]
status: "pending"
created: 2026-12-06
skills:
  - flatpak-packaging
  - linux-sandboxing
complexity_score: 7
complexity_notes: "Needs the Flatpak build and the document portal in addition to the round-trip harness from task 2. It is conditional and runs only when task 2 passes, so it stays one unit."
---
# Round trip with the Flatpak bundle through the document portal

## Objective
If the dev-build round trip (task 2) passes, repeat it with the Flatpak bundle, with the sync folder chosen through the file dialog so that the app reaches it through the document portal. Find whether the Flatpak build writes to a different folder than Joplin syncs.

## Skills Required
- `flatpak-packaging`: `packaging/flatpak/build.sh`, `flatpak-builder`, the KDE SDK, the document portal.
- `linux-sandboxing`: the harness from task 2.

## Acceptance Criteria
- [ ] If task 2 is FAIL, this task records "Skipped: the dev build already fails" under `## Result` and is marked completed.
- [ ] Otherwise the bundle is built with `packaging/flatpak/build.sh` (or an existing bundle of the current HEAD is used, with its revision recorded) and installed in a disposable `--user` installation (`FLATPAK_USER_DIR` in a temporary directory), not the user's real Flatpak installation.
- [ ] The sync folder is chosen through the Choose sync folder… file dialog, so the app gets a document-portal path. The path that Faristol shows for the folder is recorded.
- [ ] The same steps and evidence as task 2 (snapshot before sync, Joplin log and counts, Data API reads, `temp/` listing) are collected, and `result.md` states PASS or FAIL with evidence.
- [ ] If the portal cannot run in the Bubblewrap sandbox, the result says why, and the check runs in a disposable user session on the same machine with a new Joplin profile and folder, with the difference recorded. If neither is possible, the result states BLOCKED with the reason; do not invent a result.
- [ ] Nothing is installed into or removed from the user's real Flatpak installation. Evidence stays outside the checkout.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- `packaging/flatpak/com.canpicasoft.faristol.json` (no `--filesystem` permission), `packaging/flatpak/build.sh`.
- `xdg-desktop-portal`, `xdg-document-portal`, a D-Bus session bus, `flatpak run`.

## Input Dependencies
- Task 2's result and harness scripts in its evidence directory.

## Output Artifacts
- Evidence directory with `result.md`, and a `## Result` section in this task file.

## Implementation Notes
<details>

1. Read task 2's `## Result` and its evidence directory. If FAIL, record the skip and stop.
2. Read `packaging/flatpak/build.sh` and the manifest in full before running the build. Check what runtime and SDK it needs and whether they are already installed (`flatpak list --user --runtime`). If the build needs network to fetch runtimes, use a disposable `FLATPAK_USER_DIR`; record the exact commands.
3. The document portal exposes a chosen folder at `/run/user/<uid>/doc/<id>/<name>` inside the app. Writes go through the FUSE document store to the real folder. Check whether the item files appear in the real folder that Joplin syncs, with the same bytes and mtimes, and whether the `temp/` + `rename` path works through the portal (rename across the doc store, mtime setting).
4. Faristol's settings may store the portal path. Check what happens on a second start of the app (does the stored path still resolve?).
5. Never delete or rename existing item files in the sync folder by hand.
6. Write the result into this task file under `## Result`.
</details>
