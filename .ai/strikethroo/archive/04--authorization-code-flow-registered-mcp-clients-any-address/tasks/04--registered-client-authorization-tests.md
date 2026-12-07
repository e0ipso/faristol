---
id: 4
group: "verification"
dependencies: [2, 3]
status: "completed"
created: 2026-12-07
skills:
  - qt-test
  - oauth-security
complexity_score: 6
complexity_notes: "Many negative cases, but all in one test file against one flow; combined into a few integration tests per the test philosophy."
---
# Test the registered-client authorization code flow end to end

## Objective
Cover the new flow with a few integration tests in `tests/faristolapiservertest.cpp` (ctest `faristol.headless-api-server`), and update the non-loopback metadata assertions.

## Skills Required
Qt Test / C++ (`qt-test`) and OAuth protocol semantics (`oauth-security`).

## Acceptance Criteria
- [ ] `nonLoopbackMcpListener`: the exact metadata assertion matches the new non-loopback document (authorization endpoint, `/mcp/oauth/token`, `response_types_supported ["code"]`, S256, `grant_types_supported ["authorization_code","client_credentials"]`, `token_endpoint_auth_methods_supported ["client_secret_basic"]`, iss support). The former 404 assertions for `/mcp/oauth/authorize` and `/mcp/oauth/token` change to the new behaviour; the public client ID on that listener gets 400 `invalid_request` at authorize.
- [ ] Loopback metadata assertions add `client_credentials` and `client_secret_basic` only.
- [ ] New test(s) on a non-loopback listener (`isLoopback` seam false) with a registered client that has a notebook grant and both write flags:
  - happy path: authorize with `scope=library:read` → consent approved → 303 with `code`, `iss`, `state` → token with Basic auth and PKCE → `scope` lists `library:read notes:write notebooks:write` → `/mcp` `tools/list` includes the write tools;
  - `localhost` and a different port in the redirect both work; a non-loopback redirect (e.g. `http://192.0.2.1:1234/cb`), `https` redirect, a redirect with query or userinfo get 400 with no `Location`;
  - wrong secret → 401 `invalid_client` with `WWW-Authenticate: Basic`; unknown client at authorize → 400 `invalid_request`;
  - client A's code redeemed with client B's Basic credentials → `invalid_grant` (or `invalid_client` if IDs differ in the form field);
  - redirect mismatch, missing verifier, wrong verifier, reused code, expired code (advance `credentialTime` / injected clock past 2 minutes) → `invalid_grant`;
  - rotate the secret and, separately, revoke the client between authorize and exchange → `invalid_grant`;
  - rotate after issuing → the token stops working on the next `/mcp` request;
  - denied consent and timed-out consent → redirect with `error=access_denied`;
  - Basic auth for the public client ID → `invalid_client`;
  - `grant_type=client_credentials` at `/mcp/oauth/token` with Basic auth returns a `/mcp`-bound token;
  - rate limit: more than the per-peer limit of authorize or token calls yields 429 `rate_limited` (token) or an error response (authorize).
- [ ] Scope rule: an ungranted requested scope is narrowed, not rejected (e.g. a client with only `notesWrite` requesting `library:read notebooks:write` gets `library:read`). An unknown scope → `invalid_scope`.
- [ ] `desktopMcpLifecycle`: a registered-client authorize on the desktop host exposes the registered consent properties (name, client ID, peer, write flags) and resolves through the new invokable from task 3.
- [ ] Existing `mcpOAuthAuthorization`, `desktopMcpLifecycle` public-client and client_credentials assertions still pass unchanged apart from the metadata additions.
- [ ] Verification: `ctest --preset dev -R 'faristol.headless-api-server' --output-on-failure` exits 0.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- File: `tests/faristolapiservertest.cpp` only (plus test helpers in the same file).
- Use the existing `McpOAuthFixture`, `requestHttps`, `requestMcp`, the `isLoopback` seam and the injected clock (`credentialTime`). Extend `McpOAuthFixture::exchange` with an optional Basic `Authorization` header rather than duplicating it.

## Input Dependencies
Tasks 2 and 3.

## Output Artifacts
Passing `faristol.headless-api-server` suite with coverage for every success criterion 1-5 of the plan.

## Implementation Notes
<details>
<summary>Guidance</summary>

Test philosophy (copied from the generator rules):
- "Write a few tests, mostly integration." Test custom business logic, critical workflows, edge cases and error conditions in core functionality, and integration points.
- Do not test third-party framework behaviour, trivial getters/setters or static configuration.
- Combine related scenarios into a few test functions (e.g. one happy-path + scope test, one negative-cases table, one lifecycle test for rotation/revocation), not one function per case. A data-driven `_data()` table suits the negative cases.

Other notes:
- Per AGENTS / memory: run only the touched ctest suite; the full run is slow.
- Look at the existing `nonLoopbackMcpListener` (around line 1229) for how a registered client and its grant are created and how the consent future is resolved in tests (the `Consent` function in the test configuration).
- Read `.ai/kenkeep/ENTRY.md` → testing branches for any gotchas about the headless API server tests.
- The rate limiter is shared with `/oauth/token` (10 per peer per 60 s); order tests or reset the clock window so earlier tests do not trip it.
</details>
