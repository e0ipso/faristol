---
id: 4
group: "tests"
dependencies: [1, 3]
status: "completed"
created: 2026-12-07
skills:
  - cpp-qt
  - qtest
complexity_score: 5
---
# Test MCP tool filtering and write enforcement on both backends

## Objective
`tests/faristolapiservertest.cpp` proves that `tools/list` follows the grant flags, that MCP writes succeed inside the subtree on the sync-folder and Web Clipper fixtures, and that MCP refuses writes without the scope, outside the subtree and with a stale revision. It also proves that Approve-flow tokens stay read-only.

## Skills Required
C++/Qt Test (data-driven tests, the existing HTTPS and MCP helpers).

## Acceptance Criteria
- [x] The `guardedMcpReadTools` fixture resolver can set `notesWrite`/`notebooksWrite`. A data-driven check asserts the `tools/list` names for read-only, notes:write, notebooks:write and both: 5, 9, 9 and 13 tools.
- [x] A data-driven write test runs on the sync-folder and Web Clipper fixtures with a subtree grant and both flags: `create_note`, `read_note` → `revision`, `update_note`, `move_note`, `trash_note`, `create_notebook`, `read_notebook` → `revision`, `rename_notebook`, `move_notebook`, `trash_notebook` (on Clipper, `trash_notebook` gives a tool error containing `permission_denied`, matching REST). Each success checks `structuredContent` and the backend state.
- [x] Refusals: a direct `tools/call` of `create_note` with a notes-less grant gives `isError: true`; `create_note` with a `notebookId` outside the subtree gives `isError: true`; `update_note` with a wrong `revision` gives a tool error containing `stale_revision`.
- [x] A registered client (real `FaristolClientCredentials`) with all three grants obtains a `/mcp` token with no scope and sees 13 tools; the Approve-flow token (requested with all three scopes) lists only read tools.
- [x] The MCP writes reach the listener's mutation sink (assert at least one recorded mutation with the MCP client ID).
- [x] Verification: `cmake --build --preset dev --target faristol-api-server-tests && ctest --preset dev -R 'faristol.headless-api-server$'` exits 0.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- File: `tests/faristolapiservertest.cpp`. Helpers: `requestMcp`, `mcpHeaders`, `mcpRequestBody`, `McpOAuthFixture`, `requestToken`; fixtures from `tests/clipperfixture.h` and the sync-folder setup used by `guardedMcpReadTools`.
- Use the private `FaristolHttpsListener(MutationSink, McpClientResolver)` constructor (test is a friend) for grant-flag combinations.

## Input Dependencies
Task 1 (scope parsing) and task 3 (write tools, revisions, filtering).

## Output Artifacts
New and extended test functions in `tests/faristolapiservertest.cpp`.

## Implementation Notes
<details>
Test philosophy: write a few tests, mostly integration.
- Write tests for custom business logic, critical workflows, edge cases and error conditions in core functionality, and integration points.
- Do not write tests for third-party library functionality, simple CRUD without custom logic, trivial getters/setters, or obvious functionality.
- Combine related scenarios into one data-driven test rather than one test per operation.

Guidance:
- Read `guardedMcpReadTools_data()`/`guardedMcpReadTools()` first; it already builds both backends and a fixture resolver. Extend that pattern rather than building new fixtures.
- `tools/call` needs the `Mcp-Name` header; `requestMcp` adds it from `params.name`.
- `revision` is the ETag string with quotes, e.g. `"\"abc\""` in JSON.
- Keep assertions exact. Do not weaken existing assertions.
- Run ctest with `LD_LIBRARY_PATH=/tmp/folio-sift-resume.DGWkTtFQ/jopl0246-sdk/root/usr/lib/x86_64-linux-gnu` exported; without it the test binaries cannot load libQt6WebSockets/libQt6HttpServer.
- Build environment: `build/dev` is configured with local SDK cache arguments; do not reconfigure it. Wrap every build and ctest command in `flock /home/e0ipso/.t3/worktrees/faristol/t3-ad877c73-cbc399eb601addb6/build/.agent.lock <command>` because another agent may build in parallel.
- Run only the suite above. Run `clang-format -i tests/faristolapiservertest.cpp`. Do not commit.
</details>
