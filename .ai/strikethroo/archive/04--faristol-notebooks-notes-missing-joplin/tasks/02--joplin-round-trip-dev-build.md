---
id: 2
group: "reproduction"
dependencies: []
status: "completed"
created: 2026-12-06
skills:
  - linux-sandboxing
  - joplin-sync
complexity_score: 6
complexity_notes: "Drives two GUI apps against an external program (Joplin Desktop) in a sandbox. It cannot be split further: the evidence comes from one continuous run."
---
# Round trip with the dev build and Joplin Desktop 3.7.24

## Objective
Get evidence of what Joplin Desktop 3.7.24 does with a child notebook and a note in it that the Faristol dev build creates in a File system sync folder.

## Skills Required
- `linux-sandboxing`: Bubblewrap, Xvfb, KWin, D-Bus session, AT-SPI.
- `joplin-sync`: Joplin profile settings, Data API, DevTools-driven sync, sync log.

## Acceptance Criteria
- [ ] The Joplin AppImage SHA-256 equals `64d544b8c865b53d975d1cc9438300465be860dfd9b6c7d4bb6f66a9f3777584`.
- [ ] Joplin and Faristol run in one offline Bubblewrap sandbox (only `lo` in `/proc/net/dev`), with a new Joplin profile (`sync.target` 2, `sync.2.path` an empty new folder, `sync.interval` 0, Web Clipper on, random token).
- [ ] Joplin creates a parent notebook and syncs. Faristol (dev build of the current HEAD) opens the folder, creates a child notebook under the parent, creates a note in the child with a title and two body paragraphs, and saves.
- [ ] Before the next Joplin sync, a snapshot of the folder is kept: file list, mtimes, SHA-256, and the two new item files.
- [ ] After the Joplin sync, the evidence includes the sync log lines and counts, `GET /folders` and `GET /notes/<id>?fields=title,body,parent_id` results, `temp/` listing, and a search of the log for `On file` and `Missing required property`.
- [ ] A result file `result.md` in the evidence directory states PASS (Joplin shows the child notebook under its parent, and the note with its title and body, after one sync) or FAIL with the failing step and evidence.
- [ ] Evidence stays outside the checkout. `git status --short` in the checkout shows no new evidence files.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Joplin 3.7.24 AppImage. A copy with the right digest may exist at `/tmp/folio-sift-resume.DGWkTtFQ/jopl-0244.qSxxOCcc/Joplin.AppImage`; check its digest before use. Do not download from any other source than the official GitHub release if a download is needed.
- Earlier harness scripts may exist in `/tmp/folio-api-parity.ueLMsZ48/` (`run-real.sh`, `round-trip.py`, `run-both.sh`). Read any script in full before you run or adapt it. Copy what you reuse into the evidence directory; do not run it from that directory.
- Faristol dev build: `cmake --preset dev && cmake --build --preset dev` in the checkout.
- Drive Faristol with `docs/tools/orca-check/atspi.py` and `xte`, or start the create through the same UI path the user takes (New notebook action, then New note in the new notebook).

## Input Dependencies
None.

## Output Artifacts
- Evidence directory path (in the session scratchpad, outside the checkout) with `result.md`, snapshots, the Joplin log and Data API responses.
- A short summary in the task's Implementation Notes "Result" section: PASS/FAIL, the Faristol revision, the counts from the Joplin log.

## Implementation Notes
<details>

1. Read `.ai/kenkeep/nodes/joplin-sync/practice-run-joplin-desktop-offline-in-bubblewrap.md`, `docs/research/joplin-sync-folder-round-trip.md` (Setup section) and `docs/research/joplin-filesystem-sync.md`.
2. Read the earlier scripts in `/tmp/folio-api-parity.ueLMsZ48/` and reuse their sandbox setup. Write new scripts in the evidence directory.
3. Use only disposable profiles and folders. Never point anything at `~/.config/joplin-desktop` or a real sync folder.
4. Faristol's settings file under the sandbox's `XDG_CONFIG_HOME` can name the sync folder, so Faristol opens it at start (see how the earlier run did it).
5. Joplin syncs about 15 s after a local change with `sync.interval` 0. Take the folder snapshot right after the Faristol save, then click Synchronize through DevTools, and read counts from the log.
6. If the run fails, keep collecting evidence for the cause: compare the Faristol-made notebook file byte by byte with a notebook file Joplin wrote in the same folder, check mtimes against Joplin's delta context, and check the log for the new ids.
7. After the run, stop all sandbox processes. Delete the Joplin profile and sync folder copies that are not needed as evidence. Keep the evidence directory until task 5 is done.
8. Write the result into this task file under a new `## Result` heading.
</details>

## Result

**PASS.** The dev build did not reproduce issue #11. After one sync, Joplin Desktop 3.7.24 showed the notebook that Faristol made under its parent, and the note in that notebook with its title and two-paragraph body.

- Faristol revision: HEAD `9f7a468e7ac435b87b4595773970e181976723ca`, built from `git archive HEAD` outside the checkout with the dev preset (target `faristol`). Joplin AppImage SHA-256 `64d544b8c865b53d975d1cc9438300465be860dfd9b6c7d4bb6f66a9f3777584`, `app.asar` version 3.7.24.
- Sandbox: Bubblewrap, offline (only `lo`), Xvfb, private D-Bus and AT-SPI. Inside Bubblewrap, `dbus-daemon` cannot query AppArmor because `/sys` is read-only, so both buses run with `<apparmor mode="disabled"/>`.
- Path: Joplin Data API made the parent `Issue 11 parent` (`3056b5b6…`), then synced. Faristol UI via AT-SPI and `xte`: **Choose sync folder…** (KDE folder dialog, path typed), open parent, **New notebook** `Faristol child` (`6c9b3642…`), open it, **New note**, title plus two paragraphs, **Ctrl+S** (`e000fab2…`). The folder snapshot was taken before the Joplin sync. Synchronize was clicked through DevTools.
- Faristol files: the notebook has the same 15 keys, in the same order, as Joplin's own notebook file. The note has Joplin's 31 keys. Both end with `type_: <n>` and no newline. `temp/` was empty. Both mtimes were later than the previous delta timestamp.
- Joplin log, final sync: `BasicDelta (enhanced) … "older":0,"newer":2,"equal":10`, `createLocal: remote exists but local does not` for both ids, `fetchingTotal: 2`, `fetchingProcessed: 2`, `createLocal: 2`, `Total folders: 3`, `Total notes: 6`. `On file`: 0. `Missing required property`: 0. `temp/` empty after the sync. The sync rewrote no file.
- Data API: `GET /folders` lists `Faristol child` with `parent_id` `3056b5b6…`. `GET /notes/e000fab2…?fields=title,body,parent_id` returns `Issue 11 note in Faristol child`, `First paragraph typed in Faristol.\n\nSecond paragraph typed in Faristol.`, `parent_id` `6c9b3642…`. Joplin's sidebar showed the parent expanded, with the child under it.
- Conclusion: the evidence does not support candidate (5), a notebook-file or note-in-new-notebook defect. Candidate (3), a collapsed parent, is weak for Joplin 3.7.24. The Flatpak/portal path (task 3) and the other candidates are still open.
- Evidence directory: `/tmp/claude-1000/-home-e0ipso--t3-worktrees-faristol-t3-280aba4e-fff451255c44f081/ca3f6085-66d5-4765-bc87-10f0af59dfdd/scratchpad/task2` (`result.md` has the details and the file list).
