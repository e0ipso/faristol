---
id: 5
group: "flatpak-distribution"
dependencies: [4]
status: "completed"
created: 2026-12-05
skills:
  - joplin-sync
  - desktop-portals
complexity_score: 7
complexity_notes: Selecting, editing and reopening the same library is one installed workflow. Revocation and re-selection must use that same persisted grant and library identity.
execution_profile: "complex-architecture"
---
# Verify the installed library round trip

## Objective

Exercise the normal chooser and a two-way sync with a disposable Joplin Desktop profile.

## Skills Required

joplin-sync, desktop-portals

## Acceptance Criteria

- [x] The sandbox cannot read the original fixture path or an unrelated sibling. The normal chooser grants the writable folder, edits a note and writes an attachment that Joplin syncs and opens.
- [x] After a Joplin-side change and Folio restart, a body-only search finds the update and the SQLite database stays in the private cache.
- [x] Revoking the disposable grant produces a clear recovery route. Re-selecting it works. Selecting a different fixture preserves library-scoped API isolation, and writes rejected on a read-only target preserve the existing files.

## Technical Requirements

Use a path with spaces. Check Joplin item timestamps and .resource. Read the repo knowledge base entries for sync-file writes and disposable integration tests.

## Input Dependencies

The installed bundle and isolated test procedure from task 4.

## Output Artifacts

Evidence for normal and revoked grants and read-only tests, plus any focused fix and regression verification.

## Implementation Notes

<details>
<summary>Implementation and verification</summary>

Use a fresh Joplin profile with filesystem sync and a new fixture folder. Confirm isolation before selection. Drive Folio through its real folder dialog and sync changes in both directions. Compare the host item timestamps and resource content. Restart all instances and verify private-cache full-text search before revoking just the fixture grant. Use a separate fixture for library scope and the read-only check. If a fix is required, use a separate isolated app profile and updated pinned bundle.
Apply these test rules. Write tests for custom business logic and algorithms, critical user workflows and data transformations, edge cases and error conditions in core functionality, integration points, and complex validation or calculation logic. Omit tests for third-party framework functionality, simple CRUD without custom logic, trivial getters and setters, static configuration, and obvious functionality that fails immediately. Combine related scenarios into one task and favor integration and critical-path coverage over per-method coverage.

</details>

## Installed test evidence

The test ran in a fresh Plasma X11 session on the disposable Debian 13 VM
under its dedicated library test account. The installed Flatpak commit was
`d0d5366b39c71147a7b8c8fdaef346692163d6c317fd1caa22c9f72e5fde1bc7`,
built from Folio source commit `42f6313472cc79fb183f4a7cc65962283c029bf9`.
The bundle SHA-256 matched
`23f38364ef4802242ae4bb89d12ad0bb77f840e642e1ac0840107af3768c02d8`.
Joplin Desktop 3.7.24 used a disposable `--profile` and filesystem sync.
The host folders were `Joplin sync primary`, `Joplin sync secondary`, and
`Joplin read only` under the guest account's `flatpak library QA` directory.
The installed app used the manifest permissions throughout.

| Check | Observation | Log in `out/flatpak-qa/library/` |
| --- | --- | --- |
| Sandbox and chooser | The installed app could read neither the original fixture path nor its sibling. KDE's actual folder chooser granted read and write access through the Documents portal. Both original paths remained inaccessible after selection. | `01-chooser-and-sandbox.log` |
| Folio to Joplin | Folio edited `Round-trip memo` and accepted a GTK file drag of a PNG exposed by the selected folder grant. The note's `updated_time`, `user_updated_time`, and host mtime all advanced after each save. The `.resource` file matched the original 88-byte PNG. Joplin synced the body and resource, returned the same bytes from its Data API, and rendered the 24 × 24 image in the note. | `02-round-trip.log`, `03-search-and-revocation.log` |
| Joplin to Folio | Joplin appended `velvetotterwaltz` to the note body and synced it. After Folio restarted, Ctrl+K found one result for the token. A direct FTS query found the note in the SQLite database under `~/.var/app/com.canpicasoft.joplin-folio/cache/`. The sync folder contained no SQLite files. A second check after restarting both apps found the same note. | `03-search-and-revocation.log`, `07-restart-both-apps.log` |
| Portal recovery | Revoking Folio's named read and write permissions made the document path inaccessible. On restart Folio displayed the path error and offered **Choose sync folder…**. Selecting the original host folder restored access with the same Documents portal ID, `f3df16bf`. A separate full export removal also recovered through the chooser and produced a new ID. | `04-reselect-and-read-only.log`, `05-revoke-app-grant.log` |
| Read-only safety | In a separate fixture with write bits removed, Folio kept the unsuccessful edit open as an unsaved draft and displayed a permissions error. A recursive comparison found identical file paths, SHA-256 hashes, and mtimes before and after the save attempt. | `04-reselect-and-read-only.log`, `read-only-before.txt`, `read-only-after.txt` |
| API library scope | A client scoped to the primary notebook received HTTP 200 on the note over verified TLS. Switching to the secondary folder closed the listener. After explicitly selecting the secondary library and restarting the listener, the old bearer received HTTP 401 and a fresh token from the same credentials received HTTP 404. The secondary fixture deliberately contained the same note ID with a different title. Switching back to the primary restored HTTP 200, then the listener was stopped. | `06-library-api-scope.log` |

The guest installed the candidate with `flatpak install --user --bundle -y "$bundle"`
and ran Folio and its shell probes inside
`/opt/folio-test/plasma-session.sh "$HOME/library plasma session" "$HOME/guest-session.sh"`.
The sandbox probes used `flatpak run --command=sh com.canpicasoft.joplin-folio`
with `test -r` or `test -w` on the original and portal paths.
`flatpak document-info "$SYNC"` showed the permission and backing path before
and after revocation. The test removed the app's permission with
`gdbus call --session --dest org.freedesktop.portal.Documents --object-path /org/freedesktop/portal/documents --method org.freedesktop.portal.Documents.RevokePermissions "$doc_id" com.canpicasoft.joplin-folio "['read','write','grant-permissions']"`.
File evidence used `stat -c '%n mtime=%y'`, `sha256sum`, and `cmp`.

The guest harness and sanitized logs are under the ignored
`out/flatpak-qa/library/` directory. The disposable credentials stayed in
the guest account. The installed workflow passed without a production fix.

## Final candidate

Final OSTree commit `edf292683ca8c04bd3c99f8b2bcdf2ba3c3360b91419a41a46d2cc422b3bf8fd`
showed the re-selection prompt when the isolated Plasma harness used a new
portal data directory and left the old document ID unavailable. Selecting
the original directory through the chooser restored the library, with its
raw host path and sibling still inaccessible in the sandbox. The new grant
survived closing Folio and restarting the entire Plasma session with the
same portal data directory. Ctrl+K found `Round-trip memo` by its body-only
Joplin marker in both runs. See `out/flatpak-qa/final-library-smoke.log` and
`out/flatpak-qa/final-library-restart.log`.

## Noteworthy events

- 2026-12-05. Joplin Desktop needed its account-level `~/.config/joplin-desktop` directory for local IPC even with a disposable `--profile`. The test harness creates the directory and uses only `--remote-debugging-port=49292` for the local DevTools connection.
- 2026-12-05. The API test used the installed desktop listener's fixed port 8443 once the separate loopback test had released it.
