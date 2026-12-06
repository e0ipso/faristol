---
id: 3
group: "reproduction"
dependencies: [2]
status: "completed"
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

## Result

**PASS, with one harness deviation.** The Flatpak build did not reproduce issue #11. It wrote the child notebook and the note through the document portal into the real folder that Joplin syncs, with the same bytes and nanosecond mtimes. Joplin Desktop 3.7.24 created both items after one sync.

Pre-task hook: this is a reproduction task, so it adds no test.

- Revisions: HEAD `308ba1fcc5e14d62de2fb825cbe063ecf36ff16e` (the app code is the same as task 2's `9f7a468`). Bundle from `packaging/flatpak/build.sh`, SHA-256 `bc31c48da30775e79c05308871b617afdb0781c94a04a1edb9c5e45ccfbd7702`, OSTree commit `efc80e91…`. Installed in a disposable `FLATPAK_USER_DIR` and deleted after the run. The user's Flatpak installation and `~/.var/app/com.canpicasoft.faristol` did not change (state diff before and after). Joplin AppImage SHA-256 `64d544b8…3777584`, version 3.7.24.
- Sessions: Joplin in the offline Bubblewrap sandbox from task 2 (only `lo`). Faristol Flatpak on the host network namespace with a private D-Bus session, its own `xdg-document-portal`, permission store, `xdg-desktop-portal` with the KDE FileChooser backend, `XDG_RUNTIME_DIR` and Xvfb display. It ran outside Bubblewrap because AppArmor (`apparmor_restrict_unprivileged_userns = 1`) denies capabilities in Bubblewrap, so the FUSE document store cannot be mounted there.
- Portal path: **Choose sync folder…** opened the KDE portal dialog, and the portal registered document `4f26810d` for `com.canpicasoft.faristol` with `read write grant-permissions`. Faristol stores and opens `/run/user/1000/doc/4f26810d/sync`.
- Deviation: the dialog returned `file:///tmp/claude-1000/f3rt/doc/4f26810d/sync`, because the portal builds the URI from its own mount point (the harness runtime directory). That path does not exist in the sandbox, so Faristol showed "Faristol cannot find the sync folder …". The harness wrote the in-sandbox path for the same document into Faristol's settings, and Faristol opened it at start. On this host the real session's document portal is mounted at `/run/user/1000/doc`, so a normal login session would get the in-sandbox path directly (inferred, not run in a real login session).
- Before the Joplin sync: notebook `3398e0ed…` (`parent_id` the Joplin parent `12746d95…`) and note `50d56f3e…` (`parent_id` `3398e0ed…`) were in the real folder. Each mtime equals its `updated_time` (18:33:55.310Z, 18:34:22.784Z), later than the last delta timestamp 18:28:32.892Z. The keys and their order match Joplin's files. There is no final newline. `temp/` was empty (its mtime moved at the save, so `temp/` + `rename` worked through the portal). The app's view at the portal path equals the real folder: 24 entries with the same mtime (ns), size and type, and 18 files with the same SHA-256.
- Joplin log: `BasicDelta (enhanced) … "older":0,"newer":2,"equal":10`, `createLocal: remote exists but local does not` for both ids, `fetchingTotal: 2`, `fetchingProcessed: 2`, `createLocal: 2`, `Total folders: 3`, `Total notes: 6`, `Total resources: 3`. `On file`: 0. `Missing required property`: 0. `temp/` empty after the sync. The sync changed no file.
- Data API: `GET /folders` lists `Faristol child (Flatpak)` with `parent_id` `12746d95…`. `GET /notes/50d56f3e…?fields=title,body,parent_id` returns `Issue 11 note in Faristol child (Flatpak)`, `First paragraph typed in Faristol Flatpak.\n\nSecond paragraph typed in Faristol Flatpak.`, `parent_id` `3398e0ed…`. The sidebar showed the child under the expanded parent.
- Restart: the stored setting is `[Connection] syncFolder=/run/user/1000/doc/4f26810d/sync`. After an app restart, Faristol opened the folder again. After a restart of the whole portal session (new bus and document portal, same permission store), `4f26810d` was still granted and Faristol opened the folder again. The document entry is persistent.
- Conclusion: the evidence does not support candidate (1) for the Flatpak build in a session where the portal works. One condition makes the Flatpak build fail visibly: a portal URI outside `/run/user/<uid>/doc`. Faristol then shows an error and does not write. The remaining candidates are a folder other than Joplin's, an unfinished Joplin sync, and an older Joplin.
- Evidence directory: `/tmp/claude-1000/-home-e0ipso--t3-worktrees-faristol-t3-280aba4e-fff451255c44f081/ca3f6085-66d5-4765-bc87-10f0af59dfdd/scratchpad/task3` (`result.md` has the details, the deviations and the file list).
