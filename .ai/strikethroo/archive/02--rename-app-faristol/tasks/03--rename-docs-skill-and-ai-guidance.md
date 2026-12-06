---
id: 3
group: "docs-rename"
dependencies: []
status: "completed"
created: 2026-12-05
skills:
  - technical-writing
  - markdown
complexity_score: 4
execution_profile: "docs-and-config"
---
# Rename the docs, the agent skill, and the AI guidance to Faristol

## Objective
Remove every `Folio`/`folio`/`joplin-folio` name from `README.md`, `PRD.md`, `AGENTS.md`, `docs/**`, `packaging/flatpak/README.md`, `skills/folio-api` (renamed to `skills/faristol-api`), `skills-lock.json`, `.ai/strikethroo/config/STRIKETHROO.md`, and `.ai/kenkeep/**`. Do not change `.ai/strikethroo/archive/**` or `.ai/strikethroo/plans/**`.

## Skills Required
Technical writing and Markdown.

## Acceptance Criteria
- [ ] `git grep -n -i folio -- README.md PRD.md AGENTS.md docs skills skills-lock.json packaging/flatpak/README.md .ai/strikethroo/config .ai/kenkeep` returns nothing.
- [ ] `git ls-files docs skills .ai/kenkeep | grep -i folio` returns nothing (the `docs/media/folio-*` deletions and the `faristol-*` additions must be staged with `git add -A docs/media`).
- [ ] `git grep -n -E 'joplin-faristol|Joplin Faristol'` in the same paths returns nothing.
- [ ] Every Markdown link and anchor in `README.md` that pointed at a renamed heading or file resolves (for example `#install-folio` → `#install-faristol`; `docs/media/faristol-*` exists).
- [ ] `skills/faristol-api/SKILL.md` has `name: faristol-api` and `python3 -I skills/faristol-api/scripts/faristol.py --help` exits 0.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Product name "Joplin Folio" / "Folio" → "Faristol". App ID `com.canpicasoft.joplin-folio` → `com.canpicasoft.faristol`. Binary `joplin-folio` → `faristol`. Class names `Folio*` → `Faristol*`, file names `src/Folio*` → `src/Faristol*`, `tests/folioapiservertest.cpp` → `tests/faristolapiservertest.cpp`, CMake `FOLIO_*` → `FARISTOL_*`, `cmake/FolioVersion*.cmake` → `cmake/FaristolVersion*.cmake`, QML URI `com.canpicasoft.folio` → `com.canpicasoft.faristol`, `folio-library` → `faristol-library`, CI names `folio-ci` etc. → `faristol-ci`, Flatpak manifest `packaging/flatpak/com.canpicasoft.faristol.json`, RPM spec `packaging/rpm/faristol.spec`, repository URL `github.com/e0ipso/faristol`.
- `git mv skills/folio-api skills/faristol-api`; `git mv skills/faristol-api/scripts/folio.py skills/faristol-api/scripts/faristol.py`; update the `name:`, description, references, and any `skills-lock.json` entry for the local skill.
- `git mv .ai/kenkeep/nodes/qml-ui/practice-read-and-write-folio-settings-explicitly.md` to the `faristol` name, and update every link to it. Regenerate kenkeep indexes (`GRAPH.md`, `FOLDER_SUMMARIES.md`, `ENTRY.md`) with kenkeep's own tooling if it has a generator (check `npx kenkeep --help`); otherwise edit them.
- `.ai/strikethroo/config/STRIKETHROO.md`: "Joplin Folio development" section → "Faristol development".

## Input Dependencies
None. The names are fixed by the plan; task 1 and task 2 apply the same names to code and packaging at the same time. The working tree already has a partial README change and the `docs/media/faristol-*` files. Keep them and complete the work.

## Output Artifacts
Docs, skill, and AI guidance that use only the Faristol names.

## Implementation Notes
<details>
<summary>Detailed steps</summary>

1. List files: `git grep -l -i folio -- README.md PRD.md AGENTS.md docs skills skills-lock.json packaging/flatpak/README.md .ai/strikethroo/config .ai/kenkeep`.
2. `git mv` the skill directory, the script, and the kenkeep node file first. Run `git add -A docs/media` to stage the existing media rename.
3. Replace in THIS ORDER: `joplin-folio` → `faristol`, `Joplin Folio` → `Faristol`, `JoplinFolio` → `Faristol`, `FOLIO` → `FARISTOL`, `Folio` → `Faristol`, `folio` → `faristol`. Then read the full diff. Fix grammar, sentence flow, Markdown table alignment, and heading anchors. "Joplin" stays where it names the Joplin application, its sync-folder format, or the user's Joplin library.
4. In `skills/faristol-api/scripts/faristol.py`, change only names (program name, help text, user agent, env-var names that contain FOLIO). Check whether the app's C++ code reads any env var the script sets; if so it must match task 1's `FARISTOL_*` name.
5. Do not edit `.ai/strikethroo/archive/**` or `.ai/strikethroo/plans/**`. Do not edit `src/`, `tests/`, `cmake/`, `data/`, `packaging/` (except `packaging/flatpak/README.md`), `.github/`, or `package*.json`. Do not commit.
6. Run the acceptance commands and check that every relative link in `README.md` points at an existing file.

No new tests: documentation only.
</details>
