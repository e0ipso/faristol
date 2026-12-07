---
id: 2
group: "authorization-server"
dependencies: [1]
status: "completed"
created: 2026-12-07
skills:
  - cpp-qt
  - oauth-security
complexity_score: 7
complexity_notes: "One protocol path across FaristolMcpOAuth and the listener wiring. Authorize, code binding and exchange must change together or the flow is inconsistent, so it is not split further. Tests are a separate task."
---
# Serve the authorization code flow for registered clients on every MCP listener

## Objective
Extend `FaristolMcpOAuth` and `FaristolHttpsListener::start` so every listener that serves MCP runs the authorization code flow with PKCE for registered confidential clients (`client_secret_basic`), keeps the built-in public client loopback-only and unchanged, advertises the right discovery metadata, and rate limits authorize and token.

## Skills Required
C++20 / Qt 6 HTTP server (`cpp-qt`) and OAuth 2.0 / PKCE / RFC 8252 (`oauth-security`).

## Acceptance Criteria
- [ ] `FaristolHttpsListener::start` creates `FaristolMcpOAuth` and calls `registerRoutes` on every listener that serves MCP with an OAuth configuration, passing the listener's `FaristolClientCredentials` and whether the listener is loopback (use the `isLoopback` seam).
- [ ] Server metadata on both kinds: `issuer`, `authorization_endpoint` (`/mcp/oauth/authorize`), `token_endpoint` (`/mcp/oauth/token`), `scopes_supported`, `response_types_supported ["code"]`, `grant_types_supported ["authorization_code","client_credentials"]`, `code_challenge_methods_supported ["S256"]`, `authorization_response_iss_parameter_supported true`. `token_endpoint_auth_methods_supported` is `["none","client_secret_basic"]` on loopback and `["client_secret_basic"]` elsewhere.
- [ ] Authorize: the public client ID on a loopback listener runs the current flow unchanged (exact redirect match). Any other `client_id` must be a registered 32-hex ID with a non-empty grant; its `redirect_uri` must be `http`, host `127.0.0.1`, `[::1]` or `localhost`, explicit port > 0, non-empty path, no userinfo, query or fragment. Unknown client or bad redirect → 400 `invalid_request` JSON error, never a redirect. The public client on a non-loopback listener → 400 `invalid_request`.
- [ ] Authorize applies the shared rate limiter per peer (from task 1) before opening a consent; when limited it returns an error response (no consent opened). The single pending consent, `maxApprovals` and `consentGeneration` guards stay.
- [ ] The consent callback receives a request description (client ID, display name, registered flag, stored grant for registered clients, peer address) instead of only `Registration`. Update `FaristolApiHost`'s lambda in `src/FaristolApiHost.cpp` so it still compiles and keeps the public-client behaviour; the registered-client UI is task 3.
- [ ] `Code` binds client ID, exact redirect URI, confidential flag, effective scopes and, for registered clients, the secret version. Codes keep 2-minute lifetime, single use and digest-only storage. For a registered client the code does not hold write flags forced false; the public client still forces them false.
- [ ] Scope rule for registered clients: effective scopes = granted scopes ∩ requested, except an empty request or a request of only `library:read` gets every granted scope. Unknown scopes → `invalid_scope` at authorize. Known but ungranted scopes are removed.
- [ ] Token endpoint `/mcp/oauth/token`:
  - `grant_type=authorization_code` with `Authorization: Basic`: verify through task 1's verifier; a `client_id` form field, if present, must equal the Basic ID; the code must belong to that client and be confidential; the redirect must equal the bound redirect; resource must be `/mcp`; PKCE verifier must match (`CRYPTO_memcmp`); the current registry entry must exist with the same secret version and a grant in the same library, else `invalid_grant`. Token issued by `FaristolClientCredentials` (task 1) with the `/mcp` audience. Response shape unchanged (`access_token`, `token_type`, `expires_in`, `scope`).
  - Without `Authorization`: only the public client on loopback, as today. Basic auth whose code belongs to the public client → `invalid_grant` or `invalid_client`; Basic with the public client ID → `invalid_client`.
  - Wrong secret / unknown client → 401 `invalid_client` with `WWW-Authenticate: Basic realm="Faristol"`.
  - `client_secret` form field stays rejected.
  - `grant_type=client_credentials` is delegated to `FaristolClientCredentials::exchange(request, resource)`.
  - Rate limited with the shared limiter: 429 `rate_limited` with `Retry-After`.
- [ ] Secrets are never stored in codes, logged or echoed.
- [ ] Verification: `cmake --build --preset dev --parallel` succeeds; `ctest --preset dev -R 'faristol.headless-api-server'` passes except the `nonLoopbackMcpListener` exact-metadata / 404 assertions that task 4 updates (record which assertions fail and why). `mcpOAuthAuthorization` and `desktopMcpLifecycle` must pass unchanged apart from the loopback metadata's added values.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Files: `src/FaristolMcpOAuth.h`, `src/FaristolMcpOAuth.cpp`, `src/FaristolServer.cpp` (around the `servesMcp` block, `oauthConfiguration && isLoopback(address)`), `src/FaristolServer.h` if needed, minimal compile fix in `src/FaristolApiHost.cpp`.
- `/oauth/token` and `docs/api/openapi.yaml` stay unchanged.
- The `/mcp` resolver chain already falls back to `credentials->authenticatedClient(headers, resource)`; registered-client tokens must be resolved there, not in `FaristolMcpOAuth::tokens`.
- `FaristolMcpOAuth` must not outlive the credentials object it references; hold it as `QPointer` or reference owned by `FaristolServer` (the existing resolver already uses `QPointer(&credentials)`).

## Input Dependencies
Task 1: `FaristolClientCredentials` registration lookup, Basic verifier, token issue and public rate-limit check.

## Output Artifacts
Working authorization code flow for registered clients on every MCP listener, new metadata, new Consent request description type consumed by task 3 and exercised by task 4.

## Implementation Notes
<details>
<summary>Guidance</summary>

- Read `.ai/kenkeep/ENTRY.md` and descend into any branch about the API server / MCP / OAuth before editing.
- Plan document (authoritative design): `.ai/strikethroo/plans/04--authorization-code-flow-registered-mcp-clients-any-address/plan-04--authorization-code-flow-registered-mcp-clients-any-address.md`, sections "Authorization Server Wiring and Discovery", "Client Resolution and Redirect Validation", "Code Binding and Token Exchange", "Abuse Limits".
- Redirect validation for registered clients: parse with `QUrl(..., QUrl::StrictMode)`; require `scheme()=="http"`, host in {`127.0.0.1`, `::1` (QUrl strips brackets), `localhost`} compared case-insensitively for `localhost`, `port() > 0`, `!path().isEmpty()`, `userInfo().isEmpty()` and no `@` in authority, `!hasQuery()`, `!hasFragment()`. Use the exact encoded string for later equality with the token request's `redirect_uri`.
- The `redirect()` helper already builds `code`/`iss`/`state`. Use the per-request validated redirect URL rather than `configuration.client.redirect` for registered clients, including for `temporarily_unavailable` / `access_denied` / `server_error` redirects issued after validation.
- Consent description, e.g.:
  ```cpp
  struct ConsentRequest { QString clientId; QString name; bool registered = false; std::optional<Grant> grant; QHostAddress peer; };
  using Consent = std::function<QFuture<std::optional<Grant>>(const ConsentRequest &)>;
  ```
  For a registered client, after consent resolves, re-read the registration (task 1 lookup) and use the *current* stored grant and secret version; deny if it changed in a way that drops the grant, or record the authorize-time secret version and let the exchange check catch it. Ignore any grant content returned by the host for registered clients other than "approved" (non-empty optional) — the stored grant is authoritative.
- `valid(Configuration)` keeps validating the public client registration; the constructor needs the credentials reference and the loopback flag.
- `exchange()`: today it rejects any `Authorization` header up front. Branch instead: header present → registered path; absent → public path (only if listener is loopback).
- Effective scope computation lives in one small helper so tests (task 4) can cover it through HTTP.
- The `/mcp/oauth/token` client_credentials branch: delegate the whole request to `credentials.exchange(request, resource)` — it already validates form fields and rate limits; do not double-count the rate limit for that branch.
- Rate limit: count authorize calls and token calls (authorization_code branch) through `credentials.retryAfter(request.remoteAddress())`.
- Run clang-format on changed files before finishing.
</details>
