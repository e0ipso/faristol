---
id: 1
group: "oauth-scopes"
dependencies: []
status: "completed"
created: 2026-12-07
skills:
  - cpp-qt
  - oauth
complexity_score: 3
---
# Advertise all scopes in discovery and widen Approve-flow scope parsing

## Objective
Both MCP discovery documents list `library:read`, `notes:write` and `notebooks:write` in `scopes_supported`. `authorize()` accepts a known scope set that contains `library:read` and still issues `library:read` only. The `WWW-Authenticate` challenge keeps `scope="library:read"`.

## Skills Required
C++/Qt (QtHttpServer, QJson) and OAuth 2.0 scope semantics (RFC 6749 §3.3).

## Acceptance Criteria
- [x] `resourceMetadata()` and both branches of `serverMetadata()` in `src/FaristolMcpOAuth.cpp` publish `["library:read","notes:write","notebooks:write"]`.
- [x] `challenge()` still ends with `scope="library:read"`.
- [x] `authorize()` accepts an empty scope, `library:read`, and any space-separated set of known scopes that contains `library:read` (for example `library:read notes:write notebooks:write`). It refuses an unknown scope, or a set without `library:read`, with `invalid_scope`. The token response scope stays `library:read`.
- [x] `FaristolClientCredentials::exchange` is unchanged.
- [x] `tests/faristolapiservertest.cpp`: the exact metadata expectations (`nonLoopbackMcpListener` near line 1246 and any `mcpOAuthAuthorization` metadata comparisons) list the three scopes. `mcpOAuthAuthorization` gains cases: all three scopes requested → token `scope` is `library:read`; `library:read bogus:scope` → `invalid_scope`; `notes:write` alone → `invalid_scope`.
- [x] Verification: `cmake --build --preset dev --target faristol-api-server-tests && ctest --preset dev -R 'faristol.headless-api-server$'` exits 0.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- File: `src/FaristolMcpOAuth.cpp` (constant `scope` at line 26; metadata at lines ~132-149; challenge ~160; authorize scope check ~183-185; token response ~265).
- Keep the challenge scope constant separate from the supported-scope list.

## Input Dependencies
None.

## Output Artifacts
Updated discovery metadata and `authorize()` scope parsing; updated OAuth test expectations.

## Implementation Notes
<details>
- Replace `constexpr auto scope = "library:read";` with a read scope constant (`library:read`, used by the challenge and the issued token) and a list of supported scopes (`library:read`, `notes:write`, `notebooks:write`). Build a `QJsonArray` from the list for `scopes_supported`.
- In `authorize()`, split `requestedScope` on single spaces (`QByteArray::split(' ')`). Reject when any element is empty (double spaces, leading/trailing spaces), unknown, or when `library:read` is absent. Empty `requestedScope` stays accepted. Duplicates of a known scope may be accepted.
- Do not touch grant forcing (`grant->notesWrite = false; grant->notebooksWrite = false;`).
- Tests live in `tests/faristolapiservertest.cpp`. Look at `McpOAuthFixture::authorize` (around line 211-245) to see how the authorize query is built; add a `scope` parameter if it has none. Do not loosen existing assertions; change only the scope list expectations.
- Run ctest with `LD_LIBRARY_PATH=/tmp/folio-sift-resume.DGWkTtFQ/jopl0246-sdk/root/usr/lib/x86_64-linux-gnu` exported; without it the test binaries cannot load libQt6WebSockets/libQt6HttpServer.
- Build environment: the host has no system Qt6HttpServer. `build/dev` is already configured with the local SDK cache arguments. Do not reconfigure or delete `build/dev`. Wrap every build and ctest command in `flock /home/e0ipso/.t3/worktrees/faristol/t3-ad877c73-cbc399eb601addb6/build/.agent.lock <command>` because another agent may build in parallel. If a compile error comes from a file you did not touch, another agent is editing it: wait a minute and retry.
- Run only the suite named above; the full ctest run is too slow.
- Run `clang-format -i` on the C++ files you changed.
- Do not commit.
</details>
