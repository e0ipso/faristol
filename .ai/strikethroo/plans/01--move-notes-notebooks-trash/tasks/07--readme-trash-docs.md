---
id: 7
group: "docs"
dependencies: [5]
status: "completed"
created: 2026-12-07
skills:
  - technical-writing
complexity_score: 2
---
# Document Move to Trash in the README

## Objective
Describe the trash feature for end users in README.md, next to the cover instructions, and add one caller sentence to `docs/api/README.md` if that section lists callers.

## Skills Required
Technical writing (plain, end-user English).

## Acceptance Criteria
- [x] README.md, near the cover instructions (around line 15), describes **Move to Trash** for notes and notebooks: the entry points (notebook menu and cover right-click, notebook tree menu, note right-click / Menu key, toolbar **More** menu, Delete key), no dialog for notes plus **Undo**, the notebook confirmation with counts, restoring from Joplin's Trash, and that Joplin Clipper (service) libraries cannot move notebooks to the Trash, and that read-only libraries and the Scratchpad do not offer it.
- [x] `docs/api/README.md` §"Trash and restore": one sentence that the desktop UI uses the same pipeline and journal, only if the section describes callers; otherwise unchanged.
- [x] CHANGELOG.md is not edited.
- [x] `git diff --stat` shows only README.md (and at most docs/api/README.md).

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
Match the existing README tone and Markdown style. Use labels exactly as they appear in the UI from task 5.

## Input Dependencies
Task 5 (final UI labels).

## Output Artifacts
Updated README.md.

## Implementation Notes
<details>
<summary>Detailed guidance</summary>

- Read README.md lines 1–60 first; keep the new text short (one paragraph or a short list).
- Do not call the action "Delete".
</details>

## Execution Notes
README.md has one new paragraph after the cover instructions. `docs/api/README.md` §"Trash and restore" does not list callers, so it is unchanged. CHANGELOG.md is unchanged.
