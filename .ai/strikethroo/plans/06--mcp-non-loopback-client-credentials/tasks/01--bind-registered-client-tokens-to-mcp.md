---
id: 1
group: "token-audience"
dependencies: []
status: "completed"
created: 2026-12-06
skills:
  - qt-cpp
  - oauth2
complexity_score: 4
---
# Bind registered-client tokens to the /mcp resource

## Objective
Let `FaristolClientCredentials` issue a token bound to the `/mcp` resource when a client sends the RFC 8707 `resource` field to `/oauth/token`. Make every token validation state the audience it expects, so plain REST tokens and `/mcp`-bound tokens cannot be swapped.

## Skills Required
Qt 6 C++ (`QHttpServerRequest`, `QUrl`) and OAuth 2.0 (RFC 6749 client credentials, RFC 8707 resource indicators).

## Acceptance Criteria
- [x] `tokenForm` accepts an optional `resource` field next to `grant_type` and `scope`. Every other field still gives `invalid_request`.
- [x] `exchange` takes the listener's canonical `/mcp` URL as an argument (`const QUrl &mcpResource`). With no `resource`, it issues a plain token as today. With `resource` equal to `mcpResource` (strict `QUrl::fromEncoded` compare, the same as `validAudience` in `src/FaristolMcpOAuth.cpp`), it issues a token whose stored audience is `mcpResource`. Any other value, or a `resource` when `mcpResource` is empty, gives HTTP 400 `{"error":"invalid_target"}`.
- [x] The rate limit check stays first in `exchange`, so `/mcp`-bound and plain token requests share the same per-peer and global limits.
- [x] `authenticatedClient(headers, audience)` and `authenticateBearer(headers, audience)` take the expected audience (`QUrl`). An empty audience accepts only tokens with no audience (REST). A non-empty audience accepts only tokens whose stored audience equals it. Mismatch returns no client (which the callers already map to 401).
- [x] All existing REST callers (`src/FaristolApiAccess.cpp:84` and anything else found with `git grep -n 'authenticatedClient\|authenticateBearer' src tests`) pass the empty audience, so REST behaviour is unchanged.
- [x] The build passes and the existing suite passes in the `faristol-ci` image: `cmake --build --preset dev && ctest --preset dev` (see Implementation Notes for the Docker command).

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Files: `src/FaristolClientCredentials.h`, `src/FaristolClientCredentials.cpp` (`tokenForm` ~165-175, `exchange` ~345-403, `authenticatedClient` ~411-433), `src/FaristolApiAccess.cpp` and the `/oauth/token` route in `src/FaristolServer.cpp` (~1243-1247).
- Add `QUrl audience;` to the private `Token` struct.
- The credentials store must not build URLs itself. The caller passes the canonical URL.
- Keep error responses on the existing `tokenError(...)` helper so `Cache-Control: no-store` and the JSON shape stay the same.

## Input Dependencies
None.

## Output Artifacts
- `FaristolClientCredentials::exchange(const QHttpServerRequest &, const QUrl &mcpResource)`.
- `FaristolClientCredentials::authenticatedClient(const QHttpHeaders &, const QUrl &audience)` used by task 2 for the `/mcp` resolver.

## Implementation Notes
<details>

1. In `tokenForm`, change the allow list to `grant_type`, `scope`, `resource`.
2. In `exchange`, after the scope check and before minting the token:
   ```cpp
   QUrl audience;
   if (form->contains("resource")) {
       const auto requested = QUrl::fromEncoded(form->value("resource"), QUrl::StrictMode);
       if (mcpResource.isEmpty() || !requested.isValid() || requested != mcpResource)
           return tokenError(Status::BadRequest, u"invalid_target"_s);
       audience = mcpResource;
   }
   ```
   Put the `invalid_target` check after client authentication so an unauthenticated caller still gets `invalid_client` first (RFC 6749 order). Store `audience` in the `Token`.
3. In `authenticatedClient`, after finding the token, return `{}` when `match->audience != audience`.
4. Update the header declarations and every call site. The `/oauth/token` route in `FaristolHttpsListener::start` must pass the canonical `/mcp` URL. Task 2 owns how that URL is built; in this task, build it once in `start` after `listen` succeeds as `httpsUrl(socket->serverAddress(), socket->serverPort())` with path `/mcp` and capture it by value in the route lambda. Because the route is registered before `listen`, capture a `std::shared_ptr<QUrl>` filled after `listen`, or move the route registration after `listen` — choose the smaller change and keep the error message.
5. Format with the repo's clang-format (generated at configure time).
6. Build and test inside the CI image from the worktree root:
   ```sh
   docker run --rm --cap-drop DAC_OVERRIDE --cap-drop DAC_READ_SEARCH --cap-drop FOWNER \
     -v "$PWD:$PWD" -w "$PWD" faristol-ci bash -c 'cmake --preset dev && cmake --build --preset dev -j"$(nproc)" && ctest --preset dev'
   ```
   The host has no Qt6 HttpServer development files, so host builds fail.
7. Commit with a Conventional Commit message (`feat(api): ...`), no co-author or AI trailers.
</details>
