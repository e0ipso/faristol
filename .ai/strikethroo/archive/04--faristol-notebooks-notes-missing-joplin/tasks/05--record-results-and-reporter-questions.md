---
id: 5
group: "documentation"
dependencies: [2, 3, 4]
status: "completed"
created: 2026-12-06
skills:
  - technical-writing
complexity_score: 3
---
# Record the round-trip results and draft the reporter questions

## Objective
Record the notebook-and-note round trip in the research docs, add any new Joplin rule, and, if no run failed, draft the questions for the reporter in the plan directory.

## Skills Required
- `technical-writing`: the project's research-doc style (plain, short sentences, evidence-first).

## Acceptance Criteria
- [ ] `docs/research/joplin-sync-folder-round-trip.md` has a new section for the notebook-and-note round trip: Faristol revision(s) and builds tested, Joplin version and AppImage digest, steps, a results table, the Joplin log summary (counts, no `On file`/`Missing required property` for the new ids, or the errors found), and evidence cleanup.
- [ ] If a new Joplin rule was found, `docs/research/joplin-filesystem-sync.md` and a kenkeep joplin-sync node record it. If not, neither file changes.
- [ ] If no Faristol build failed, `.ai/strikethroo/plans/04--faristol-notebooks-notes-missing-joplin/reporter-comment-draft.md` exists with the questions from the plan (Faristol build, folder path shown in Faristol, Joplin version and `sync.2.path`, whether a sync finished, Joplin log lines for the new ids, whether they looked under the parent notebook). It is not posted.
- [ ] No evidence files are in the checkout (`git status --short` shows only the planned doc, test and source changes). The disposable sandbox, profiles and folders are deleted.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Markdown. Follow the voice of the existing round-trip doc.

## Input Dependencies
- `## Result` sections of tasks 2, 3 and 4, and their evidence directories.

## Output Artifacts
- Updated research docs, optional kenkeep node, optional reporter comment draft.

## Implementation Notes
<details>

1. Read `docs/research/joplin-sync-folder-round-trip.md` in full and match its structure (Setup, Steps and results, Problems found, Evidence and cleanup).
2. Add one dated section (6 December 2026) rather than rewriting the existing record.
3. Keep only facts that the evidence shows. Label anything unverified.
4. After writing, delete the evidence directories and any disposable Flatpak installation, and record that in the doc's cleanup paragraph.
</details>

## Result

Status: completed. Pre-task hook: this is a documentation task with no production code, so it adds no test.

- `docs/research/joplin-sync-folder-round-trip.md`: the intro has two new sentences that point to the new record. The new section is "Notebook and note round trip (6 December 2026)" with these subsections: Builds, Setup changes from the first run, Steps, Results (a table for the dev build and the Flatpak bundle), Joplin log, Problems and deviations, Evidence and cleanup. The existing sections did not change.
- Builds in the record: dev build `9f7a468` (binary SHA-256 `ef7faff1…`), Flatpak bundle from `308ba1f` (SHA-256 `bc31c48d…`, OSTree commit `efc80e91…`), Joplin AppImage SHA-256 `64d544b8…3777584`, version 3.7.24. `git diff --stat 9f7a468 308ba1f` shows only plan files and `tests/tst_sync_folder.qml`. `git log v0.1.0..HEAD` on the four create and write source files is empty.
- The record states the deviations: the D-Bus AppArmor workaround and the disabled service activation in Bubblewrap, the Flatpak run outside Bubblewrap with network access, the portal URI from the private runtime directory and the settings path that the test wrote, and the `ostree pull-local` hard links.
- No new Joplin rule. The delta report (`"older":0,"newer":2,"equal":10`, `createLocal: remote exists but local does not`) agrees with "Change detection" in `docs/research/joplin-filesystem-sync.md` and with the kenkeep node `practice-joplin-file-sync-applies-only-newer-updated-time`. Neither file changed.
- `reporter-comment-draft.md` in this plan directory has the draft comment for issue #11. It asks for the Faristol build and version, the sync folder that Faristol shows, the Joplin version, sync target and `sync.2.path`, another tool that syncs the folder, a finished Joplin sync, the Joplin log lines for the new ids, a look under the parent and in All notes, what Faristol showed after each step, and the state after a restart. It is not posted.
- Not checked again by this task: the `collapsedFolderIds` setting comes from task 4, which read it from the 3.7.24 bundle. The AppImage was already deleted.
- Cleanup: the evidence directories `task2/` and `task3/` in the session scratchpad are deleted. The disposable Flatpak installation, the session runtime directory, the Joplin profiles and the sync folders were already gone (`ls` found none of them).
- `git status --short` lists only the round-trip doc, the draft and this task file.
