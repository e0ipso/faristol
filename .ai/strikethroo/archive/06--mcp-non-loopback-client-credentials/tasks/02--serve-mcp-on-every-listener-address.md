---
id: 2
group: "listener-routing"
dependencies: [1]
status: "completed"
created: 2026-12-06
skills:
  - qt-cpp
  - oauth2
complexity_score: 6
complexity_notes: "One component (FaristolHttpsListener plus FaristolMcpOAuth metadata), but security-sensitive route split and enabled-state move. Kept whole because the resolver, routes and metadata change together in start()."
---
# Serve /mcp on every listener address and keep the Approve flow on loopback

## Objective
Change `FaristolHttpsListener::start` so `/mcp`, its protected-resource metadata and its authorization server metadata are served on every address, while `/mcp/oauth/authorize` and `/mcp/oauth/token` stay loopback-only. `/mcp` accepts Approve-flow tokens and `/mcp`-bound registered-client tokens. The loopback decision is replaceable by `FaristolApiServerTest`.

## Skills Required
Qt 6 C++ (`QHttpServer` routing) and OAuth 2.0 / MCP authorization (RFC 8414 metadata, RFC 9728 protected-resource metadata).

## Acceptance Criteria
- [x] MCP routes are registered when the listener was built with an OAuth configuration or a fixture resolver (unchanged condition, minus the loopback check). A listener built with the plain constructor still has no `/mcp` (the `defaultListener` 404 assertion in `mcpStreamableHttp` still holds).
- [x] `/mcp/oauth/authorize` and `/mcp/oauth/token` are registered only when the loopback predicate is true and an OAuth configuration exists. `FaristolMcpOAuth` is created only in that case, so the consent callback can never run for a non-loopback listener.
- [x] `/.well-known/oauth-protected-resource/mcp` and `/.well-known/oauth-authorization-server` are registered on every MCP listener. Loopback server metadata is byte-for-byte the current content. Non-loopback server metadata is exactly: `issuer`, `token_endpoint` = `<origin>/oauth/token`, `grant_types_supported` `["client_credentials"]`, `token_endpoint_auth_methods_supported` `["client_secret_basic"]`, `scopes_supported` `["library:read"]`, and no `authorization_endpoint`, `response_types_supported`, `code_challenge_methods_supported` or `authorization_response_iss_parameter_supported`.
- [x] The 401 challenge on `/mcp` is the same `Bearer ... resource_metadata="<origin>/.well-known/oauth-protected-resource/mcp", scope="library:read"` on every address (also with a fixture resolver).
- [x] The `/mcp` resolver tries the Approve-flow store (if present) or the fixture resolver, then `credentials.authenticatedClient(headers, mcpResource)`.
- [x] One function builds the canonical `/mcp` URL from the bound socket address and port. The metadata, the challenge, the `/oauth/token` `resource` check (task 1) and `mcpUrl()` all use it.
- [x] The MCP enabled state belongs to the listener, not to `FaristolMcpOAuth`. When disabled, `/mcp` and both metadata routes give 404 on every address; REST is unaffected. `setMcpEnabled(false)` and `stop()` still revoke Approve-flow tokens. `mcpUrl()` is non-empty on any running MCP listener while enabled.
- [x] The loopback decision comes from one member (for example `std::function<bool(const QHostAddress &)> isLoopback`, default `&QHostAddress::isLoopback` semantics) that `FaristolApiServerTest` (already a friend) can replace before `start`.
- [x] Build plus `ctest --preset dev` pass in the `faristol-ci` image; `desktopMcpLifecycle` and `mcpOAuthAuthorization` pass without changes to their assertions.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Files: `src/FaristolServer.h` (`FaristolHttpsListener`), `src/FaristolServer.cpp` (`start` ~1381-1440, `stop`, `mcpUrl` ~1471, `setMcpEnabled`), `src/FaristolMcpOAuth.h/.cpp` (metadata, challenge, `registerRoutes`, `enabled`/`setEnabled`).
- `faristolMcpHostStatus(headers, origin)` already checks `Host`/`Origin` for any address; keep it on every MCP route.
- Do not touch REST routes or the consent dialog.

## Input Dependencies
Task 1: `exchange(request, mcpResource)` and `authenticatedClient(headers, audience)`.

## Output Artifacts
- Listener behaviour required by task 3 (tests), task 4 (UI uses `mcpUrl()` on non-loopback) and task 5 (docs).
- The replaceable loopback predicate for task 3.

## Implementation Notes
<details>

1. Make the metadata and challenge builders free functions in `FaristolMcpOAuth.cpp` (exported through the header, for example `static QJsonObject FaristolMcpOAuth::serverMetadata(const QUrl &origin, bool publicFlow)`, `static QJsonObject resourceMetadata(const QUrl &origin)`, `static QByteArray challenge(const QUrl &origin, bool invalidToken)`, `static QUrl resourceUrl(const QUrl &origin)`), so the listener can serve them without a `FaristolMcpOAuth` instance. Keep the loopback metadata content identical.
2. Split `registerRoutes` so it registers only `authorize` and `token` (the public flow). The listener registers the two metadata routes itself with a shared enabled flag.
3. Replace `FaristolMcpOAuth::acceptingRequests` with a check that the listener passes in, or keep it on `FaristolMcpOAuth` but also keep an enabled flag on the listener that every MCP route reads. Simplest: hold `std::shared_ptr<bool> mcpActive` (or a small struct) on the listener, captured by the routes; `setMcpEnabled` sets it and calls `mcpOAuth->setEnabled(enabled)` (which revokes). `FaristolMcpOAuth::authorize/exchange` keep their own `enabled()` check.
4. The `/oauth/token` route must receive the canonical `/mcp` URL computed after `listen` (it is `{}` for a listener without MCP, which makes any `resource` give `invalid_target`).
5. Origin is `httpsUrl(socket->serverAddress(), socket->serverPort())`. Check IPv6 brackets: `httpsUrl` already handles them for loopback; reuse it.
6. In the `/mcp` lambda, build the challenge with the free function from the listener origin, so the fixture path also advertises the metadata URL. Check that `mcpStreamableHttp` still passes; if it asserts the bare `Bearer` challenge, update only that assertion and say so in the commit body.
7. Build/test in Docker exactly as task 1 describes. Commit as `feat(api): ...` without trailers.
</details>
