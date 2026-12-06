---
id: 3
group: "tests"
dependencies: [2]
status: "completed"
created: 2026-12-06
skills:
  - qt-test
  - oauth2
complexity_score: 5
---
# Test registered-client MCP access on loopback and non-loopback listeners

## Objective
Add C++ integration tests in `tests/faristolapiservertest.cpp` that prove the new token audience rules, the route split and the metadata per listener type, using the replaceable loopback predicate to run non-loopback paths on `127.0.0.1`.

## Skills Required
Qt Test (C++) and OAuth 2.0 / MCP authorization.

## Acceptance Criteria
- [x] Non-loopback listener (predicate forced false, OAuth configuration present, MCP enabled), one new test function:
  - a registered client with a notebook grant gets a token from `/oauth/token` with `resource=<origin>/mcp`, then `server/discover` gives 200 and a read tool call returns only items inside the grant root (fixture with one notebook inside and one outside the grant);
  - a plain REST token gives 401 on `/mcp`; the `/mcp`-bound token gives 401 on `/v1/notebooks`;
  - `resource=<origin>/v1` gives 400 `invalid_target`;
  - a client with no grant gets 403 on `/mcp`; after `revokeClient` and after `rotateClient`, the old `/mcp`-bound token gets 401;
  - `/mcp/oauth/authorize` and `/mcp/oauth/token` give 404 and the consent callback counter stays 0;
  - server metadata has exactly the non-loopback fields from task 2, and the protected-resource metadata `resource` is `<origin>/mcp`;
  - `setMcpEnabled(false)` gives 404 on `/mcp` and both metadata routes while `/v1/notebooks` with a plain token still gives 200; `mcpUrl()` is non-empty while enabled.
- [x] Loopback: in `mcpOAuthAuthorization`, an `/mcp`-bound registered-client token also gives 200 on `/mcp`, and the existing Approve-flow and metadata assertions are unchanged. The existing `discover(bearer(restToken))` 401 assertion stays.
- [x] Rate limit: `/mcp`-bound token requests count against the same per-peer limit as plain ones (for example 10 mixed requests succeed, the 11th gives 429), in whichever existing test already covers the limit, or the new test.
- [x] An IPv6 loopback listener (`::1`) accepts `resource=https://[::1]:<port>/mcp` if the image supports IPv6; skip with `QSKIP` otherwise.
- [x] `ctest --preset dev -R faristol.headless-api-server -V` (or the actual test name from `ctest -N`) passes in the `faristol-ci` image and lists the new function.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Reuse helpers already in the file: `requestHttps`, `requestToken`, `requestMcp`, `mcpHeaders`, `mcpRequestBody`, `bearer`, `statePaths`, `writeFixtureFile`, `McpOAuthFixture`. Extend `requestToken` with an optional `resource` argument rather than copying it.
- Set the listener's loopback predicate through the friend access before `server.start()`.

## Input Dependencies
Tasks 1 and 2.

## Output Artifacts
Passing tests that prove plan success criteria 1-4.

## Implementation Notes
<details>

Test philosophy (copied from the generation rules): write a few tests, mostly integration. Test custom logic, critical workflows, edge cases and integration points. Do not test framework behaviour, trivial getters or simple CRUD. Combine related scenarios in one test function instead of one function per case.

1. Read `mcpStreamableHttp` (~719) and `mcpOAuthAuthorization` (~890) first; copy their fixture setup.
2. For the read-tool scope check, use the tool names the MCP transport exposes (see `src/FaristolMcpTransport.cpp` for tool names and the `tools/call` body shape used elsewhere in the test file).
3. Add the new slot to the class declaration in the test file.
4. Build and run in Docker from the worktree root:
   ```sh
   docker run --rm --cap-drop DAC_OVERRIDE --cap-drop DAC_READ_SEARCH --cap-drop FOWNER \
     -v "$PWD:$PWD" -w "$PWD" faristol-ci bash -c 'cmake --preset dev && cmake --build --preset dev -j"$(nproc)" && ctest --preset dev'
   ```
5. If a test fails because of a production defect, fix the root cause in production code; never weaken an assertion to pass.
6. Commit as `test(api): ...` without trailers.
</details>
