---
id: 3
group: "mcp-tools"
dependencies: [2]
status: "completed"
created: 2026-12-07
skills:
  - cpp-qt
  - mcp
complexity_score: 7
complexity_notes: "The tool catalog, the transport callback type and the /mcp route wiring change one shared type and must compile together. Splitting them needs throwaway stubs. Task 2 already moved the write validation out, so this task only maps tools to the core."
---
# Add scope-filtered MCP write tools, read_notebook and revisions

## Objective
`/mcp` lists and runs `read_notebook` and eight write tools (`create_note`, `update_note`, `move_note`, `trash_note`, `create_notebook`, `rename_notebook`, `move_notebook`, `trash_notebook`). `tools/list` returns the write tools only when the authenticated client's grant has the matching flag. `tools/call` refuses a write tool without the flag with a tool error, and otherwise runs the task 2 write core, so REST and MCP share validation, grant and subtree enforcement, idempotency and error mapping. `read_note` and `read_notebook` return `revision`. MCP writes reach the mutation sink.

## Skills Required
C++20 / Qt 6 and the MCP tools specification (`2026-07-28`: tool annotations, `isError`, `structuredContent`).

## Acceptance Criteria
- [x] `src/FaristolMcpTools.h/.cpp`: an operation enum covering reads and writes; each tool carries its required grant (none, notes, notebooks) and its annotations. `faristolMcpTools(bool notesWrite, bool notebooksWrite)` returns read tools (`list_notebooks`, `list_notebook_contents`, `read_note`, `read_notebook`, `search_library`), plus the four note tools when `notesWrite`, plus the four notebook tools when `notebooksWrite`. Definitions are cached per flag combination.
- [x] Annotations: read tools `readOnlyHint: true`; write tools `readOnlyHint: false`; `destructiveHint: true` only on `trash_note` and `trash_notebook` (false on other writes); `idempotentHint: true` on update/move/rename/trash (revision-conditioned), false on creates; `openWorldHint: false` on all.
- [x] Input schemas (all `additionalProperties: false`): `read_notebook {notebookId}`; `create_note {title, notebookId, body}`; `update_note {noteId, revision, title?, body?}` (at least one of title/body); `move_note {noteId, revision, notebookId}`; `trash_note {noteId, revision}`; `create_notebook {title, parentId: id|null}`; `rename_notebook {notebookId, revision, title}`; `move_notebook {notebookId, revision, parentId: id|null}`; `trash_notebook {notebookId, revision}`. Every write tool has optional `idempotencyKey` (pattern `^[A-Za-z0-9._~-]{1,128}$`). `revision` has pattern `^"[A-Za-z0-9_-]+"$` and is the ETag string exactly as REST returns it (quotes included).
- [x] Output schemas: `read_note` adds required `revision`; `read_notebook` returns the notebook item plus `revision`; note write tools return the note item with `body` and `revision`; notebook create/rename/move return the notebook item with `revision`; trash tools return the `StateChange` object (`kind`, `id`, `state`, `parentId`, `changedCount`) plus `revision`.
- [x] `faristolMcpToolRequest()` validates the new arguments and still rejects unknown keys and bad IDs.
- [x] `src/FaristolMcpTransport.h/.cpp`: the read callback type generalizes to one tool callback (request → `QFuture<result{body, status}>`); `handleFaristolMcp` takes the grant flags (or the resolved client) so `tools/list` returns `faristolMcpTools(notesWrite, notebooksWrite)`; `tools/call` on a write tool whose flag is missing returns a tool error (`isError: true`) without dispatch. 401 still maps to the auth challenge; other failures map to a tool error whose text includes the `code` and `message` (for example `stale_revision: Read the note again before making changes.`).
- [x] `src/FaristolServer.cpp` `/mcp` route: resolves the client once per request, passes its grant flags (absent client → both false), dispatches reads as before (pass the ETag through as `revision` for `read_note` and `read_notebook`; `read_notebook` uses `ReadRoute::Notebook` with revision) and writes to the task 2 core with the same `FaristolApiAccess`, the client ID and the captured `mutationSink`. A missing `idempotencyKey` gets a generated random key that matches the key pattern. `revision` goes in as the condition. Writes use a separate admission budget on the `McpReadBudget` pattern with stricter numbers (8 admitted per second, 2 running) and return 429 "The library is busy. Retry shortly." as a tool error when refused. Continuations are guarded with `QPointer` and decrement the running counter on every path.
- [x] Verification: `cmake --build --preset dev && ctest --preset dev -R 'faristol.headless-api-(server|create)$'` exits 0. Existing MCP test expectations that list tools or annotations may change only where the catalog really changed (new `read_notebook`, `revision` field).

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Files: `src/FaristolMcpTools.h`, `src/FaristolMcpTools.cpp`, `src/FaristolMcpTransport.h`, `src/FaristolMcpTransport.cpp`, `src/FaristolServer.cpp` (the `/mcp` route near lines 1396-1450 and `readRoute()` near line 624).
- The grant flags reaching `/mcp` already include the token scope: `FaristolClientCredentials::authenticatedClient` intersects them. The Approve-flow resolver forces them false.
- `FaristolApiAccess` re-authorizes every write inside the write queue; the `tools/call` flag check is an early refusal, not the only enforcement.
- Everything runs on the `QHttpServer` owner thread.

## Input Dependencies
Task 2: the transport-neutral write core (`writeItem`/`writeTrash` or equivalent) and its outcome struct in `src/FaristolServer.cpp`.

## Output Artifacts
The MCP write tools and revisions, ready for task 4 tests and task 5 docs. Record the final write budget numbers in the task status note so task 5 can document them.

## Implementation Notes
<details>
- Map MCP arguments to the core's field object with the REST names: notes use `title`, `body`, `notebookId`; notebooks use `title`, `parentId` (null allowed). `update_note` sends only the provided title/body; `move_note` sends only `notebookId`; `rename_notebook` sends only `title`; `move_notebook` sends only `parentId`. Trash sends no body (restore is out of scope).
- REST creates require exactly the full field set (2 for notebooks, 3 for notes); the MCP schemas make those fields required.
- The core returns the ETag; put it in the structured result as `revision` (as a string, quotes included). For trash, REST returns `StateChange` as the body and the ETag header; add `revision` the same way.
- The current `/mcp` lambda captures `library` and `context` by reference and builds `FaristolApiAccess` with a resolver lambda. Get the grant flags from `access.authenticatedClient()` (its `grant` optional has `notesWrite`/`notebooksWrite`) before calling `handleFaristolMcp`.
- To read the ETag for `read_note`/`read_notebook`, `LibraryReadResult` already carries `etag`; it is dropped at the `.then` around line 1444. For notes, `directRead` passes `LibrarySource::noteETag(result.note)`; for notebooks it passes `result.etag` only when `withRevision` was requested (ReadRoute::Notebook).
- Generate missing idempotency keys with `QUuid::createUuid().toString(QUuid::WithoutBraces)` (matches the key pattern).
- Tool error text: keep `reply.body.value("message")` and prefix the `code` when present, so clients can detect `stale_revision` etc.
- Run ctest with `LD_LIBRARY_PATH=/tmp/folio-sift-resume.DGWkTtFQ/jopl0246-sdk/root/usr/lib/x86_64-linux-gnu` exported; without it the test binaries cannot load libQt6WebSockets/libQt6HttpServer.
- Build environment: the host has no system Qt6HttpServer. `build/dev` is already configured with the local SDK cache arguments. Do not reconfigure or delete `build/dev`. Wrap every build and ctest command in `flock /home/e0ipso/.t3/worktrees/faristol/t3-ad877c73-cbc399eb601addb6/build/.agent.lock <command>`.
- Run only the suites named above. Run `clang-format -i` on changed C++ files. Do not commit.
</details>

## Status note

- Write budget: 8 write calls admitted per one-second window, 2 write calls running at the same time. Reads keep 32 per second and 8 running. Each budget has its own counters. A refused call returns HTTP status 429 inside the tool result, as a tool error with the text `The library is busy. Retry shortly.` (no code prefix, the same as reads).
- Tool error text: `<code>: <message>` when the error body has a `code`, else `<message>`. Examples: `stale_revision: Read the note again before making changes.`, `not_found: The item is unavailable.`, `permission_denied: The client cannot write to this item.`. A call to a write tool without the grant flag returns `insufficient_scope: The token does not grant this tool.` before dispatch. Invalid arguments return `The tool arguments are invalid.`. HTTP status 401 still maps to the auth challenge.
- Catalog: read-only grant 5 tools (`list_notebooks`, `list_notebook_contents`, `read_note`, `read_notebook`, `search_library`). Notes write adds 4 tools (9 in total). Notebooks write adds 4 tools (9 in total). Both flags give 13 tools.
- Deviation: `update_note` has no top-level `anyOf` in its input schema. Some clients refuse a tool whose input schema has `anyOf`, `oneOf` or `allOf` at the top level. `faristolMcpToolRequest()` refuses a call without `title` or `body`, and the tool description says so.
- Deviation: the read budget now uses the same release slot as the write budget. The slot releases its running place on every completion path, including a cancelled future.
- For task 4: the core refuses a write when the client ID is not a 32-character hex ID (`LibraryCreates.cpp`, `validResourceId(clientId)`). The `guardedMcpReadTools` fixture client IDs `1` and `2` therefore get `permission_denied` on create. Write-grant fixture clients need 32-character hex IDs.
- Verification: `cmake --build --preset dev && ctest --preset dev -R 'faristol.headless-api-(server|create)$'` exited 0 (2 of 2 tests passed). A temporary smoke check, removed before the final run, ran create, stale revision, update, outside-subtree create, notebook create, note trash and notebook trash through `/mcp` on both fixtures. Notebook trash on Web Clipper returned `permission_denied`, as the plan expects. The mutation sink was not observed in a test. Task 4 must cover it.
