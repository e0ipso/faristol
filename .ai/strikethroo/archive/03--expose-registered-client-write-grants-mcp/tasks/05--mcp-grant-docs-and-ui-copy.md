---
id: 5
group: "docs"
dependencies: [3]
status: "completed"
created: 2026-12-07
skills:
  - technical-writing
  - qml
complexity_score: 3
---
# Document which grants apply over MCP in the docs and the API Server page

## Objective
README, `docs/api/README.md`, `docs/api/connect-mcp.md` and `src/ApiServerPage.qml` say that registered clients get MCP write tools that match their grants and that the local Approve flow is read-only. The MCP docs list the new tools and explain revisions, idempotency keys, the write budget and the 64 KB body limit.

## Skills Required
Technical writing and QML (Kirigami copy only).

## Acceptance Criteria
- [x] `README.md` MCP section (around lines 74-76): the heading no longer says "read-only"; the text states the grant rule.
- [x] `docs/api/README.md` MCP sections (around lines 31-33, 44, 75-76, 82-109, 117): `scopes_supported` lists three scopes; the challenge stays `library:read`; the Approve flow narrows to `library:read`; clients should omit `scope` or request only granted scopes (else `invalid_scope`); a write-tools table with each tool, its required scope and its REST equivalent; `read_notebook`; `revision` (from `read_note`/`read_notebook`, the REST ETag string with quotes) is required by update/move/trash; optional `idempotencyKey` and safe retries after `write_unconfirmed`/`operation_in_progress`; the write budget numbers from task 3; the 64 KB `/mcp` body limit (HTTP 413); Clipper refuses notebook trash cascades.
- [x] `docs/api/connect-mcp.md` (around line 41 and lines 109-156): the scope example and the client-credentials section match the above.
- [x] `src/ApiServerPage.qml` MCP card text (around lines 226/231) and grant dialog help (around line 481) state the rule. Colors, icons and sizing stay theme-bound; only strings change.
- [x] `tests/tst_configure.qml` assertions matching those strings are updated, not removed.
- [x] Verification: `cmake --build --preset dev && ctest --preset dev -R 'faristol.configure$'` exits 0, and `grep -n "read-only MCP" README.md docs/api/*.md` prints nothing.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Write in plain, short sentences (the project docs use a controlled, simple style). No marketing tone.
- `docs/api/openapi.yaml` stays unchanged (REST only).

## Input Dependencies
Task 3: final tool names, schemas and write budget numbers (read `src/FaristolMcpTools.cpp` and the `/mcp` route in `src/FaristolServer.cpp`).

## Output Artifacts
Updated docs, QML copy and QML test strings.

## Implementation Notes
<details>
- Read the current text first and keep its structure; change only what is wrong or missing.
- The QML strings are wrapped in `i18n`/`qsTr` (check which); keep the same wrapper.
- `tests/tst_configure.qml` finds strings exactly; search it for fragments of the strings you change.
- Run ctest with `LD_LIBRARY_PATH=/tmp/folio-sift-resume.DGWkTtFQ/jopl0246-sdk/root/usr/lib/x86_64-linux-gnu` exported; without it the test binaries cannot load libQt6WebSockets/libQt6HttpServer.
- Build environment: `build/dev` is configured with local SDK cache arguments; do not reconfigure it. Wrap every build and ctest command in `flock /home/e0ipso/.t3/worktrees/faristol/t3-ad877c73-cbc399eb601addb6/build/.agent.lock <command>` because another agent may build in parallel.
- Run qmllint on `src/ApiServerPage.qml` if a `qmllint` binary or `all_qmllint` target is available. Do not commit.
</details>
