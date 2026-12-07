---
id: 4
summary: "Serve the OAuth authorization code flow with PKCE for registered confidential MCP clients on every listen address, approved in the desktop window and authenticated with client_secret_basic, so standard MCP clients get tokens with the registration's grant and write scopes"
created: 2026-12-07
---

# Plan: Authorization Code Flow for Registered MCP Clients on Any Address

## Original Work Order

> Work order for GitHub issue #30 "Support OAuth authorization code flow for registered MCP clients on any address" (https://github.com/e0ipso/faristol/issues/30).
>
> Objective: Standard desktop MCP clients (Claude Code) that support only the OAuth authorization code flow can sign in to Faristol's MCP server on a non-loopback listener (e.g. a Tailscale address) as a registered confidential client, after approval in the Faristol desktop window, and receive a token with the registration's notebook grant and scopes, so the MCP write tools are available.
>
> Scope IN:
> - Authorization code + PKCE (S256) for registered confidential clients (FaristolClientCredentials registry, 32-hex client IDs) on every listen address, alongside client_credentials. The built-in public client `faristol-local-client` stays loopback-only and read-only, unchanged.
> - Metadata (/.well-known/oauth-authorization-server): non-loopback advertises authorization_endpoint, response_types_supported ["code"], code_challenge_methods_supported ["S256"], grant_types_supported ["authorization_code","client_credentials"], token_endpoint_auth_methods_supported ["client_secret_basic"]. Loopback adds client_secret_basic beside "none".
> - Authorize endpoint: look up client_id in the registry; validate redirect_uri as a loopback callback (http, host 127.0.0.1 / [::1] and also `localhost`, any port per RFC 8252 §7.3, path required, no userinfo/query/fragment); bind code to client_id, redirect_uri, PKCE challenge, scope, and the registration secret version; require approval in the desktop window via a registered-client consent dialog variant that shows the registration name, client ID, stored grant (notebook, write flags) and requesting peer address with Approve/Deny. Keep the single pending consent and the 90 s timeout. Add rate limiting on authorize and token.
> - Token endpoint: one token endpoint per metadata document. Decision (planner may revise with justification): extend `/mcp/oauth/token` to accept client_secret_basic for registered clients, delegating secret verification to FaristolClientCredentials (HMAC verifier + CRYPTO_memcmp), while still accepting public-client exchanges with no Authorization header. Require the Basic identity to equal the code's client_id; reject redeeming client A's code as client B, wrong secret, redirect mismatch, and codes invalidated by rotation/revocation/grant change between authorize and exchange.
> - Token issuance via FaristolClientCredentials::Token (bound to clientId, salt version, library, scopes, /mcp audience) so rotation, revocation and grant changes apply immediately.
> - Scope policy decision (from the issue text): an empty scope or a request for library:read issues library:read plus notes:write / notebooks:write when the registration grants them; requested scopes the registration does not grant are narrowed rather than rejected. Document this difference from the client_credentials rule.
> - Listener wiring in FaristolServer (currently FaristolMcpOAuth and its routes exist only on loopback; publicFlow decision at FaristolServer.cpp ~1551-1564).
> - Tests in tests/faristolapiservertest.cpp (ctest faristol.headless-api-server): update nonLoopbackMcpListener exact metadata and 404 assertions; new registered-client auth-code tests (happy path with write tools, wrong secret, cross-client code, redirect mismatch, localhost/any-port redirect, rotation/revocation between authorize and exchange, code reuse/expiry); desktopMcpLifecycle consent path for registered clients; QML test updates (tests/tst_configure.qml MCP copy).
> - Docs and copy: docs/api/README.md, docs/api/connect-mcp.md, docs/api/connection-setup.md, docs/api/openapi.yaml if endpoints change, root README.md MCP section, src/ApiServerPage.qml access text ("Approval prompts work only on a loopback address.") and its test. Document the self-signed TLS trust requirement for the browser and the MCP client.
>
> Scope OUT: storing redirect URIs per registration; dynamic client registration; refresh tokens; client_secret_post; the MCP revision gate (-32020 legacy initialize rejection in src/FaristolMcpTransport.cpp) — record as a known follow-up needing a separate issue.
>
> Security constraints: code interception is mitigated because a code is useless without the client secret and PKCE verifier; anyone with the secret can already use client_credentials, so no new access is granted. Mitigate consent spam/slot DoS (rate limit), open redirect (loopback-only redirects), and confused deputy (show peer address and client name in the dialog). Never store or log the secret.
>
> Success criteria: Non-loopback metadata advertises the auth code flow; a registered client completes authorize (desktop approval) → token exchange with Basic auth + PKCE on a non-loopback listener and gets a token whose scopes match the registration grant, exposing the MCP write tools; all negative cases above fail with correct OAuth errors; existing loopback Approve flow and client_credentials behavior unchanged; `ctest --preset dev -R faristol.headless-api-server` and the touched QML tests pass; clang-format and qmllint clean; docs updated.
>
> Note: run non-interactively; do not ask clarification questions — record assumptions in the plan.

## Plan Clarifications

The work order was produced without an interactive session. The answers below are assumptions taken from the issue text and the research. The issue owner has not confirmed them. Review them before task generation.

| Question | Assumed answer | Source |
| --- | --- | --- |
| Which scopes does an authorization code token carry? | `library:read`, plus `notes:write` and `notebooks:write` when the registration grants them. An empty scope or a request for `library:read` only gets every granted scope. Requested scopes that the registration does not grant are removed, not rejected. | Issue: "Issue tokens with the registration's notebook grant and scopes (library:read, plus notes:write and notebooks:write when granted)". MCP clients copy the challenge scope `library:read`, so the client_credentials rule would give read-only tokens. |
| Which redirect URIs are allowed? | Loopback callbacks only: `http`, host `127.0.0.1`, `[::1]` or `localhost`, any port, a path, no userinfo, query or fragment. No redirect URIs are stored per registration. | Issue offers "restrict them to loopback callbacks (http://127.0.0.1:port/...) as RFC 8252 describes". RFC 8252 §7.3 requires any port. |
| Which token endpoint handles the code exchange? | `/mcp/oauth/token`, extended to accept `client_secret_basic` for registered clients and no client authentication for the built-in public client. `/oauth/token` stays client_credentials only, so `openapi.yaml` does not change. | Design choice. It keeps the REST token endpoint and its contract unchanged and keeps all authorization code logic in `FaristolMcpOAuth`. |
| Is backwards compatibility required? | Yes, for the loopback Approve flow and for client_credentials. Both keep their current behaviour. The metadata changes only add fields and values. | Work order success criteria. |
| Is the MCP revision gate (`-32020`) in scope? | No. It is a separate follow-up. | Work order Scope OUT. |

## Executive Summary

Faristol serves the OAuth authorization code flow only on a loopback listener, and only for one built-in public client. On any other address the discovery document advertises client_credentials alone. Desktop MCP clients such as Claude Code support only the authorization code flow, so they cannot sign in to a LAN or tailnet listener, even with a registered client ID and secret.

This plan adds the authorization code flow with PKCE (S256) for registered confidential clients on every listen address. The client is identified by its registry `client_id`. The owner approves each request in the Faristol desktop window. The token request must authenticate with the client secret through `client_secret_basic` and present the PKCE verifier. The token is a normal registered-client token, so it carries the registration's notebook grant and write scopes and is revoked by rotation, revocation and grant changes like a client_credentials token.

A code taken in transit cannot be redeemed without both the client secret and the PKCE verifier. Anyone with the secret can already get a token through client_credentials without approval, so the new flow gives no new access. It only makes the existing registration usable from standard clients. The built-in public client stays loopback-only and read-only.

## Context

### Current State vs Target State

| Current State | Target State | Why? |
| --- | --- | --- |
| A non-loopback listener advertises only `client_credentials` at `/oauth/token`, with no `authorization_endpoint`. | Every listener that serves MCP advertises `authorization_endpoint`, `response_types_supported ["code"]`, `code_challenge_methods_supported ["S256"]` and `grant_types_supported ["authorization_code","client_credentials"]`. | Standard MCP clients need the authorization code flow to start sign-in. |
| `FaristolMcpOAuth` and its routes exist only on loopback (`src/FaristolServer.cpp`, the `oauthConfiguration && isLoopback(address)` branch). | `FaristolMcpOAuth` exists on every listener that serves MCP. The built-in public client is accepted only on loopback. | Registered clients must be able to sign in on any address. |
| `authorize()` accepts only the one configured `Registration` and its exact redirect. | `authorize()` also accepts a registered client from the `FaristolClientCredentials` registry, with any loopback callback redirect. | Registered clients choose their own callback port. |
| A `Code` binds only the approval and the PKCE challenge. | A `Code` also binds the client ID, the redirect URI, the confidential flag and the registration's secret version. | The exchange must prove that the same client redeems the code with the same redirect, and rotation must invalidate it. |
| `/mcp/oauth/token` rejects any `Authorization` header and issues `library:read` tokens from its own token table. | `/mcp/oauth/token` accepts `client_secret_basic` for registered clients and issues a `FaristolClientCredentials` token with the registration's scopes and the `/mcp` audience. | Write tools need the granted scopes, and rotation and revocation must apply to these tokens. |
| The consent dialog asks the owner to pick a notebook for a read-only grant. | A second dialog mode shows the registered client's name, ID, stored grant and the requesting peer address, with Approve and Deny. | The grant comes from the registration, and the owner must see who is asking. |
| `/mcp/oauth/authorize` and `/mcp/oauth/token` have no rate limit. | Both are rate limited per peer and in total. | Remote peers can reach them and could flood the consent slot. |
| Docs and the API Server page say approval prompts work only on loopback. | Docs and UI copy describe the new flow, its scope rule and the TLS trust needed for the browser and the client. | Users need correct setup instructions. |

### Background

- The Approve flow stays on loopback because its 303 redirect returns the code to whoever sent the request, and the public client has no secret. For a confidential client, the code is useless without the secret, which removes that reason.
- Plan 03 (`.ai/strikethroo/archive/03--expose-registered-client-write-grants-mcp`) made `scopes_supported` list every scope while the `WWW-Authenticate` challenge asks only for `library:read`. That is why MCP clients usually request `library:read` only, and why this plan widens rather than rejects.
- `FaristolClientCredentials` already holds the registry (`{name, salt, verifier, grant}` per 32-hex ID), verifies the secret with a salted HMAC and `CRYPTO_memcmp`, rate limits `/oauth/token`, and re-reads the registry on every authenticated request. This plan reuses that code instead of copying it.
- `FaristolServer.h` has an `isLoopback` test seam, and `FaristolApiServerTest` is a friend class. Tests use it to simulate a non-loopback listener on a loopback socket.
- After sign-in, Claude Code may still fail at the MCP revision gate (`-32020` for a legacy `initialize`). That is out of scope here and needs its own issue.

## Architectural Approach

```mermaid
sequenceDiagram
    participant C as MCP client
    participant B as Browser
    participant A as FaristolMcpOAuth
    participant R as FaristolClientCredentials
    participant H as FaristolApiHost / Main.qml
    C->>A: GET /.well-known/oauth-authorization-server
    A-->>C: authorization_endpoint, token_endpoint, S256, client_secret_basic
    C->>B: open /mcp/oauth/authorize?client_id&redirect_uri&code_challenge...
    B->>A: GET authorize
    A->>R: look up client_id (name, grant, secret version)
    A->>H: request consent (name, id, grant, peer)
    H-->>A: Approve / Deny / timeout
    A-->>B: 303 to loopback redirect_uri with code, iss, state
    B->>C: callback with code
    C->>A: POST /mcp/oauth/token (Basic id:secret, code, verifier, redirect_uri)
    A->>R: verify secret, check secret version and grant, issue token
    R-->>C: access_token with granted scopes, /mcp audience
    C->>A: /mcp with Bearer token, resolved by R
```

### Authorization Server Wiring and Discovery

**Objective**: Serve the authorization code endpoints on every listener that serves MCP and advertise them correctly.

`FaristolHttpsListener::start` builds `FaristolMcpOAuth` for every listener that serves MCP, not only loopback ones. The object receives a reference to the listener's `FaristolClientCredentials` and a flag that says whether the listener is loopback. The built-in public client is served only when the flag is true. `registerRoutes` is called on every MCP listener.

`serverMetadata` produces one document per listener:

- Both kinds: `issuer`, `authorization_endpoint` (`/mcp/oauth/authorize`), `token_endpoint` (`/mcp/oauth/token`), `scopes_supported`, `response_types_supported ["code"]`, `code_challenge_methods_supported ["S256"]`, `authorization_response_iss_parameter_supported true`, and `grant_types_supported ["authorization_code","client_credentials"]`.
- Loopback: `token_endpoint_auth_methods_supported ["none","client_secret_basic"]`.
- Non-loopback: `token_endpoint_auth_methods_supported ["client_secret_basic"]`.

`/mcp/oauth/token` therefore also accepts `grant_type=client_credentials` by delegating to `FaristolClientCredentials::exchange` with the `/mcp` resource, so the advertised token endpoint supports every advertised grant. `/oauth/token` is unchanged. The resource metadata and the `WWW-Authenticate` challenge do not change.

### Client Resolution and Redirect Validation

**Objective**: Identify the requesting client and accept only safe redirect URIs.

At `/mcp/oauth/authorize`:

- If `client_id` equals the built-in public client ID and the listener is loopback, the current flow runs unchanged, including the exact redirect match.
- Otherwise `client_id` must be a 32-hex ID present in the registry with a non-empty grant. `FaristolClientCredentials` gets a small read-only lookup that returns the registration's name, grant and secret version and never the verifier.
- A registered client's `redirect_uri` must be `http`, with host `127.0.0.1`, `[::1]` or `localhost`, an explicit port, a non-empty path, and no userinfo, query or fragment. Any port is accepted.
- An unknown client or a bad redirect is answered with an error page (400 `invalid_request`), never with a redirect, so the endpoint cannot be an open redirector.
- The other parameter checks (`response_type=code`, S256, a 43-character challenge, `state`, `resource` equal to `/mcp`, known scopes) are the same for both client kinds.

### Code Binding and Token Exchange

**Objective**: Make sure only the approved client, with its secret and verifier, can redeem a code, and issue a token that carries the registration's grant.

`Code` gains the client ID, the exact redirect URI, the confidential flag, the requested scope set and, for registered clients, the registration's secret version (salt). Codes keep the current 2-minute lifetime, single use, digest-only storage and the `maxApprovals` cap.

At `/mcp/oauth/token` with `grant_type=authorization_code`:

- With an `Authorization: Basic` header: parse it with the existing helpers and verify the secret through `FaristolClientCredentials`. A `client_id` form field, when present, must equal the Basic identity. The code must belong to that client and be marked confidential. Basic auth for the public client is rejected.
- Without an `Authorization` header: only the built-in public client on loopback is accepted, exactly as today.
- `client_secret` in the form stays rejected (no `client_secret_post`).
- `redirect_uri` must equal the redirect bound to the code. `resource` must be `/mcp`. The PKCE verifier must match the challenge (`CRYPTO_memcmp`).
- For a registered client, the current registry entry must still exist, have the same secret version, and still have a grant. Otherwise the result is `invalid_grant`. This covers rotation and revocation between authorize and exchange.
- Wrong secret or unknown client: `invalid_client` with 401 and a `WWW-Authenticate: Basic` header, matching the existing client_credentials behaviour.

The token for a registered client is issued by `FaristolClientCredentials` as a normal `Token` bound to the client ID, the secret version, the library, the effective scopes and the `/mcp` audience. It is resolved and invalidated through the existing `authenticatedClient` and `clearClientTokens` paths. `FaristolClientCredentials` gets one method that issues such a token for an already-verified client and an approved scope set. The response has the same shape as today and reports the issued scopes.

**Scope rule**: the effective scopes are the registration's granted scopes intersected with the requested scopes, widened as follows. An empty request, or a request for only `library:read`, gets every granted scope. Unknown scopes are still rejected at authorize with `invalid_scope`. Known but ungranted scopes are removed. The client_credentials rule at `/oauth/token` does not change.

### Desktop Consent for Registered Clients

**Objective**: Let the owner see who is asking and approve or deny with the registration's stored grant.

`FaristolMcpOAuth::Consent` receives a request description instead of only a `Registration`. It carries the client ID, the display name, whether the client is registered, the stored grant for a registered client, and the requesting peer address. `FaristolApiHost::requestMcpConsent` exposes this to QML through properties (for example the client name, the client ID, the notebook name for the stored grant, the write flags, and the peer address).

For a registered client, `FaristolApiHost` gets an invokable that approves or denies without a notebook choice. Approving returns the stored grant from the registry at that moment. The single pending consent, the 90-second timeout, the "no library selected" refusal and the `consentGeneration` invalidation do not change.

`Main.qml` reuses `mcpConsentDialog` with a second mode, or a sibling dialog, that shows the name, the client ID, the notebook scope, the granted write access and the peer address, with Approve and Deny buttons. It uses the existing theme-bound components. The public-client mode does not change. Follow `.ai/kenkeep/ENTRY.md` (`qml-ui`, `qml-testing`) for dialog conventions.

### Abuse Limits

**Objective**: Keep remote peers from flooding consent prompts or guessing secrets.

Apply a per-peer and total rate limit, like `FaristolClientCredentials`'s limiter, to `/mcp/oauth/authorize` and `/mcp/oauth/token`, and reuse that limiter rather than writing a new one. When the limit is reached, authorize answers with an error page or a `temporarily_unavailable` redirect (only after the redirect is validated), and token answers with 429 `rate_limited` and a retry hint, like the existing client_credentials response. Secrets are never stored in codes, logged or echoed in errors.

### UI Copy and Documentation

**Objective**: Tell users how to connect a standard MCP client to a non-loopback listener.

- `src/ApiServerPage.qml`: replace "Approval prompts work only on a loopback address." with copy saying that registered clients can sign in with approval in this window on any address. Update `tests/tst_configure.qml` to match.
- `docs/api/README.md`: change the token overview, the "Approve flow on loopback" and "Registered clients on any address" sections, the discovery field list, the token endpoint and the error table.
- `docs/api/connect-mcp.md`: replace the statement that many desktop MCP clients cannot connect with steps for adding a registered client (client ID and secret) to an authorization code client, including the scope rule and the approval prompt.
- `docs/api/connection-setup.md` and the root `README.md`: correct "cannot use the Approve flow" for registered clients.
- Document that the browser that opens the authorize URL and the MCP client both need to trust the exported self-signed certificate.
- Record the `-32020` revision gate as a known limitation and refer to a follow-up issue.
- `docs/api/openapi.yaml` does not change, because `/oauth/token` keeps its contract.

## Risk Considerations and Mitigation Strategies

<details>
<summary>Technical Risks</summary>

- **One token endpoint per metadata document**: the advertised `token_endpoint` must accept every advertised grant and auth method.
    - **Mitigation**: `/mcp/oauth/token` handles `authorization_code` for both client kinds and delegates `client_credentials` to `FaristolClientCredentials::exchange`. Tests assert each advertised combination.
- **Two token stores**: registered-client tokens from the new flow must not live in `FaristolMcpOAuth::tokens`, or rotation and revocation would not reach them.
    - **Mitigation**: issue them through `FaristolClientCredentials` and resolve them through its `authenticatedClient`, which the `/mcp` resolver chain already calls.
- **`localhost` resolution**: the callback host is resolved by the client machine, not by Faristol.
    - **Mitigation**: accept the `localhost` name only as a redirect target string. Faristol never connects to it, and the redirect goes to the user's own browser.
- **Lifetime across QObject boundaries**: the consent future completes later and the listener may stop first.
    - **Mitigation**: keep the existing `context` and `consentGeneration` guards and re-read the registry after consent.

</details>

<details>
<summary>Security Risks</summary>

- **Code interception on a non-loopback listener**: the 303 goes to whoever sent the authorize request.
    - **Mitigation**: registered-client codes need the client secret (Basic) and the PKCE verifier, and are bound to the client ID, the redirect URI and the secret version. A holder of the secret could already use client_credentials.
- **Confused deputy or unsolicited approval**: the owner approves a request someone else started.
    - **Mitigation**: the dialog shows the client name, the client ID and the requesting peer address. Even after approval, the code is useless without the secret.
- **Consent slot denial of service**: a remote peer keeps the single consent slot busy.
    - **Mitigation**: rate limit authorize per peer and in total, and reject unknown clients before a consent is opened.
- **Open redirect**: an attacker-supplied redirect URI.
    - **Mitigation**: loopback callbacks only, validated before any redirect. Invalid requests get an error page.
- **Scope escalation**: a token with more scopes than the registration grants.
    - **Mitigation**: effective scopes are always a subset of the stored grant. Write flags are intersected again on each request by `authenticatedClient`.
- **Public client escalation**: the built-in public client gaining write scopes or a non-loopback route.
    - **Mitigation**: it stays loopback-only and its grant write flags stay forced to false. Tests assert both.

</details>

<details>
<summary>Implementation Risks</summary>

- **Regressions in the existing flows**: changes to `FaristolMcpOAuth` could alter the loopback Approve flow or client_credentials.
    - **Mitigation**: keep `mcpOAuthAuthorization`, `desktopMcpLifecycle` and the client_credentials tests passing unchanged, except where the metadata assertions must add the new values.
- **Headless or unattended host**: approval needs a person at the Faristol window within 90 seconds.
    - **Mitigation**: document it. client_credentials remains available for unattended clients.
- **Unverified client behaviour**: whether Claude Code sends `resource`, which callback host it uses, and whether it speaks MCP `2026-07-28` cannot be checked from this repository.
    - **Mitigation**: the server accepts every RFC 8252 loopback host form. Record the end-to-end check as a manual validation step and the revision gate as a follow-up.

</details>

## Success Criteria

### Primary Success Criteria

1. On a non-loopback listener (`isLoopback` seam false), `/.well-known/oauth-authorization-server` returns exactly the documented fields, including `authorization_endpoint`, `response_types_supported ["code"]`, `code_challenge_methods_supported ["S256"]`, `grant_types_supported ["authorization_code","client_credentials"]` and `token_endpoint_auth_methods_supported ["client_secret_basic"]`.
2. A registered client with write grants completes authorize, desktop approval and exchange (Basic auth and PKCE) on a non-loopback listener. The token reports the granted scopes, and `tools/list` on `/mcp` includes the write tools that the grant allows.
3. These cases fail with the stated OAuth errors and no token: wrong secret, unknown client, client A's code redeemed as client B, redirect mismatch, non-loopback redirect, reused code, expired code, missing verifier or wrong verifier, secret rotated or client revoked between authorize and exchange, denied or timed-out consent, Basic auth for the public client, and the public client on a non-loopback listener.
4. Rotating or revoking a client invalidates tokens issued through the new flow on the next request.
5. The existing loopback Approve flow and the `/oauth/token` client_credentials behaviour pass their existing tests, with only the additive metadata assertions changed.
6. `ctest --preset dev -R faristol.headless-api-server` and the touched QML tests pass, and the clang-format and qmllint checks are clean.
7. The docs and the API Server page copy describe the new flow, the scope rule, the TLS trust requirement and the known revision-gate limitation.

## Self Validation

After all tasks are complete, run these steps and record the output:

1. Build and run the affected suites: `cmake --preset dev && cmake --build --preset dev --parallel`, then `ctest --preset dev -R 'faristol.headless-api-server'` and the ctest entry that runs `tests/tst_configure.qml`. Run only the suites this change touches.
2. Run `cmake --build --preset dev --target clang-format` and confirm `git diff --exit-code` shows no format changes. Run the project's qmllint target or `packaging/ci/check.sh`'s qmllint step on the changed QML files.
3. Start Faristol with the API listener on a non-loopback local address (for example the machine's Tailscale or LAN IP) and MCP enabled. Register a client with a notebook grant and both write flags. Use `curl --cacert <exported cert>` to:
    - fetch `https://<addr>:<port>/.well-known/oauth-authorization-server` and confirm the fields in success criterion 1;
    - request `/mcp/oauth/authorize` with the client ID, a `http://127.0.0.1:<random port>/callback` redirect, an S256 challenge, `state`, `resource=https://<addr>:<port>/mcp` and `scope=library:read`, without following redirects;
    - approve the prompt in the Faristol window (over VNC on this host), and confirm the 303 `Location` holds `code`, `iss` and `state`;
    - POST to `/mcp/oauth/token` with `-u <id>:<secret>`, the code, the verifier, the redirect and the resource, and confirm the JSON `scope` lists the granted write scopes;
    - call `/mcp` `tools/list` with the bearer token and the `2026-07-28` revision header, and confirm the write tools are present.
4. Repeat the token request with a wrong secret and with the same code a second time, and confirm `invalid_client` and `invalid_grant`.
5. Take a screenshot of the registered-client consent dialog in the headless session and confirm it shows the client name, client ID, notebook scope, write access and peer address.
6. If Claude Code is available on another machine, add the `/mcp` URL with the client ID and secret, trust the certificate through `NODE_EXTRA_CA_CERTS`, and run `/mcp`. Record whether sign-in succeeds and whether the session then fails at the revision gate. A revision-gate failure does not fail this plan; record it for the follow-up issue.

## Documentation

This plan updates documentation:

- `docs/api/README.md`, `docs/api/connect-mcp.md`, `docs/api/connection-setup.md` and the root `README.md`, as described in "UI Copy and Documentation".
- `src/ApiServerPage.qml` copy and its assertion in `tests/tst_configure.qml`.
- `docs/api/openapi.yaml` does not change, because `/oauth/token` keeps its contract.
- `AGENTS.md` does not need an update. The build, test and commit conventions do not change. If the work produces a durable gotcha (for example the one-token-endpoint rule or the scope widening), capture it as a kenkeep node.

## Resource Requirements

### Development Skills

- C++20 and Qt 6 (QHttpServer, QFuture and QPromise, QObject lifetime), and QML with Kirigami for the consent dialog.
- OAuth 2.0 (RFC 6749), PKCE (RFC 7636), OAuth for native apps (RFC 8252), authorization server metadata (RFC 8414), and the MCP authorization specification.

### Technical Infrastructure

- CMake dev preset, ctest, clang-format, qmllint.
- The existing `isLoopback` test seam and `McpOAuthFixture` helpers in `tests/faristolapiservertest.cpp`.
- The headless sway session and VNC for the manual consent screenshot.

## Integration Strategy

All authorization code logic stays in `FaristolMcpOAuth`. Secret verification, registry lookup and registered-client token issuance stay in `FaristolClientCredentials`, which gets narrow read-only lookup and token-issue methods. The `/mcp` resolver chain does not change: public-client tokens resolve through `FaristolMcpOAuth`, and registered-client tokens resolve through `FaristolClientCredentials`.

## Notes

- Follow-up, out of scope: Faristol rejects a legacy MCP `initialize` with `-32020` (`src/FaristolMcpTransport.cpp`). If current Claude Code does not speak revision `2026-07-28`, sign-in will succeed but the session will still fail. File a separate issue for it.
- Commits follow Conventional Commits with no co-author trailers and no AI attribution, as `AGENTS.md` and `commitlint.config.js` require.

## Task Dependencies

```mermaid
graph TD
    001[Task 001: Client credentials registered-client API] --> 002[Task 002: Authorization code flow for registered clients]
    002 --> 003[Task 003: Desktop registered-client consent]
    002 --> 004[Task 004: Registered-client flow tests]
    003 --> 004
    002 --> 005[Task 005: Docs and API Server copy]
```

## Execution Blueprint

**Validation Gates:**
- Reference: `/config/hooks/POST_PHASE.md`

### ✅ Phase 1: Credential Primitives
**Parallel Tasks:**
- ✔️ Task 001: Expose registered-client lookup, secret verification and token issue in FaristolClientCredentials

### ✅ Phase 2: Authorization Server
**Parallel Tasks:**
- ✔️ Task 002: Serve the authorization code flow for registered clients on every MCP listener (depends on: 001)

### ✅ Phase 3: Consent UI and Documentation
**Parallel Tasks:**
- ✔️ Task 003: Show a registered-client consent prompt in the desktop window (depends on: 002)
- ✔️ Task 005: Update API docs and API Server page copy (depends on: 002)

### ✅ Phase 4: Verification
**Parallel Tasks:**
- ✔️ Task 004: Test the registered-client authorization code flow end to end (depends on: 002, 003)

### Post-phase Actions

### Execution Summary
- Total Phases: 4
- Total Tasks: 5

## Execution Summary

**Status**: ✅ Completed Successfully
**Completed Date**: 2026-12-07

### Results
Registered clients can now sign in with the OAuth authorization code flow and PKCE on every listener that serves MCP. They authenticate at `/mcp/oauth/token` with `client_secret_basic`, after approval in a new registered-client mode of the desktop consent dialog. Tokens come from `FaristolClientCredentials`, so they carry the registration's grant and write scopes and follow rotation, revocation and grant changes. Discovery metadata advertises the flow on loopback and non-loopback listeners. Registered-client authorize and token requests share the client_credentials rate limiter. The built-in public client stays loopback-only and read-only. The API docs and the API Server page copy describe the flow.

Commits: `5b4380a` (credential primitives), `5aa5ea5` (authorization code flow), `a61f583` (consent dialog), `8f2234b` (docs and copy), `c9a5a4e` (tests and docs correction).

Self Validation:
1. Build and touched suites, in the `faristol-ci` image because the host has no Qt6HttpServer: `cmake --build --preset dev` exit 0; `ctest --preset dev -R "faristol.(headless-api-server|configure|first-run)$"` 3/3 passed; `faristol.headless-api-server` reports 17 passed, 0 failed after the final change.
2. `clang-format --dry-run --Werror src/*.cpp src/*.h tests/*.cpp` exit 0; `all_qmllint` exit 0; `qmllint tests/*.qml` exit 0. The warnings it prints come from the untouched `tst_markdown_editor.qml`.
3. and 4. Not run against a live app. The host cannot run the containerised build on a real non-loopback address: rootless Docker does not bind the host's Tailscale address, and the host has no Qt6HttpServer for a native build. The equivalent paths run in the integration tests over real HTTPS: `registeredMcpAuthorizationCode` (non-loopback seam: metadata, authorize → consent → 303 with `code`/`iss`/`state`, Basic + PKCE exchange, granted write scopes, write tools in `tools/list`, wrong secret → `invalid_client`, reused code → `invalid_grant`) and `desktopMcpLifecycle` (the real `FaristolApiHost` consent API, approve, exchange, `/mcp`).
5. Offscreen screenshot of the registered-client dialog, made with a throwaway QML test in the CI image. It shows the client name, client ID, notebook scope, write access and requesting address, with Approve and Deny.
6. Not run. No second machine with Claude Code was used.

### Noteworthy Events
- Code review gate result: {"kind":"skipped","reason":"review-disabled","detail":"Code review is disabled. Set code_review.enabled to true in config/config.yaml or select Enable code review in Customize to opt in.","action":"continue","codeReview":"Skipped; Code review is disabled. Set code_review.enabled to true in config/config.yaml or select Enable code review in Customize to opt in."}. No findings to act on.
- The host cannot configure the dev preset (Qt6HttpServer missing). All builds and tests ran in the local `faristol-ci` image with the worktree mounted at the same path.
- Deviation from the plan: a client revoked between authorize and exchange gets `401 invalid_client`, not `invalid_grant`, because its Basic credentials no longer authenticate (RFC 6749 §5.2). The same applies to an exchange with the old secret after a rotation. An exchange with the new secret after a rotation, or after a grant removal or library move, gets `invalid_grant`. Tests and docs state this.
- The rate limit covers registered-client authorize requests and Basic-authenticated token requests. The loopback public-client flow is not limited; limiting it would add nothing, because only loopback peers reach it.
- The task 2 commit left `nonLoopbackMcpListener`'s old assertions failing. The orchestrator updated the four assertions before committing, so every phase commit is green.

### Necessary follow-ups
- File a separate issue for the MCP revision gate: Faristol rejects a legacy `initialize` with `-32020` (`src/FaristolMcpTransport.cpp`), so a client that does not speak revision `2026-07-28` signs in but then fails.
- Run Self Validation steps 3 to 6 by hand on a native build: live non-loopback listener, `curl` flow, approval over VNC, and Claude Code with `NODE_EXTRA_CA_CERTS`.
- The desktop host's 90-second consent timer has no test seam. An abandoned consent is tested at the `FaristolMcpOAuth` level.
