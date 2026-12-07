---
id: 1
group: "authorization-server"
dependencies: []
status: "completed"
created: 2026-12-07
skills:
  - cpp-qt
  - oauth-security
complexity_score: 4
---
# Expose registered-client lookup, secret verification and token issue in FaristolClientCredentials

## Objective
Give `FaristolMcpOAuth` narrow, reusable entry points into `FaristolClientCredentials` so the authorization code flow can look up a registered client, verify its `client_secret_basic` credentials, issue a normal registered-client token, and reuse the existing rate limiter, without copying any secret-handling code.

## Skills Required
C++20 / Qt 6 (`cpp-qt`) and OAuth credential handling (`oauth-security`).

## Acceptance Criteria
- [x] A read-only lookup returns, for a 32-hex client ID, the registration name, its grant (`std::optional<Grant>`) and its secret version (salt). It never returns the verifier. Unknown or malformed IDs and registry read failures return `std::nullopt`.
- [x] A Basic-auth verifier parses `Authorization: Basic` with the existing `FaristolOAuth::credential` / `decodeFormValue` helpers, checks ID and secret lengths, and compares the HMAC verifier with `CRYPTO_memcmp`, exactly like `exchange()` does today. It returns the client ID and secret version on success, and distinguishes "no Basic header", "invalid client" and "registry unavailable".
- [x] A token-issue method takes an already-verified client ID, secret version, grant, the effective `notesWrite` / `notebooksWrite` flags and an audience, stores a `Token` in the existing `tokens` table and returns the access token string plus the scope string (`library:read` plus granted write scopes). Tokens issued this way are resolved by `authenticatedClient` and removed by `clearClientTokens` (rotate, revoke, grant library change).
- [x] The rate limiter is callable from outside the class (for example a public `int retryAfter(const QHostAddress &peer)` that uses `now()`), so `/mcp/oauth/authorize` and `/mcp/oauth/token` can share it.
- [x] `FaristolClientCredentials::exchange` is refactored to use the new verifier and issue helpers. Its behaviour, responses and the `/oauth/token` contract do not change.
- [x] Verification: `cmake --build --preset dev --parallel` succeeds and `ctest --preset dev -R 'faristol.headless-api-server'` passes (exit code 0). The existing client_credentials tests (`scopedCredentialLifecycle`, `grantsStayWithSelectedLibrary`, `nonLoopbackMcpListener` client_credentials parts) are unchanged.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Files: `src/FaristolClientCredentials.h`, `src/FaristolClientCredentials.cpp`.
- Never log, store or return the secret. Keep comparisons constant-time.
- Keep the class used on the server thread only, as today.

## Input Dependencies
None.

## Output Artifacts
New public methods on `FaristolClientCredentials` consumed by task 2: registration lookup, Basic verification, token issue, rate-limit check.

## Implementation Notes
<details>
<summary>Guidance</summary>

- Suggested public API (names may differ, keep them small):
  ```cpp
  struct Registration { QString id; QString name; std::optional<Grant> grant; QString secretVersion; };
  std::optional<Registration> registration(const QString &id) const;
  enum class BasicResult { Missing, Invalid, Unavailable, Ok };
  BasicResult verifyBasic(const QHttpHeaders &headers, Registration &out) const; // or std::expected-like struct
  struct Issued { QByteArray token; QString scope; };
  std::optional<Issued> issueToken(const Registration &client, bool notesWrite, bool notebooksWrite, const QUrl &audience);
  int retryAfter(const QHostAddress &peer); // wraps the existing private overload with now()
  ```
- `verifyBasic` must treat "no Authorization header" separately so the MCP token endpoint can still accept the public-client exchange with no header.
- Look at `exchange()` for the exact Basic parsing (`credential(headers, "Basic ", 512)`, `fromBase64Encoding(..., AbortOnBase64DecodingErrors)`, split on the first `:`, `decodeFormValue` on both halves, length checks `clientIdBytes * 2` and `secretBytes * 2`).
- `issueToken` must prune expired tokens, generate `randomHex(secretBytes)`, reject digest collisions, and store `{clientId, secretVersion, now()+tokenLifetime, grant->library, notes, notebooks, audience}`. Require a grant: return `std::nullopt` without one.
- The scope string matches the existing format: `library:read`, then ` notes:write`, then ` notebooks:write` when set.
- Keep `exchange()` output byte-for-byte compatible (status codes, `WWW-Authenticate: Basic realm="Faristol"` on 401, `Retry-After`, `X-Request-ID`).
- Run clang-format on changed files: `cmake --build --preset dev --target clang-format` (check the target name in `CMakeLists.txt`).
</details>
