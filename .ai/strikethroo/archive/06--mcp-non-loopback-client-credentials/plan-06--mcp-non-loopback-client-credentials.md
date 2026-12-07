---
id: 6
summary: "Let registered client_credentials clients use MCP on every listener address with /mcp-bound tokens, keeping the public approval flow loopback-only"
created: 2026-12-06
---

# Plan: MCP for Registered Clients on Non-Loopback Listeners

## Original Work Order

> Work order for GitHub issue #9 "Allow MCP on non-loopback addresses with client credentials" (https://github.com/e0ipso/faristol/issues/9).
>
> Objective: Registered REST clients (FaristolClientCredentials, OAuth2 client_credentials) can use the MCP endpoint /mcp, scoped to their stored notebook grant, on any listener address including LAN/tailnet. The public built-in client `faristol-local-client` authorization-code + PKCE flow with the in-app approval prompt stays loopback-only. UI and docs explain the rule and its reason.
>
> Context (verified):
> - src/FaristolServer.cpp:1381 `if (address.isLoopback() && (oauthConfiguration || fixtureMcpClient))` is the only gate; it wraps FaristolMcpOAuth creation and route registration (1382-1390), McpClientResolver (1391-1394) and the /mcp route (1396-1433). mcpUrl() (1471-1478) is empty when mcpOAuth is absent, so the API Server page shows "MCP endpoint unavailable" on non-loopback. REST /oauth/token -> credentials.exchange (1243-1247) is registered on every address. McpClientResolver typedef at src/FaristolServer.h:92; start() already receives FaristolClientCredentials&.
> - src/FaristolMcpOAuth.cpp serverMetadata() (126-137) advertises grant_types_supported ["authorization_code"], token_endpoint_auth_methods_supported ["none"], token_endpoint /mcp/oauth/token. exchange() (202-248) rejects Authorization header and client_secret. authenticatedClient() (250-259) checks audience == /mcp. authorize() (145-200) triggers requestConsent; the code returns in the 303 Location header of the same response, so on a network listener any peer could trigger the prompt and receive the code if approved — this is why the public flow must stay loopback-only.
> - src/FaristolClientCredentials.cpp: exchange() (345-403) requires HTTP Basic + grant_type=client_credentials; tokenForm (165-175) rejects any field other than grant_type/scope (so RFC 8707 `resource` fails); tokens carry no audience; per-peer rate limit (447-466); authenticatedClient() (411-433) re-reads the registry each call. Grants {library, root, notesWrite, notebooksWrite} persisted per client.
> - src/FaristolApiAccess.cpp:82-120: REST and MCP both resolve to std::optional<Client>; scope() logic is shared. REST client IDs are 32 hex, MCP approval IDs 64 hex (no principal collision). MCP tools are read-only.
> - Desktop host: src/FaristolApiHost.cpp:166-188 builds faristol-local-client; requestMcpConsent (244-255) refuses when mcpUrl() empty. Consent dialog src/Main.qml:4829-4889.
> - UI: src/ApiServerPage.qml:202-254 MCP card; status text 224-225; hint "Start the API server on a loopback address with a library selected." at 227; off-state blurb at 228 ("approved local clients"). Status uses Accessible.StatusBar + Announcer, so new strings are spoken (keep short, keep objectNames).
> - Tests: tests/faristolapiservertest.cpp mcpStreamableHttp (719-888; fixture REST token -> 401 on /mcp at ~876-879), mcpOAuthAuthorization (890-1021; metadata asserts ~945-948; line 992 asserts REST token on /mcp -> 401), desktopMcpLifecycle (1023+). No test binds a non-loopback address. tests/tst_configure.qml:185-226 asserts MCP status strings.
> - Docs: docs/api/README.md 13-43 (line 25 "at loopback addresses", no reason given) and 67-71; docs/api/connect-mcp.md (auth-code Python SDK example only); docs/api/connection-setup.md LAN/tailnet setup.
> - Prior art: archived plan 05 (NotebookScopePicker shared by apiNotebookScope and mcpNotebookScope).
>
> Design decisions (recommended; record them in the plan as decisions the reviewer can overturn):
> 1. Token endpoint: RFC 8414 allows one token_endpoint per metadata document. Recommend /mcp/oauth/token accept grant_type=client_credentials with client_secret_basic by delegating to FaristolClientCredentials (sharing its rate limiter), while authorization_code stays loopback-only. Metadata varies by listener: loopback advertises authorization_code + client_credentials, auth methods none + client_secret_basic; non-loopback advertises only client_credentials + client_secret_basic and omits authorization_endpoint / code_challenge fields. Alternative: advertise /oauth/token as token_endpoint on non-loopback.
> 2. Audience: MCP authorization requires servers to validate that tokens were issued for them. Recommend the client_credentials token endpoint accept an optional RFC 8707 `resource` parameter; tokens requested with resource=<origin>/mcp are bound to /mcp and are the only REST-client tokens accepted on /mcp. Plain REST tokens (no resource) keep working on REST only and stay 401 on /mcp (keeps the existing test intent). Decide whether /mcp-bound tokens are also valid on REST (recommend no).
>
> Scope in:
> - Combined /mcp resolver: MCP approvals, then /mcp-audience registered-client tokens; scope from the client's persisted grant (no grant or library mismatch -> 403, revoked/rotated -> 401).
> - Register /mcp, protected-resource metadata, AS metadata and the token endpoint on every address; register/allow /mcp/oauth/authorize and authorization_code exchange only on loopback. Never call requestMcpConsent for a non-loopback listener.
> - "Enable MCP Server" toggle governs /mcp on every address (disabled -> 404) without affecting REST; mcpUrl() non-empty on non-loopback when enabled.
> - API Server page: on non-loopback, status says MCP is available to registered clients with a notebook grant only, and the approval prompt works only on loopback; replace the easy-to-miss hint.
> - Tests: REST-client /mcp token accepted and scoped to its grant root; plain REST token -> 401 on /mcp; no grant -> 403; revoked -> 401; MCP disabled -> 404; authorize refused/absent off loopback; metadata per listener type; rate limiting shared. Non-loopback coverage via an injectable seam (e.g. loopback predicate through the existing friend/fixture constructor) rather than a real LAN interface; update tst_configure.qml strings.
> - Docs: docs/api/README.md (loopback rule, reason, credentialed path), docs/api/connect-mcp.md (client_credentials example with resource parameter), connection-setup.md cross-reference. State that client_credentials for MCP is Faristol's supported path and that many desktop MCP clients only implement authorization code; the 2026-07-28 MCP spec status of client_credentials is unverified.
>
> Scope out: MCP write tools, refresh tokens, dynamic client registration, network auth-code/public-client flows, CORS, TLS/certificate changes, persisting MCP approvals, per-client "MCP allowed" flag (assume every registered client with a grant may use MCP).
>
> Success criteria: on a non-loopback listener with MCP enabled, a registered client obtains an /mcp-bound token via client_credentials and lists notes within its granted notebook; the authorize endpoint is unreachable there; loopback behaviour (approval prompt flow) unchanged; UI text accurate and accessible; docs explain the rule; C++ and QML test suites pass with the CMake dev preset.
>
> Constraints: follow AGENTS.md (KDE theme-tied UI, Conventional Commits without co-author/AI trailers), security first. Plan only — do not generate tasks or execute.

## Plan Clarifications

| Question | Answer |
| --- | --- |
| Which token policy should `/mcp` use for registered clients? | Bind to `/mcp`. The token endpoint accepts an optional RFC 8707 `resource` parameter. Only tokens requested with `resource=<origin>/mcp` work on `/mcp`, and those tokens do not work on REST. Plain REST tokens stay REST-only. |
| Which endpoint do MCP clients use for the `client_credentials` grant? | The REST token endpoint `/oauth/token`. This overrides design decision 1 in the work order: `/mcp/oauth/token` keeps only `authorization_code`. |
| On a loopback listener, can registered clients also use MCP without the Approve click? | Yes. The user said the answer is obvious: registered clients work on MCP on every address. The Approve-click authorization code flow stays loopback-only. |
| Is backwards compatibility required? | No break was found. Every change is additive: loopback metadata, plain REST tokens and the Approve flow keep their current behavior. The user approved the scope with this statement. |

## Executive Summary

Faristol serves REST on any listener address, but it serves MCP only on loopback addresses. The reason is sound but undocumented. MCP has one public client with no secret, and the only gate is an in-app Approve prompt. On a network address, any peer could start that flow, trigger the prompt and, if the owner approves, receive the authorization code. REST avoids this problem because it uses registered clients with secrets and a fixed notebook grant.

This plan lets registered clients use MCP on every address. A client asks the existing REST token endpoint `/oauth/token` for a token bound to the `/mcp` resource (RFC 8707 `resource`). `/mcp` accepts that token and uses the client's stored notebook grant, with no Approve prompt. The public authorization code flow, its `authorize` endpoint and its token endpoint stay loopback-only. On a non-loopback listener, MCP discovery advertises only the `client_credentials` grant at `/oauth/token`.

The approach reuses the shared `FaristolApiAccess` scope logic and the registered-client store, which already return the same `Client` type for REST and MCP. Audience binding keeps the MCP rule that servers accept only tokens issued for them. Plain REST tokens and MCP tokens stay separate. The API Server page and the API docs state which clients can connect on each address type and explain why.

## Context

### Current State vs Target State

| Current State | Target State | Why? |
| --- | --- | --- |
| `/mcp`, its discovery routes and its OAuth endpoints are registered only when the listener address is loopback (`src/FaristolServer.cpp:1381`). | `/mcp`, the protected-resource metadata and the authorization server metadata are registered on every address. `/mcp/oauth/authorize` and `/mcp/oauth/token` stay loopback-only. | MCP clients on other machines can connect, and the public flow is not exposed to the network. |
| `/oauth/token` rejects any form field except `grant_type` and `scope`. Its tokens have no audience. | `/oauth/token` also accepts an optional `resource`. The only accepted value is the listener's canonical `/mcp` URL, and it binds the token to `/mcp`. | Standard MCP SDKs send `resource`. MCP servers must check that a token was issued for them. |
| `/mcp` resolves callers only through `FaristolMcpOAuth::authenticatedClient`. REST tokens get 401. | `/mcp` resolves Approve-flow tokens (loopback only) and `/mcp`-bound registered-client tokens (all addresses). Plain REST tokens still get 401 on `/mcp`. `/mcp`-bound tokens get 401 on REST. | Registered clients get MCP access with their stored grant, and the two token kinds cannot be swapped. |
| Authorization server metadata always advertises `authorization_code` at `/mcp/oauth/token` with auth method `none`. | Loopback metadata is unchanged. Non-loopback metadata advertises only `client_credentials`, `token_endpoint` `/oauth/token`, auth method `client_secret_basic`, and no `authorization_endpoint` or PKCE fields. | Discovery on a network listener describes only a flow that works there. |
| The "Enable MCP Server" toggle and `mcpUrl()` depend on the `FaristolMcpOAuth` object, which exists only on loopback. | The toggle controls `/mcp` on every address (disabled gives 404, REST keeps working). `mcpUrl()` is not empty on a non-loopback listener when MCP is on. | The page can show MCP as available on LAN and tailnet listeners. |
| On a non-loopback listener, the API Server page shows "MCP endpoint unavailable" with the hint "Start the API server on a loopback address with a library selected." | The page says MCP is available to registered clients with a notebook grant, and that the Approve prompt works only on a loopback address. | The issue reports the current hint as easy to miss and incomplete. |
| `docs/api/README.md` says only that MCP is served "at loopback addresses". | The docs explain the loopback rule, its reason and the registered-client path, with an example. | The rule and its reason are not documented today. |

### Background

- `FaristolApiAccess` (`src/FaristolApiAccess.cpp:82-120`) maps an `std::optional<Client>` to its scope result for both REST and MCP. A registered client with no grant or with a grant for another library gives `ItemNotFound`, which `/mcp` answers with 403. A revoked or rotated client gives no client, which is 401.
- `FaristolClientCredentials::authenticatedClient` re-reads the client registry on every call. Revocation, rotation and grant edits apply to `/mcp` requests immediately.
- REST already uses the `library:read` scope name (`src/FaristolClientCredentials.cpp:39`), which is the scope in the MCP 401 challenge. A client that sends `scope=library:read` to `/oauth/token` is already accepted.
- REST client IDs are 32 hex characters and MCP approval principals are 64. Principal IDs in the cursor context cannot collide.
- The `/mcp` route checks `Host` against the listener authority and checks `Origin` when it is sent. This already works for LAN and tailnet addresses. Faristol sends no CORS headers.
- MCP tools are read-only, so the write flags of a registered grant have no effect on `/mcp`.
- No test starts a listener on a non-loopback address, and CI may have no such interface. `FaristolApiServerTest` is already a friend of `FaristolHttpsListener` and has a fixture constructor.
- It has not been checked whether the MCP `2026-07-28` authorization spec defines `client_credentials`. Many desktop MCP clients implement only authorization code, so this change mostly helps scripted agents and SDK clients.

## Architectural Approach

```mermaid
flowchart LR
    subgraph Any address
        T["/oauth/token<br/>client_credentials<br/>+ optional resource"]
        M["/mcp"]
        PR["/.well-known/oauth-protected-resource/mcp"]
        AS["/.well-known/oauth-authorization-server"]
        R["REST /v1/*"]
    end
    subgraph Loopback only
        AZ["/mcp/oauth/authorize<br/>(Approve prompt)"]
        MT["/mcp/oauth/token<br/>authorization_code"]
    end
    RC[Registered client] -->|Basic auth, resource=/mcp| T
    RC -->|Basic auth, no resource| T
    T -->|/mcp-bound token| M
    T -->|plain token| R
    PC[Public desktop client] --> AZ --> MT -->|Approve-flow token| M
    M --> RES{Combined resolver}
    RES --> ACC[FaristolApiAccess scope]
```

### Audience-Bound Registered-Client Tokens

**Objective**: Let a registered client get a token that is valid only on `/mcp`.

`FaristolClientCredentials` accepts an optional `resource` form field on `/oauth/token`. The only accepted value is the listener's canonical HTTPS `/mcp` URL, as published in the protected-resource metadata. Any other value gives `invalid_target` (RFC 8707). A token issued with that value stores an audience. Token validation takes the expected audience as an input: REST validation accepts only tokens with no audience, and `/mcp` validation accepts only tokens with the `/mcp` audience. Scope handling, Basic authentication, secret versioning, grant re-reads and the per-peer and global rate limits are unchanged and apply to both kinds of token. The credentials store learns the canonical `/mcp` URL from the listener; it does not build URLs itself.

### Listener Route Registration

**Objective**: Serve MCP on every address and keep the public flow on loopback.

`FaristolHttpsListener::start` no longer puts the `/mcp` route behind the loopback check. On every address it registers `/mcp`, the protected-resource metadata and the authorization server metadata. It registers `/mcp/oauth/authorize` and `/mcp/oauth/token` only when the address is loopback and a public client configuration exists. The listener must never call the consent callback for a non-loopback listener; the authorize route not existing there is the guarantee. The MCP enabled state no longer depends on the `FaristolMcpOAuth` object existing. `mcpUrl()`, `setMcpEnabled()` and the 404-when-disabled check work on every address. Disabling MCP or stopping the listener revokes Approve-flow tokens as today. Registered-client tokens follow the existing REST token lifecycle.

The loopback decision comes from one place that a test can replace through the existing friend or fixture constructor. Then a test can run the non-loopback paths on `127.0.0.1`.

### Discovery Metadata per Listener Type

**Objective**: Advertise only the flows that work on the current listener.

On loopback, the authorization server metadata is unchanged: `authorization_code` at `/mcp/oauth/token`, auth method `none`, and `S256`. On non-loopback it has `issuer`, `token_endpoint` set to `/oauth/token`, `grant_types_supported` `["client_credentials"]`, `token_endpoint_auth_methods_supported` `["client_secret_basic"]` and `scopes_supported` `["library:read"]`, and no `authorization_endpoint`, `response_types_supported` or `code_challenge_methods_supported`. The protected-resource metadata and the 401 Bearer challenge are the same on every address. This follows the user's choice of `/oauth/token` for `client_credentials` and leaves loopback discovery unchanged. On loopback, registered clients learn the `/oauth/token` path from the docs.

### Combined MCP Client Resolver

**Objective**: Identify both kinds of MCP caller through one resolver.

The `/mcp` resolver first tries the Approve-flow token store (present only on loopback). If that finds no client, it tries `/mcp`-bound registered-client tokens. Both return `FaristolClientCredentials::Client`, so `FaristolApiAccess`, `mcpAdmission` and the challenge logic do not change. The fixture resolver path used by tests stays available.

### API Server Page

**Objective**: Tell the owner clearly which clients can connect.

The MCP status card in `src/ApiServerPage.qml` (objectName `apiMcpStatus`) shows:
- MCP available on loopback: the current "MCP endpoint available" status.
- MCP available on non-loopback: an available status whose description says that only registered clients with a notebook grant can connect, and that the Approve prompt works only on a loopback address.
- MCP on but the listener stopped or no library: an unavailable status whose hint no longer mentions loopback.
- MCP off: an off-state blurb that mentions both approved local clients and registered clients.

The page needs to know whether the listener address is loopback. `FaristolApiHost` exposes this as a read-only property. Keep the strings short because `Announcer` speaks them. Keep the `objectName`s. Use only theme colors and controls, as `AGENTS.md` requires.

### Tests

**Objective**: Prove the new paths and keep the existing guarantees.

C++ tests in `tests/faristolapiservertest.cpp`, using the injectable non-loopback seam:
- On a non-loopback listener with MCP on, a registered client gets a token from `/oauth/token` with `resource=<origin>/mcp` and can call `/mcp` (`server/discover` and a read tool). Results stay inside its grant root.
- A plain REST token gets 401 on `/mcp`. An `/mcp`-bound token gets 401 on REST.
- A wrong `resource` value gives `invalid_target`.
- A client with no grant gets 403 on `/mcp`. A revoked or rotated client gets 401.
- With MCP off, `/mcp` gives 404 and REST still works.
- `/mcp/oauth/authorize` and `/mcp/oauth/token` give 404 on a non-loopback listener, and the consent callback is never called.
- Non-loopback metadata has the contents listed above. Loopback metadata is unchanged.
- On loopback, both an Approve-flow token and an `/mcp`-bound registered-client token work on `/mcp`.
- `/mcp`-bound token requests use the same rate limit as REST token requests.

Update the current assertions at `tests/faristolapiservertest.cpp:876-879` and `:992` only where a registered client now asks for a `/mcp` resource. Their plain-token cases still expect 401. Update `tests/tst_configure.qml` (185-226) for the changed status strings, and add a non-loopback status case if the harness can set the loopback property.

## Risk Considerations and Mitigation Strategies

<details>
<summary>Technical Risks</summary>

- **Public flow exposed on a network listener**: If the route split is wrong, a network peer could reach `authorize` and trigger the Approve prompt.
    - **Mitigation**: Register the authorize and authorization code token routes only inside the loopback branch. A test checks that both give 404 and that the consent callback is never called on a non-loopback listener.
- **Token confusion between REST and MCP**: A token without an audience accepted on `/mcp`, or an `/mcp` token accepted on REST, breaks the audience rule.
    - **Mitigation**: Every validation call states the audience it expects. Tests cover both cross-use cases.
- **Wrong canonical resource value**: The resource check fails if the credentials store and the metadata build the `/mcp` URL differently, for example with IPv6 brackets or a default port.
    - **Mitigation**: One function builds the canonical URL, and the metadata and the resource check both use it. Tests include an IPv6 loopback listener.
- **MCP enabled state tied to the OAuth object**: Moving the enabled state may break the existing revoke-on-disable behavior for Approve-flow tokens.
    - **Mitigation**: Keep `desktopMcpLifecycle` passing without changes to its assertions.
</details>

<details>
<summary>Implementation Risks</summary>

- **No real non-loopback interface in CI**: Tests cannot bind a LAN address.
    - **Mitigation**: Use one replaceable loopback decision reached through the existing friend or fixture constructor. Run the non-loopback paths on `127.0.0.1`.
- **Client support is limited**: Many desktop MCP clients implement only authorization code, and the MCP spec status of `client_credentials` was not checked.
    - **Mitigation**: The docs state this plainly. They present `client_credentials` as the path Faristol supports for scripted and SDK clients.
</details>

## Success Criteria

### Primary Success Criteria

1. On a non-loopback listener with MCP on, a registered client with a notebook grant gets a token from `/oauth/token` with `resource=<origin>/mcp`, calls `/mcp`, and lists only notes inside its granted notebook subtree.
2. On a non-loopback listener, `/mcp/oauth/authorize` and `/mcp/oauth/token` are not reachable, and the authorization server metadata advertises only `client_credentials` at `/oauth/token` with `client_secret_basic`.
3. On loopback, the Approve-flow behavior and metadata are unchanged, and registered clients with `/mcp`-bound tokens also work on `/mcp`.
4. Plain REST tokens get 401 on `/mcp`, and `/mcp`-bound tokens get 401 on REST.
5. The API Server page states which clients can connect on the current address type, and the status stays accessible (spoken text, kept `objectName`s, theme-tied styling).
6. `docs/api/README.md` and `docs/api/connect-mcp.md` document the loopback rule, its reason and the registered-client path.
7. `cmake --build --preset dev` and `ctest --preset dev` pass.

## Self Validation

1. Run `cmake --preset dev`, `cmake --build --preset dev` and `ctest --preset dev`. Confirm zero failures and that the new `faristolapiservertest` cases ran (`ctest --preset dev -R faristol.headless-api-server -V`).
2. Find the host's LAN or tailnet address with `ip -brief addr`. If one exists, start Faristol on it with a disposable library, turn on MCP, register a client with a notebook grant, and use `curl --cacert <exported cert>` to:
   - get `/.well-known/oauth-authorization-server` and check that it lists only `client_credentials` at `/oauth/token`;
   - get `/mcp/oauth/authorize` and check for 404;
   - post to `/oauth/token` with Basic auth, `grant_type=client_credentials` and `resource=<origin>/mcp`, then post a `server/discover` JSON-RPC request to `/mcp` with the token and check for 200;
   - post the same token to `/v1/notebooks` and check for 401.
   If no such interface exists, record that the live check was skipped and rely on the seam-based tests.
3. Repeat the `server/discover` call on `127.0.0.1` with an `/mcp`-bound token, and check that `/.well-known/oauth-authorization-server` still lists `authorization_code` at `/mcp/oauth/token`.
4. Open Configure Faristol → API Server in the headless session (`WAYLAND_DISPLAY=wayland-headless`) on a loopback listener and then on a non-loopback listener with MCP on. Take screenshots of the MCP card and check the status and description text for each case.
5. Run `git grep -n "at loopback addresses" docs/` and confirm that the old unexplained wording is gone and that the docs now explain the rule.

## Documentation

This plan must update the documentation. It does not need to update `AGENTS.md`.

- `docs/api/README.md`: rewrite "Connect a local MCP client" step 2 and "MCP transport and authorization". State the loopback-only rule for the Approve flow and its reason, which is that any network peer could start the flow and the prompt cannot show who asked. Add the registered-client path: `/oauth/token`, `client_credentials`, Basic auth, `resource=<origin>/mcp`, the grant-based scope, no prompt, and the fact that the token is valid only on `/mcp`. Update the REST authentication section (67-71) to describe the optional `resource` parameter.
- `docs/api/connect-mcp.md`: add a `client_credentials` example for a scripted client next to the current authorization code example. Say that many desktop MCP clients support only authorization code and that it was not checked whether the MCP spec defines `client_credentials`.
- `docs/api/connection-setup.md`: add a cross-reference from the LAN and tailnet setup to the MCP registered-client path.
- `docs/api/openapi.yaml`: add the optional `resource` field to the `/oauth/token` request form and describe the `invalid_target` error.
- `CHANGELOG.md` is generated from Conventional Commits at release time. Do not edit it by hand.

## Resource Requirements

### Development Skills

- C++20 with Qt 6 HTTP Server (`QHttpServer` routing, `QHttpHeaders`), OAuth 2.0 (RFC 6749 client credentials, RFC 8414 metadata, RFC 8707 resource indicators) and MCP authorization.
- QML and Kirigami for the status card, with the KDE theme and accessibility rules.
- Qt Test (C++) and Qt Quick Test (QML).

### Technical Infrastructure

- The CMake dev preset (`cmake --preset dev`, `cmake --build --preset dev`, `ctest --preset dev`).
- A disposable Joplin profile or loopback fixture library for tests, as `AGENTS.md` requires.
- `curl` and, if available, a LAN or tailnet address for the live check.

## Integration Strategy

The change stays inside the existing HTTPS listener. REST routes, the registered-client registry format, the Approve-flow consent dialog and `NotebookScopePicker` are unchanged. The only new input on an existing endpoint is the optional `resource` field on `/oauth/token`. Existing clients do not send it, so they see no change.

## Notes

- Out of scope: MCP write tools, refresh tokens, dynamic client registration, authorization code or public-client flows over the network, CORS, TLS or certificate changes, persisting MCP approvals, and a per-client "MCP allowed" flag. Every registered client with a grant for the selected library can use MCP.
- Commits follow Conventional Commits with no co-author trailers, AI attribution or Sift ticket IDs (`AGENTS.md`).

## Task Dependencies

```mermaid
graph TD
    001[Task 001: Bind registered-client tokens to /mcp] --> 002[Task 002: Serve /mcp on every listener address]
    002 --> 003[Task 003: Test registered-client MCP access]
    002 --> 004[Task 004: Explain MCP access on the API Server page]
    002 --> 005[Task 005: Document the registered-client path]
```

## Execution Blueprint

**Validation Gates:**
- Reference: `/config/hooks/POST_PHASE.md`

### ✅ Phase 1: Token audience
**Parallel Tasks:**
- ✔️ Task 001: Bind registered-client tokens to the /mcp resource

### ✅ Phase 2: Listener routing
**Parallel Tasks:**
- ✔️ Task 002: Serve /mcp on every listener address and keep the Approve flow on loopback (depends on: 001)

### ✅ Phase 3: Tests, UI and docs
**Parallel Tasks:**
- ✔️ Task 003: Test registered-client MCP access on loopback and non-loopback listeners (depends on: 002)
- ✔️ Task 004: Explain MCP access per address type on the API Server page (depends on: 002)
- ✔️ Task 005: Document the MCP loopback rule and the registered-client path (depends on: 002)

### Post-phase Actions

### Execution Summary
- Total Phases: 3
- Total Tasks: 5

## Execution Summary

**Status**: ✅ Completed Successfully
**Completed Date**: 2026-12-07

### Results
- `/oauth/token` accepts an optional RFC 8707 `resource`. The only accepted value is the listener's `/mcp` URL. Any other URL gives 400 `invalid_target`. Each token validation states the audience it expects. REST accepts only tokens with no audience, and `/mcp` accepts only `/mcp`-bound registered-client tokens or Approve-flow tokens.
- A listener that serves MCP (OAuth configuration or test fixture) serves `/mcp` and both discovery documents on every address. `/mcp/oauth/authorize`, `/mcp/oauth/token` and the consent callback exist only when the address is loopback. Off loopback, the authorization server metadata lists only `client_credentials` at `/oauth/token` with `client_secret_basic`. Loopback metadata is unchanged. The listener owns the MCP enabled flag, so the toggle and `mcpUrl()` work on every address. `FaristolMcpOAuth::resourceUrl` builds the canonical `/mcp` URL for every use. Tests can replace the loopback decision (`isLoopback`).
- The API Server page shows, on a non-loopback address: "Only registered clients with a notebook grant can connect here. Approval prompts work only on a loopback address." The unavailable hint and the off text no longer mention loopback only. `FaristolApiHost.listeningOnLoopback` is new.
- Tests: `nonLoopbackMcpListener` and `ipv6LoopbackMcpResource` are new. `mcpStreamableHttp`, `mcpOAuthAuthorization` and `scopedCredentialLifecycle` (shared rate limit) are extended. `tst_configure.qml` has two new MCP status cases.
- Docs: `docs/api/README.md`, `connect-mcp.md` (client_credentials example), `connection-setup.md` and `openapi.yaml`.
- Gates: `packaging/ci/check.sh` ran in the `faristol-ci` image and passed, with workflows, configure, build, QML lint, C++ format, shell and Python checks, and ctest 33/33. It passed after phase 3, and again after the review fixes.

### Noteworthy Events
- The host has no Qt6 HttpServer development files. All builds and tests ran in the `faristol-ci` image, with DAC_OVERRIDE, DAC_READ_SEARCH and FOWNER dropped.
- Tasks and the blueprint did not exist; they were generated at the start of execution (routing: no config).
- Task 2 behaviour note: a fixture listener on loopback now serves the client_credentials discovery metadata. It has no Approve flow, so this is correct. Before, it served no metadata.
- Self-validation, steps 2 to 4: the app needs the container's Qt, so the live check ran in the container. The real `FaristolApiHost` ran from a throwaway QML test under `faristol-connected-tests` (offscreen). It listened on the container's non-loopback interface `172.17.0.2`, with no test seam. A Python client with certificate verification checked these results:
  - Non-loopback: the metadata lists only client_credentials at `/oauth/token`. `/mcp/oauth/authorize` gives 404. The /mcp-bound token gets 200, `server/discover` gets 200, and `list_notebooks` returns the granted notebook and not the other one. The /mcp token on REST gets 401. A plain token gets 401 on /mcp and 200 on REST. `resource=<origin>/v1` gives 400 invalid_target.
  - Loopback (127.0.0.1): the metadata is unchanged (authorization_code at `/mcp/oauth/token`). The /mcp-bound token works on /mcp, and the same cross-use results hold.
  - The MCP card text and its accessible name were read and logged, and screenshots were taken for both address types. The host's own LAN and tailnet addresses were not used, because the app cannot run outside the image.
- In an early run of the throwaway check, an assertion failed in a test with no `cleanup()`. The window and the host fixture were left alive, and `faristol-connected-tests` dumped core at exit. With `cleanup()` (as `tst_configure.qml` has), three later runs exited cleanly. The core file was moved out of the worktree. The cause was not investigated.
- Code review gate result (verbatim): `{"kind":"reviewed","harness":"codex","baseCommit":"d6f8393633708d6f8544f0cb0ef27163eb73b300","reviewFile":"/home/e0ipso/.t3/worktrees/faristol/t3-6b9c660b-66bb185797f50e42/.ai/strikethroo/plans/06--mcp-non-loopback-client-credentials/review/review.xml","verdict":{"kind":"review-recorded"},"counts":{"total":5,"critical":0,"major":1,"minor":4,"info":0,"unlabelled":0},"detail":"The reviewer raised 5 finding(s) (1 major, 4 minor). They are recorded, not applied: read them and decide which to act on. See /home/e0ipso/.t3/worktrees/faristol/t3-6b9c660b-66bb185797f50e42/.ai/strikethroo/plans/06--mcp-non-loopback-client-credentials/review/findings.json.","action":"continue","codeReview":"Address; Harness: codex; model: CLI-selected (exact model unknown). Findings: 5."}`
- Findings acted on:
  - `docs/api/connect-mcp.md` (major): the registered-client steps did not say to turn on **Enable MCP Server**. README and connect-mcp.md now say this.
  - `docs/api/connect-mcp.md` (minor): `jq -r` turned a failed token response into `null`. The example now uses `jq -er '.access_token // empty'` and prints an error.
  - `docs/api/openapi.yaml` and README (minor): the docs said "compares exactly", but the code compares parsed `QUrl` values. The text now describes the parsed comparison.
  - Plan (minor): the focused ctest command named a test that does not exist. It now uses `faristol.headless-api-server`.
- Findings ignored:
  - `src/FaristolServer.cpp` (minor, medium confidence): the zone ID of a link-local IPv6 address goes into the advertised origin. `httpsUrl(serverAddress)` built the REST export URL and the Host check this way before this plan. The plan does not cover link-local addresses, so this stays out of scope.

### Necessary follow-ups
- Check whether `faristol-connected-tests` can crash at exit when a QML test leaves a running API host fixture without cleanup.
- Link-local IPv6 listeners publish the server-side zone ID in their URLs. This also affects REST, and it is older than this plan.
- The MCP spec status of `client_credentials` is still unverified, as the docs say.
