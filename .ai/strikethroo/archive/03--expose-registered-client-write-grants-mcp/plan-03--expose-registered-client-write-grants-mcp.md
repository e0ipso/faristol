---
id: 3
summary: "Expose registered-client write grants over MCP: advertise all scopes in discovery, add scope-filtered note and notebook write tools that enforce the notebook grant like REST, and document which grants apply over MCP"
created: 2026-12-07
---

# Plan: Expose Registered-Client Write Grants over MCP

## Original Work Order

> Fix GitHub issue #21 "Expose registered-client write grants over MCP" (https://github.com/e0ipso/faristol/issues/21).
>
> Objective: A registered client with write grants (notes:write, notebooks:write) can create and change notes and notebooks through the /mcp endpoint, inside its notebook subtree grant, and standard MCP clients that follow discovery can obtain those write scopes. The public authorization-code (Approve) flow stays read-only.
>
> Scope (in):
> 1. Discovery: src/FaristolMcpOAuth.cpp:26 hardcodes scope "library:read". scopes_supported in /.well-known/oauth-protected-resource/mcp and in /.well-known/oauth-authorization-server (both branches of serverMetadata) must list "library:read notes:write notebooks:write". authorize() (:183-185) currently rejects any scope other than exactly "library:read" — change it to accept any space-separated set that contains library:read and only known scopes, and still issue library:read only (RFC 6749 §3.3 narrowing); it already forces notesWrite/notebooksWrite false (:205-206). Keep the WWW-Authenticate challenge scope as "library:read" (the minimum needed) so SDKs that copy the challenge scope do not hit invalid_scope in FaristolClientCredentials::exchange (src/FaristolClientCredentials.cpp:382-385) for clients without write grants; do NOT change exchange()'s reject-on-ungranted behaviour (documented in docs/api/connection-setup.md:34). Clients that send no scope already get all granted scopes.
> 2. MCP write tools: add create_note, update_note, move_note, trash_note, create_notebook, rename_notebook, move_notebook, trash_notebook in src/FaristolMcpTools.cpp/.h, mapping to the REST operations in docs/api/openapi.yaml (POST /v1/notes, PATCH /v1/notes/{id}, POST /v1/notes/{id}/trash, POST /v1/notebooks, PATCH /v1/notebooks/{id}, POST /v1/notebooks/{id}/trash). Annotations: readOnlyHint false for writes; destructiveHint true only for the trash tools; idempotentHint as appropriate; openWorldHint false. Per-tool annotations replace the hardcoded readOnly annotations (:140).
> 3. Scope-filtered catalog: tools/list (src/FaristolMcpTransport.cpp:197-201) returns write tools only when the authenticated client's grant (already intersected with token scopes by FaristolClientCredentials::authenticatedClient :420-442) has the matching flag. faristolMcpTools() becomes a function of (notesWrite, notebooksWrite). tools/call rechecks scope and returns a tool error (isError true) when the scope is missing, and enforces notebook subtree grants exactly as REST by calling FaristolApiAccess (patchNote, patchNotebook, create, changeTrash, which re-authorize inside the write queue).
> 4. Transport-neutral write core: refactor mutateItem (src/FaristolServer.cpp:206-346) and mutateTrash (:540-612) into an HTTP parse step plus a transport-neutral core taking (access, clientId, idempotency key, ifMatch, edits/destination) so REST and MCP share validation (title rules, conditionPattern, keyPattern) and error mapping (writeFailure :153-204). Do not build synthetic QHttpServerRequest objects. Wire mutationSink into the /mcp route so MCP writes appear in "Recent API activity". Use QPointer guards in async lambdas like the REST done lambdas. The MCP tool callback type (FaristolMcpReadTool, FaristolMcpTransport.h:16-18) generalizes to cover writes.
> 5. Revisions: updates/moves/trash require a strong ETag (If-Match). Expose a `revision` field in read_note output (the etag is currently dropped at FaristolServer.cpp:1444) and add a read_notebook tool (or revisions in notebook listings — choose the smaller change consistent with REST ReadRoute::Notebook withRevision) so MCP clients can obtain notebook revisions. Write tools take a required `revision` argument for update/move/trash. Outputs of write tools return the new revision.
> 6. Idempotency: write tools accept an optional `idempotencyKey` argument (validated with keyPattern); when absent the server generates one per call. Document that supplying one enables safe retries after write_unconfirmed / operation_in_progress.
> 7. Docs and UI copy: README.md (:74-76 "Connect a read-only MCP client"), docs/api/README.md (MCP sections :31-33, :44, :75-76, :82-109, :117), docs/api/connect-mcp.md (:41 and the client-credentials section :109-156), and src/ApiServerPage.qml (MCP card text :226/:231 and grant dialog help :481) must state which grants take effect over MCP: registered clients get write tools matching their grants; the local Approve flow is read-only. Update tests/tst_configure.qml assertions that match those strings.
> 8. Tests in tests/faristolapiservertest.cpp (ctest faristol.headless-api-server; run only the touched suites, plus faristol.headless-api-create and the qml configure test if touched): discovery scopes_supported for both branches (update nonLoopbackMcpListener :1242-1254 expectations), authorize() accepting the full scope list and issuing library:read, tools/list contents for read-only / notes:write / notebooks:write / both tokens (extend the guardedMcpReadTools fixture resolver with notesWrite/notebooksWrite), successful create/update/move/trash calls via MCP for both sync folder and Web Clipper fixtures, a refused write when the scope is missing, a refused write outside the notebook subtree grant, and a stale revision error.
>
> Scope (out): attachment tools, restore tools, write access for the public authorization-code flow, changing FaristolClientCredentials::exchange semantics, separate step-up 403 insufficient_scope challenges (missing scope is a plain tool error since the tool is not even listed). Writes share a new or existing rate budget — pick the smallest safe option (reuse McpReadBudget-style admission for writes).
>
> Context/constraints: everything runs on the QHttpServer owner thread; FaristolClientCredentials must stay on that thread. /mcp JSON body capped at 64 KB (FaristolMcpTransport.cpp:276), which limits note body size — document it. Clipper notebook trash cascades are refused with permission_denied. Commit style: Conventional Commits, no co-author trailers or AI attribution (AGENTS.md). Keep UI colors tied to the KDE theme.
>
> Success criteria: a registered client with Read+Write notes+Manage notebooks on a subtree, following discovery, gets a token with write scopes, sees the 8 write tools (plus read tools) in tools/list, can create/change/move/trash notes and notebooks within its subtree, is refused outside it and when a scope is missing; read-only tokens see only read tools; Approve-flow tokens remain read-only; docs and API Server page explain this; targeted ctest suites pass.
>
> Non-interactive: no human is available to answer clarification questions; use the decisions above as answers and record any remaining assumptions in the plan.

## Plan Clarifications

The plan was produced without an interactive user. The work order resolved each open design question; the table records each answer and its source.

| Question | Answer | Source |
| --- | --- | --- |
| Which scope does the `WWW-Authenticate` challenge advertise? | `library:read` only. `scopes_supported` lists all three scopes. | Work order item 1 |
| Does `FaristolClientCredentials::exchange` narrow ungranted scopes instead of rejecting them? | No. Keep `invalid_scope`. | Work order item 1 and Scope (out) |
| What does the Approve flow do with a request for write scopes? | Accept a known scope set that contains `library:read`, and issue `library:read` only. | Work order item 1 |
| How does a client get a notebook revision? | A new `read_notebook` tool that mirrors `GET /v1/notebooks/{id}`. Listings stay unchanged. | Work order item 5 (smaller, REST-consistent option) |
| How does a client get a note revision? | A `revision` field in the `read_note` output. | Work order item 5 |
| Is the idempotency key required? | Optional argument. The server generates a key when it is absent. | Work order item 6 |
| Which tools get `destructiveHint: true`? | Only `trash_note` and `trash_notebook`. | Work order item 2 |
| What does a call do when the token lacks the scope? | Plain tool error (`isError: true`), not a 403 step-up challenge. | Scope (out) |
| Are restore and attachment tools in scope? | No. | Scope (out) |
| Is backwards compatibility required? | No break is planned. Every change is additive: more `scopes_supported` values, a wider set of accepted `authorize()` scopes, new tools, and a new output field. Exact-match assertions in existing tests change. | Assumption recorded here; no user confirmation was available |
| How are writes rate limited? | A write budget on the same admission pattern as `McpReadBudget`. | Scope (out) |

## Executive Summary

A registered MCP client with write grants gets read-only access today, for two reasons. First, the OAuth discovery metadata advertises only `library:read`, so a standard client asks for that scope and gets a read-only token. Second, even with a full-scope token, `/mcp` exposes only four read tools. The REST API already supports these writes, and `FaristolApiAccess` already enforces the notebook subtree grant for them.

This plan makes three changes. It widens discovery and the Approve flow so a client can ask for the write scopes. It adds eight write tools (and a `read_notebook` tool that supplies notebook revisions), and lists each write tool only when the token has the matching scope. It moves the REST write validation and dispatch into a transport-neutral core that REST and MCP both call. MCP writes then go through the same grant checks, write queue, idempotency cache, conditional-write rules and error mapping as REST. MCP does not get a second, divergent write path.

The approach reuses the existing access layer and leaves the token endpoint unchanged. The public Approve flow stays read-only. The docs and the API Server page state which grants take effect over MCP.

## Context

### Current State vs Target State

| Current State | Target State | Why? |
| --- | --- | --- |
| `scopes_supported` in both discovery documents is `["library:read"]` | `["library:read","notes:write","notebooks:write"]` | Clients that follow discovery must be able to ask for the write scopes |
| `authorize()` rejects any scope other than exactly `library:read` | Accepts a known scope set that contains `library:read`; issues `library:read` | SDKs that request every advertised scope must not break the Approve flow |
| `WWW-Authenticate` challenge has `scope="library:read"` | Unchanged | Prevents `invalid_scope` for read-only registered clients that copy the challenge scope |
| `faristolMcpTools()` returns a static list of 4 read-only tools | A function of the grant flags, returning read tools plus the matching write tools | Write grants must take effect over MCP, and only for tokens that carry them |
| All tools have `readOnlyHint: true` | Per-tool annotations; trash tools have `destructiveHint: true` | Clients use the hints to decide about confirmation |
| `read_note` drops the ETag; no tool reads one notebook | `read_note` returns `revision`; `read_notebook` returns a notebook with `revision` | Updates, moves and trash require a strong revision (If-Match) |
| `mutateItem` and `mutateTrash` take a `QHttpServerRequest` | An HTTP parse step plus a transport-neutral core | MCP must share validation and error mapping without synthetic HTTP requests |
| The `/mcp` route has no `mutationSink` | MCP writes report to "Recent API activity" | Users see every API write, whatever the transport |
| README says "Connect a read-only MCP client"; the API Server page does not say how grants apply over MCP | Docs and page copy state that registered clients get write tools that match their grants and the Approve flow is read-only | The issue reports the docs as misleading |

### Background

- `FaristolClientCredentials::authenticatedClient` re-reads the registration on each call and intersects the grant with the token scopes. The grant flags that reach `/mcp` therefore already include the token scope, and the plan adds no new scope plumbing.
- `FaristolApiAccess` (`patchNote`, `patchNotebook`, `create`, `changeTrash`) re-authorizes inside the shared write queue. It checks `notesWrite` and `notebooksWrite`, the subtree root, cycle prevention and pending trash. The `tools/list` filter is advisory. The real enforcement is in these calls.
- Discovery routes are unauthenticated and fixed per listener, so they cannot tell an Approve-flow client from a registered client. That is the reason for the split between `scopes_supported` (all scopes) and the challenge (`library:read`).
- `privateDiscoveryResult` (`cacheScope: private`, `ttlMs: 0`) already makes a per-token tool list safe.
- All request handling runs on the `QHttpServer` owner thread. Async continuations must guard the server objects with `QPointer`, as the REST `done` lambdas do.
- `/mcp` request bodies are limited to 64 KB, so a note body larger than about 64 KB fails at the transport with HTTP 413.
- The Web Clipper backend refuses notebook trash cascades with `permission_denied`.
- The plans `01--move-notes-notebooks-trash` and `02--move-notes-another-notebook` (archived) built the REST move and trash operations that MCP now reuses.

## Architectural Approach

```mermaid
flowchart LR
    subgraph Discovery
        PRM["/.well-known/oauth-protected-resource/mcp<br/>scopes_supported: all 3"]
        ASM["/.well-known/oauth-authorization-server<br/>scopes_supported: all 3"]
        CH["WWW-Authenticate<br/>scope=library:read"]
    end
    subgraph Tokens
        AZ["authorize() — accepts set, issues library:read"]
        CC["client_credentials exchange — unchanged"]
    end
    subgraph MCP["/mcp"]
        TL["tools/list<br/>filtered by grant flags"]
        TC["tools/call<br/>read or write dispatch"]
    end
    subgraph Core["Transport-neutral write core"]
        V["validation + keyPattern + conditionPattern"]
        WF["writeFailure error mapping"]
    end
    REST["REST /v1 handlers<br/>(HTTP parse step)"]
    ACC["FaristolApiAccess<br/>grant + subtree enforcement, write queue"]
    SINK["mutationSink<br/>Recent API activity"]

    CC --> TL
    AZ --> TL
    TC --> Core
    REST --> Core
    Core --> ACC
    Core --> SINK
```

### Discovery and Approve-flow scopes

**Objective**: Standard clients can discover and ask for the write scopes. The Approve flow stays read-only.

Replace the single `scope` constant in `src/FaristolMcpOAuth.cpp` with the list of supported scopes and a separate challenge scope. `resourceMetadata()` and both branches of `serverMetadata()` publish all three scopes. `challenge()` keeps `scope="library:read"`. `authorize()` splits the requested scope on spaces. It refuses the request with `invalid_scope` when the set contains an unknown scope or does not contain `library:read`. Otherwise it continues and issues `library:read`, because it already forces `notesWrite` and `notebooksWrite` to false. The token response from the Approve flow keeps returning `scope: library:read`, so the narrowing is visible to the client. `FaristolClientCredentials::exchange` is unchanged.

### Tool catalog and annotations

**Objective**: One source of truth describes each tool, its scope requirement, its schemas and its hints.

Extend `FaristolMcpTool` in `src/FaristolMcpTools.h` with the required grant (none, notes, notebooks) and per-tool annotations. Replace the `FaristolMcpRead` enum with an operation enum that covers reads and writes. Add `read_notebook` (read scope) and the eight write tools, whose input schemas mirror the OpenAPI request bodies:

- `create_note {title, notebookId, body}`
- `update_note {id, revision, title?, body?}`
- `move_note {id, revision, notebookId}`
- `trash_note {id, revision}`
- `create_notebook {title, parentId|null}`
- `rename_notebook {id, revision, title}`
- `move_notebook {id, revision, parentId|null}`
- `trash_notebook {id, revision}`

Every write tool also accepts an optional `idempotencyKey`. Keep `additionalProperties: false` on every schema. Add `revision` to the `read_note` output schema. The output schemas of the write tools return the projected item with its new `revision`. `faristolMcpTools(notesWrite, notebooksWrite)` returns the read tools, plus the note tools when `notesWrite` is set, plus the notebook tools when `notebooksWrite` is set. The definitions stay cached, one variant per flag combination. Argument validation in `faristolMcpToolRequest()` covers the new tools and keeps rejecting unknown keys.

### Transport and dispatch

**Objective**: `tools/list` and `tools/call` know the caller's grant, and a single callback serves reads and writes.

Generalize `FaristolMcpReadTool` and `FaristolMcpReadResult` into a tool callback and a result type that can carry read or write outcomes. Pass the resolved client's grant flags (or the resolved client) into `handleFaristolMcp`, so `tools/list` returns the filtered catalog. In `tools/call`, refuse a write tool whose grant flag is missing with a tool error (`isError: true`) before dispatch. Keep the existing mapping: 401 becomes the auth challenge, and any other failure becomes a tool error. A tool error for a write failure uses the code and message from `writeFailure`, for example `stale_revision`, `permission_denied`, `operation_in_progress` or `write_unconfirmed`.

### Transport-neutral write core

**Objective**: REST and MCP run exactly the same validation, authorization, idempotency and error mapping.

Split `mutateItem` and `mutateTrash` in `src/FaristolServer.cpp`. The HTTP step reads Content-Type, `Idempotency-Key`, `If-Match` and the JSON body, then calls the core. The core takes the access object, client ID, idempotency key, condition (revision), operation and edits or destination. It validates the title rules, `keyPattern` and `conditionPattern`, calls `FaristolApiAccess`, projects the result and reports to `mutationSink`. It returns a transport-neutral outcome: status, error code and message from `writeFailure`, the projected body and the new revision. REST turns that outcome into the existing HTTP response, and the REST behaviour and tests stay unchanged. MCP turns it into a tool result. MCP passes `revision` to the core as the quoted strong ETag, so it is the same value REST uses in `If-Match`.

When the client supplies no `idempotencyKey`, the MCP layer generates a random key that matches `keyPattern`. The idempotency cache stays scoped per client ID.

### MCP route wiring

**Objective**: The `/mcp` route dispatches writes safely on the server thread.

In `FaristolHttpsListener::start`, capture `mutationSink` in the `/mcp` route and pass the result's ETag through for `read_note` and `read_notebook` instead of dropping it. `read_notebook` uses the existing `LibraryRead` notebook route with revision. Dispatch write calls to the write core with the same `FaristolApiAccess` instance and client ID. Guard async continuations with `QPointer`. Add a write admission budget on the `McpReadBudget` pattern, with its own counters. Choose limits no more permissive than the REST write path, and record the chosen numbers in the docs.

### Documentation and UI copy

**Objective**: Users can see which grants take effect over MCP.

Update the README MCP section (including its heading), `docs/api/README.md` (challenge, Approve flow, registered clients, discovery fields, the tool tables with a new write-tools table, the scope model, and how revisions and idempotency keys work over MCP), and `docs/api/connect-mcp.md` (the scope example and the client-credentials section). The docs must state that a client should request no scope, or the scopes it was granted. In `src/ApiServerPage.qml`, update the MCP card description and the grant dialog help: registered clients get the write tools that match their grants, and approved local clients only read. Update the matching string assertions in `tests/tst_configure.qml`. The copy change keeps all colors, icons and sizing from the active KDE theme.

### Tests

**Objective**: Automated coverage proves the scope behaviour and the write enforcement.

In `tests/faristolapiservertest.cpp`:

- Update the exact-metadata expectations in `nonLoopbackMcpListener` and the OAuth tests.
- Add an `authorize()` case that requests all three scopes and gets `library:read`. Add cases that refuse an unknown scope or a scope set without `library:read`.
- Extend the `guardedMcpReadTools` fixture resolver with `notesWrite` and `notebooksWrite` so it can test `tools/list` for each grant combination.
- Add a data-driven write test for the sync-folder and Web Clipper fixtures. It covers:
  - each write tool succeeding inside the subtree;
  - refusal when the scope is missing;
  - refusal outside the subtree grant;
  - `stale_revision` on a wrong revision;
  - the `revision` field from `read_note` and `read_notebook` enabling a later update.

Run only the touched suites: `faristol.headless-api-server`, `faristol.headless-api-create` if the refactor touches create, and the QML configure test.

## Risk Considerations and Mitigation Strategies

<details>
<summary>Technical Risks</summary>

- **Refactor regresses REST writes**: Splitting `mutateItem` and `mutateTrash` can change status codes, headers or validation order.
    - **Mitigation**: Keep the HTTP step as a thin adapter that produces the same responses. The existing REST write tests in `faristol.headless-api-server` and `faristol.headless-api-create` must pass without changing their assertions.
- **Use-after-free in async continuations**: The `/mcp` lambda captures `library` and `context` by reference.
    - **Mitigation**: Guard every continuation with `QPointer` the way the REST `done` lambdas do. Keep all work on the server owner thread.
- **The filter alone is not authorization**: A client can call a tool that `tools/list` hid.
    - **Mitigation**: `tools/call` checks the grant flags, and `FaristolApiAccess` re-authorizes in the write queue. Tests call hidden tools directly.
- **Generated idempotency keys prevent safe retries**: A client that omits the key cannot safely retry after `write_unconfirmed`.
    - **Mitigation**: The docs tell clients to supply `idempotencyKey` when they need retries.
</details>

<details>
<summary>Integration Risks</summary>

- **SDK scope selection**: Some SDKs request every `scopes_supported` value. A read-only registered client would then get `invalid_scope` from `exchange()`.
    - **Mitigation**: The challenge scope stays `library:read`, the docs tell clients to omit `scope` or request only granted scopes, and `exchange()` behaviour stays documented.
- **Large note bodies**: Bodies over the 64 KB JSON cap fail with HTTP 413, not a tool error.
    - **Mitigation**: Document the limit in the MCP docs.
</details>

<details>
<summary>Quality Risks</summary>

- **Exact-string UI and metadata tests**: Existing tests assert exact copy and metadata.
    - **Mitigation**: Update the assertions in the same change. Do not loosen the assertions.
</details>

## Success Criteria

### Primary Success Criteria

1. Both discovery documents list `library:read`, `notes:write` and `notebooks:write` in `scopes_supported`, on loopback and non-loopback listeners. The challenge still has `scope="library:read"`.
2. A registered client with Read, Write notes and Manage notebooks on a subtree gets a token with all three scopes when it omits `scope`. `tools/list` then returns the read tools, `read_notebook` and the eight write tools.
3. With that token, every write tool succeeds inside the subtree and fails with a tool error outside it. A wrong `revision` fails with `stale_revision`.
4. A token without `notes:write` (or `notebooks:write`) does not list the note (or notebook) write tools, and a direct call returns a tool error.
5. An Approve-flow token, including one requested with all three scopes, has scope `library:read` and lists only read tools.
6. MCP writes appear in "Recent API activity".
7. The REST write behaviour and its existing tests are unchanged.
8. The README, `docs/api/README.md`, `docs/api/connect-mcp.md` and the API Server page state which grants take effect over MCP.
9. The targeted ctest suites pass.

## Self Validation

1. Run `cmake --build --preset dev`, then `ctest --preset dev -R 'faristol.headless-api-(server|create)'` and the QML configure test (`ctest --preset dev -R configure`). Confirm that all pass.
2. Start the app with a disposable Joplin profile (or the loopback fixture) and enable the MCP server on a non-loopback or test listener. With `curl`:
   - Fetch both `.well-known` documents and confirm `scopes_supported` lists all three scopes.
   - Send an unauthenticated `POST /mcp` and confirm the challenge has `scope="library:read"`.
3. Register a client with all three grants on a subtree. Request a token at `/oauth/token` with `grant_type=client_credentials`, `resource=<origin>/mcp` and no scope, and confirm the scope string. Call `tools/list` with `curl` and confirm that 13 tools are listed with the expected annotations.
4. With `curl`, call `create_note` inside the subtree, then `read_note` to get `revision`, then `update_note`, `move_note` and `trash_note`. Repeat for the notebook tools with `read_notebook`. Confirm each result. Then call `create_note` with a `notebookId` outside the subtree and confirm `isError: true`.
5. Register a read-only client. Confirm that its `tools/list` has only the read tools and that a direct `tools/call` to `create_note` returns `isError: true`.
6. On loopback, run the Approve flow with `scope=library:read notes:write notebooks:write`. Confirm that the token response scope is `library:read` and that `tools/list` has only read tools.
7. Take a screenshot of the API Server page, with the MCP card and the grant dialog, and confirm the new copy renders with theme colors.
8. Open "Recent API activity" and confirm that the MCP writes from step 4 are listed.

## Documentation

This plan updates documentation:

- `README.md` MCP section (heading and description).
- `docs/api/README.md` MCP sections: challenge, Approve flow, registered clients, discovery, tool tables, scope model, revisions and idempotency over MCP, and the 64 KB body limit.
- `docs/api/connect-mcp.md` scope example and client-credentials section.
- `src/ApiServerPage.qml` user-facing copy.

`AGENTS.md` needs no change, because this work adds no new build, test or commit convention. `docs/api/openapi.yaml` covers REST only and stays unchanged.

## Resource Requirements

### Development Skills

- C++20 and Qt 6 (QtHttpServer, QFuture continuations, QPointer lifetimes).
- OAuth 2.0 scope semantics (RFC 6749 §3.3, RFC 9728 protected-resource metadata) and the MCP authorization and tools specifications (`2026-07-28`).
- QML and Kirigami for the copy changes and the QML test.

### Technical Infrastructure

- The CMake `dev` preset, `ctest` and the existing headless API server test fixtures (sync folder and `tests/clipperfixture.h`).
- A disposable Joplin profile, and `curl` for manual validation.

## Integration Strategy

The write core sits between the existing REST handlers and `FaristolApiAccess`, so both transports share the write queue, journal, recovery and idempotency cache. MCP tokens stay bound to the `/mcp` audience and REST tokens to `/v1`. This plan does not change audience separation.

## Notes

- Restore and attachment tools are out of scope. A later change can add restore tools on the same core.
- Commits follow Conventional Commits without co-author trailers or AI attribution, per `AGENTS.md`.

## Task Dependencies

```mermaid
graph TD
    001[Task 1: Discovery and Approve-flow scopes]
    002[Task 2: Transport-neutral write core] --> 003[Task 3: MCP write tools, read_notebook, revisions]
    001 --> 004[Task 4: MCP write tests]
    003 --> 004
    003 --> 005[Task 5: Docs and API Server page copy]
```

## Execution Blueprint

**Validation Gates:**
- Reference: `/config/hooks/POST_PHASE.md`

### ✅ Phase 1: Scopes and write core
**Parallel Tasks:**
- ✔️ Task 1: Advertise all scopes in discovery and widen Approve-flow scope parsing
- ✔️ Task 2: Split REST item and trash writes into an HTTP parse step and a transport-neutral core

### ✅ Phase 2: MCP tools
**Parallel Tasks:**
- ✔️ Task 3: Add scope-filtered MCP write tools, read_notebook and revisions (depends on: 2)

### ✅ Phase 3: Tests and documentation
**Parallel Tasks:**
- ✔️ Task 4: Test MCP tool filtering and write enforcement on both backends (depends on: 1, 3)
- ✔️ Task 5: Document which grants apply over MCP in the docs and the API Server page (depends on: 3)

### Post-phase Actions

### Execution Summary
- Total Phases: 3
- Total Tasks: 5

## Execution Summary

**Status**: ✅ Completed Successfully
**Completed Date**: 2026-12-07

### Results
- Discovery (`/.well-known/oauth-protected-resource/mcp` and both branches of `/.well-known/oauth-authorization-server`) lists `library:read`, `notes:write` and `notebooks:write`. The challenge keeps `scope="library:read"`. `authorize()` accepts any known scope set that contains `library:read` and issues `library:read` only. `FaristolClientCredentials::exchange` is unchanged.
- `mutateItem` and `mutateTrash` are thin HTTP adapters over `writeItem` and `writeTrash`, which take no `QHttpServerRequest`. REST tests pass with no assertion changes.
- `/mcp` has `read_notebook` and eight write tools. `tools/list` returns 5, 9, 9 or 13 tools for read-only, notes, notebooks or both grants. `tools/call` refuses a write tool without the grant with `insufficient_scope: ...` and otherwise runs the REST write core with the same `FaristolApiAccess`, so the subtree checks, idempotency cache, conditional writes, error codes and mutation sink are shared. Tool errors read `<code>: <message>`. `read_note` and `read_notebook` return `revision` (the REST ETag with its quotes). Write tools take an optional `idempotencyKey` (a UUID is generated when absent) and run under their own budget: 8 per second, 2 running. Reads keep 32 per second and 8 running.
- Docs (README, `docs/api/README.md`, `docs/api/connect-mcp.md`) and the API Server page say that registered clients get the write tools their grants allow and that the Approve flow is read-only. `tests/tst_configure.qml` asserts the new strings.
- Evidence (fresh runs after the last change): `cmake --build --preset dev` exits 0 with no warnings in changed files; `ctest --preset dev -R 'faristol\.(headless-api-(server|create)|configure)$'` passes 3 of 3; `clang-format --dry-run --Werror` over `src` and `tests` C++ exits 0; `all_qmllint` exits 0.
- Self Validation: steps 2–6 and 8 run as integration tests against a real HTTPS listener: discovery scopes, the challenge, a registered writer token with no `scope` (scope `library:read notes:write notebooks:write`, 13 tools), all write tools on both fixtures, refusals outside the subtree and without scope, `stale_revision`, Approve-flow tokens with all three scopes (5 tools), and mutation-sink records under the MCP client ID. Step 7: offscreen harness screenshots of the API Server page (MCP off card) and the Create client dialog show the new copy in theme colors.

### Noteworthy Events
- The plan had no tasks; they were generated at the start of execution (5 tasks, 3 phases). Task routing reported `no-config`.
- The host has no system Qt6HttpServer or OpenSSL headers. The build used the local SDK and OpenSSL headers from an earlier session through extra CMake cache arguments, as in plans 1 and 2. ctest also needs `LD_LIBRARY_PATH` set to that SDK's library directory.
- Phase 1 tasks ran in parallel in one worktree. Builds were serialized with `flock` on one lock file.
- The write core refuses clients whose ID is not 32 hex characters. MCP test fixtures with write grants use 32-hex IDs.
- `update_note` has no top-level `anyOf` in its input schema, because some MCP clients refuse such schemas. The server refuses a call with neither `title` nor `body`.
- The task 2 refactor caused a `-Wmissing-field-initializers` warning. Fixed with default member initializers before the phase 2 commit.
- The screenshot of the MCP card on a network address came out blank, because the stand-in page has no window in the harness. `tst_configure.qml` asserts that text exactly.
- Code review gate result: {"kind":"skipped","reason":"review-disabled","detail":"Code review is disabled. Set code_review.enabled to true in config/config.yaml or select Enable code review in Customize to opt in.","action":"continue","codeReview":"Skipped; Code review is disabled. Set code_review.enabled to true in config/config.yaml or select Enable code review in Customize to opt in."}. No findings to act on.

### Necessary follow-ups
- Restore and attachment tools are not available over MCP (out of scope).
- No real MCP SDK client was run against the write tools; coverage is the Qt integration tests.
