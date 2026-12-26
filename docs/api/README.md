# Faristol Automation API v1

The [OpenAPI document](openapi.yaml) defines the HTTP interface. These rules apply to both the file-system sync target and Joplin Desktop's Web Clipper. Use the HTTPS URL and public certificate from Faristol's connection settings export.

Copy the `skills/faristol-api` directory to a skill location supported by your runner. Keep its references and scripts with it. The skill uses your runner's secret lookup, and its walkthrough covers the API on a disposable sync folder. [Faristol API skill](../../skills/faristol-api/SKILL.md)

## Connect to Faristol

The connection export is a JSON object with `url` for the HTTPS origin and `certificate` for the PEM-encoded public certificate. Use the exported certificate as the trust store for the Faristol connection and verify the host in the exported URL. Store the client secret separately.

A runner that cannot keep the export file can use environment variables instead. Set `FARISTOL_URL`, or set `FARISTOL_HOST` with `FARISTOL_PORT`. Set `FARISTOL_CA_CERT_FILE` to a PEM file with exactly one certificate from the export. Setting `FARISTOL_URL` with `FARISTOL_HOST` or `FARISTOL_PORT` is an error. The skill's Python client reads these variables when you pass `None` as the export path. An explicit export path wins over the variables. The client trusts only that certificate, and the certificate matches the IP address, not `localhost`. `FARISTOL_CA_CERT_FILE` can point at the same file as `NODE_EXTRA_CA_CERTS`. Details are in [connect with environment variables](../../skills/faristol-api/references/connection.md#use-environment-variables).

Faristol keeps the same certificate across restarts at the same address. If the URL or certificate changes, export the settings again and update the changed values in each agent. When Faristol reports a certificate error, resolve the identity storage problem before starting the listener and exporting its settings again.

## Connect a local MCP client

1. Open a library in Faristol. Go to **Configure Faristol → API Server**, then choose **Use current library**.
2. Keep the listener on a loopback address, such as the default `127.0.0.1`, and choose **Start**. Faristol remembers the started listener. **Stop** turns the restart at launch off. The Approve flow in step 5 works only on loopback addresses, because its built-in client has no secret. To connect from another computer, use a [registered client](#registered-clients-on-any-address) instead. A registered client can [sign in with approval in this window](#sign-in-as-a-registered-client) on any address.
3. Turn on **Enable MCP Server**. It is off on a fresh setup. When the status reads **MCP endpoint available**, use **Copy MCP URL** and **Export connection settings…**. The copied URL ends in `/mcp`. The export contains the HTTPS origin and public certificate. Both can be shared with the client without passing credentials.
4. Configure the client with the copied URL and the exported certificate. Use the exact host and port Faristol shows and keep TLS certificate and hostname verification enabled. Follow the [MCP Python SDK 2.3.0 example](connect-mcp.md#connect-with-the-mcp-python-sdk) for a compatible client setup.
5. When the client connects, Faristol asks for local approval. Approve only a connection you started. Choose the notebook the client may search and read, including its subnotebooks, then select **Allow read access**.

If the window is hidden in background mode, the approval request brings it back and Faristol shows the notification **Faristol: MCP approval needed**. The request still times out after 90 seconds. Keep Faristol and its API listener running while the client is connected. Turn off **Enable MCP Server** to end all MCP approvals while keeping REST available. While it is off, `/mcp` returns 404 for every client, registered clients included. Stopping the listener, quitting Faristol or switching libraries also ends MCP approvals. After a library switch, select the new library and start the listener before approving access again. Faristol restarts a started listener at the next launch if the same library opens first and the stored address is still local. See [Restart at launch](connection-setup.md#restart-at-launch). If the listener does not restart, the API Server page shows the reason.

### MCP transport and authorization

Faristol serves MCP at `/mcp` on its existing HTTPS listener, on every listen address. While **Enable MCP Server** is off, `/mcp` and its discovery metadata return 404. The route checks `Host` against the listener's authority. When a client sends `Origin`, it must match the listener's HTTPS origin.

Faristol implements Streamable HTTP revision `2026-07-28`. Each POST contains one JSON-RPC 2.0 request and advertises both `application/json` and `text/event-stream` in `Accept`. Send `Mcp-Protocol-Version` and `Mcp-Method` with values matching the request. Put the protocol version and client capabilities in `params._meta` under `io.modelcontextprotocol/protocolVersion` and `io.modelcontextprotocol/clientCapabilities`. [Streamable HTTP](https://modelcontextprotocol.io/specification/2026-07-28/basic/transports/streamable-http) · [Request metadata](https://modelcontextprotocol.io/specification/2026-07-28/basic/index#meta)

`server/discover` returns the supported version, server identity and the tools capability in a JSON response. Each request is independent. GET and DELETE return 405. Faristol ignores legacy session headers and rejects legacy initialization, notifications and request batches. [Discovery](https://modelcontextprotocol.io/specification/2026-07-28/server/discover) · [Versioning](https://modelcontextprotocol.io/specification/2026-07-28/basic/versioning)

Faristol answers an unauthenticated MCP request with HTTP 401 and a Bearer challenge
containing `resource_metadata` and the `library:read` scope. The protected
resource metadata at `/.well-known/oauth-protected-resource/mcp` names the
canonical HTTPS `/mcp` resource. Its `scopes_supported` is
`["library:read","notes:write","notebooks:write"]`. The challenge asks only for
`library:read`, because every MCP token needs it. A client gets an MCP token in
one of three ways:

- The [Approve flow on loopback](#approve-flow-on-loopback) uses the built-in
  public client. It gives read access only.
- A [registered client signs in](#sign-in-as-a-registered-client) with the
  authorization code flow on any address. The owner approves each sign-in in
  the Faristol window.
- A [registered client uses client credentials](#registered-clients-on-any-address)
  on any address, with no prompt.

A registered client gets the write tools that its grants allow, whichever of
the two flows it uses.
[MCP authorization](https://modelcontextprotocol.io/specification/2026-07-28/basic/authorization)

#### Authorization server metadata

Every listener that serves MCP publishes OAuth discovery at
`/.well-known/oauth-authorization-server`. `<origin>` is the `url` from the
connection export.

| Field | Value |
| --- | --- |
| `issuer` | `<origin>` |
| `authorization_endpoint` | `<origin>/mcp/oauth/authorize` |
| `token_endpoint` | `<origin>/mcp/oauth/token` |
| `scopes_supported` | `["library:read","notes:write","notebooks:write"]` |
| `response_types_supported` | `["code"]` |
| `grant_types_supported` | `["authorization_code","client_credentials","refresh_token"]` |
| `code_challenge_methods_supported` | `["S256"]` |
| `authorization_response_iss_parameter_supported` | `true` |
| `token_endpoint_auth_methods_supported` | `["none","client_secret_basic"]` on a loopback address. `["client_secret_basic"]` on other addresses. |

`/mcp/oauth/token` accepts these requests:

- `grant_type=authorization_code` with HTTP Basic client authentication
  (`client_secret_basic`) for a registered client, on any address.
- `grant_type=authorization_code` with no client authentication for the
  built-in public client, on a loopback address only.
- `grant_type=client_credentials`, with the same form and rules as
  `POST /oauth/token`. Send `resource=<origin>/mcp` to get an MCP token.
- `grant_type=refresh_token`, with the same client authentication as the
  authorization code exchange that issued the refresh token. See
  [Refresh tokens](#refresh-tokens).

Faristol does not accept `client_secret_post`. A token request with a
`client_secret` form field returns `400` with `{"error":"invalid_request"}`.

#### Approve flow on loopback

On a loopback address, Faristol provides one built-in public client registration
with ID `faristol-local-client` and exact redirect URI
`http://127.0.0.1:49152/callback`. Use authorization code flow,
`token_endpoint_auth_method=none`, PKCE with `S256` and the `library:read`
scope. Use the exact advertised resource in both OAuth requests.

The Approve flow is read-only. Faristol also accepts no `scope`, or a `scope`
that contains `library:read` and other scopes from `scopes_supported`, but it
issues `library:read` only. The token response's `scope` is `library:read`, and
`tools/list` shows only the read tools. A `scope` without `library:read`, or
with an unknown scope, returns `invalid_scope`.

The built-in client works only on loopback addresses. It has no secret, so the
Approve prompt in Faristol is the only check. On a network address, any peer
could start the flow and make Faristol show the prompt. If the owner approved,
Faristol would send the authorization code to that peer. On other addresses,
`/mcp/oauth/authorize` rejects the built-in client with `400` and
`{"error":"invalid_request"}`, and `/mcp/oauth/token` rejects it with
`invalid_client`.

A pending approval times out after 90 seconds. An authorization code is valid
for one exchange within two minutes. Access tokens expire after 15 minutes.
The code exchange also returns a `refresh_token`. Use it as described in
[Refresh tokens](#refresh-tokens). Start a new authorization flow when the
session ends. Approve-flow tokens work only on `/mcp`.

#### Registered clients on any address

A registered client can use MCP on every listen address, loopback included.
Create the client under **Registered clients** as described in
[Register the agent and choose its access](connection-setup.md#register-the-agent-and-choose-its-access).
The client needs a notebook grant. Turn on **Enable MCP Server**. It is off on a
fresh setup, and while it is off `/mcp` returns 404.

A registered client gets an MCP token in one of two ways. MCP clients that
support only the authorization code flow, such as Claude Code, use
[Sign in as a registered client](#sign-in-as-a-registered-client). Scripts can
use client credentials:

1. Send the client ID and secret with HTTP Basic to `POST /oauth/token`. Send the
   form fields `grant_type=client_credentials` and `resource=<origin>/mcp`.
   `<origin>` is the `url` from the connection export, for example
   `https://192.0.2.10:8443`. Use the `resource` value exactly as shown: the listener's
   `/mcp` URL. Faristol parses it and compares it with that URL. Any other URL
   returns `400` with `{"error":"invalid_target"}`.
   Omit `scope` to get every scope the registration grants. If you send
   `scope`, include `library:read` and only scopes that the registration grants.
   A scope that the registration does not grant returns `400` with
   `{"error":"invalid_scope"}`. Some MCP SDKs request every value in
   `scopes_supported`. Configure such a client to omit `scope` or to send only
   the granted scopes.
2. Send the returned token as `Authorization: Bearer <token>` on each `/mcp` request.

Faristol shows no Approve prompt for client credentials. The MCP tools use the
notebook grant stored with the registration. `tools/list` shows the read tools,
the note write tools when the token has `notes:write`, and the notebook write
tools when the token has `notebooks:write`. See [MCP write tools](#mcp-write-tools).
The token works only on `/mcp`, and REST returns 401 for it. A plain REST token, requested without `resource`, gets
401 on `/mcp`. Token lifetime, throttling, secret rotation and revocation follow
the [REST rules](#authentication-and-library-access).
See [Connect with client credentials](connect-mcp.md#connect-with-client-credentials) for an example.

#### Sign in as a registered client

A registered client can sign in with the authorization code flow and PKCE on
every listen address. The client authenticates at the token endpoint with its
client ID and secret. The owner approves each sign-in in the Faristol window.
See [Connect Claude Code](connect-mcp.md#connect-claude-code-or-another-authorization-code-client)
for the client setup.

1. The client opens `<origin>/mcp/oauth/authorize` in a browser. The query has
   `response_type=code`, `client_id`, `redirect_uri`, `state`, a 43-character
   `code_challenge` with `code_challenge_method=S256`, `resource=<origin>/mcp`
   and an optional `scope`.
2. Faristol shows an approval prompt in its window. The browser waits for the
   answer.
3. After approval, Faristol redirects the browser with `303 See Other` to
   `redirect_uri` with `code`, `state` and `iss`.
4. The client sends `POST <origin>/mcp/oauth/token` with HTTP Basic
   authentication (client ID and secret) and the form fields
   `grant_type=authorization_code`, `code`, `code_verifier`, the same
   `redirect_uri` and `resource=<origin>/mcp`. A `client_id` form field is
   optional. If present, it must equal the client ID in the Basic credentials.
5. The client sends the returned token as `Authorization: Bearer <token>` on
   each `/mcp` request.

`redirect_uri` must be an `http` loopback callback. The host must be
`127.0.0.1`, `[::1]` or `localhost`. The URI must have an explicit port and a
path. Faristol accepts any port. The URI must not have user information, a
query or a fragment. Faristol does not store redirect URIs with a registration. An unknown
client ID, a client without a notebook grant, or a bad redirect URI gets `400`
with `{"error":"invalid_request"}`. Faristol does not redirect in these cases.

The approval prompt shows the client name and the client ID. It also shows the
notebook grant and write access stored with the registration, and the network
address that sent the authorization request. That address is the computer that runs the
browser. Choose **Approve** or **Deny**. Approve only a sign-in that you or a
person you trust started. The prompt has no notebook choice. The token uses the
grant stored with the registration.

Faristol shows one prompt at a time. While a prompt is open, Faristol
redirects a new authorization request with `error=temporarily_unavailable`. If
the owner chooses **Deny** or does not answer within 90 seconds, Faristol
redirects with `error=access_denied`. Faristol also redirects with
`error=access_denied` when someone rotates the secret, revokes the client, or
moves its grant to another library while the prompt is open.

The requested `scope` works differently from client credentials:

- Omit `scope`, or send `library:read` alone, to get every scope that the
  registration grants.
- Any other `scope` must include `library:read`, and each value must be in
  `scopes_supported`. If not, the authorization request gets `400` with
  `{"error":"invalid_scope"}`.
- Faristol keeps a requested write scope only when the registration grants it.
  It removes a write scope that the registration does not grant and returns no
  error.

With client credentials, a scope that the registration does not grant returns
`invalid_scope`. The authorization code flow removes it instead, because MCP
clients can request only the `library:read` scope from the challenge, or
every value in `scopes_supported`. The token response's `scope` lists the
scopes that the token got.

An authorization code is valid for one exchange within two minutes. It is
bound to the client ID, the redirect URI, the PKCE challenge and the client's
current secret. If someone rotates the secret, removes the grant, or moves the
grant to another library between approval and exchange, an exchange with the
new secret returns `400` with `{"error":"invalid_grant"}`. An exchange with the
old secret, or for a revoked client, fails client authentication with `401`
and `{"error":"invalid_client"}`.

The token is the same kind of token that client credentials issue with
`resource=<origin>/mcp`. It is valid for 900 seconds (15 minutes) and works
only on `/mcp`. A secret rotation, a revocation, or a grant that is removed,
reduced or moved to another library takes effect on the next request.
The code exchange also returns a `refresh_token`. Use it as described in
[Refresh tokens](#refresh-tokens). Start a new sign-in when the session ends.

Authorization requests for registered clients and token requests with HTTP
Basic share the rate limit of the client credentials token endpoint. The limit
is 10 requests per peer address and 120 requests in total in each 60-second
window.
Over the limit, Faristol returns `429` with `{"error":"rate_limited"}` and
`Retry-After`. The Approve flow of the built-in client has no rate limit.

The browser that opens the authorization URL and the MCP client both connect
to Faristol over HTTPS. Both must trust the certificate from the connection
export. See [Trust the certificate](connect-mcp.md#trust-the-certificate).

#### Refresh tokens

Every authorization code exchange returns a `refresh_token` next to the access
token. This covers the built-in public client and registered clients. Client
credentials responses have no refresh token.

Send `grant_type=refresh_token` and `refresh_token=<value>` to
`POST /mcp/oauth/token`:

- A registered client authenticates with HTTP Basic (`client_secret_basic`).
  The request shares the rate limit of registered-client token requests: 10
  requests per peer address and 120 in total in each 60-second window.
- The built-in public client sends `client_id=faristol-local-client` with no
  client authentication, on a loopback address only. It has no rate limit.
- `resource` is optional. If you send it, it must be the listener's `/mcp` URL.
- `scope` is optional. Without it, the new access token gets the approved
  scope. If you send it, each value must be in the approved scope, and the
  token gets exactly the scopes that you list. `library:read` alone gives a
  read-only token, unlike in an authorization request. The next refresh
  without `scope` gets the approved scope again. A refresh never widens the
  scope. The Approve flow stays read-only.

Each refresh returns a new refresh token and a new access token. The access
token is valid for 15 minutes, but never after the 30-day limit of its family.
Near that limit, `expires_in` is less than 900. The new access token replaces
the previous one of the session.
The previous access token stops working. The previous refresh token is consumed.
Store the new refresh token and discard the old one.

Faristol treats a consumed refresh token that comes back as a replay. It ends
the whole session, which is the refresh token family, and revokes the access
token of that family. The request returns `invalid_grant`. The client must sign
in again. For replay detection, Faristol remembers the most recent 4096 consumed
refresh tokens of each family. An older consumed refresh token gets
`invalid_grant` like an unknown token, and the family continues.

A family also ends when:

- 30 days pass after the approval. Its access token stops working at the same
  time.
- 24 hours pass after its last use.
- A new sign-in needs a slot and 32 families already exist. Faristol keeps at
  most 32 families and ends the one with the oldest last use.
- Someone rotates the client secret, removes the grant, or moves the grant to
  another library. The next refresh returns `invalid_grant`. If someone only
  reduces the grant in the same library, the refresh succeeds, and the token
  keeps only the access that the grant still allows.
- Someone revokes the registered client. The next refresh fails client
  authentication with `401 invalid_client`.

A secret rotation, a grant removal, a library move or a revocation ends the
family for good. Restoring the grant or moving it back before the next refresh
does not bring the family back.

Faristol keeps refresh tokens in memory only. An app restart, a server stop,
turning **Enable MCP Server** off, and a switch to another library end every
session. The client must sign in again with a new approval. To revoke the
built-in public client, turn MCP off.

`POST /oauth/token` still rejects refresh requests. A form with only
`grant_type=refresh_token` returns `400` with
`{"error":"unsupported_grant_type"}`. A form that also has a `refresh_token`
field returns `400` with `{"error":"invalid_request"}`, because that endpoint
accepts no `refresh_token` field. The client credentials metadata lists only
`client_credentials`.

#### MCP token errors

The authorization endpoint answers with a JSON error body when it cannot
accept the client or the request. After it accepts the client and the
redirect URI, it reports the result of the prompt through a redirect to
`redirect_uri`.

| Endpoint | Response | Cause |
| --- | --- | --- |
| Authorize | `400 invalid_request` | Unknown client ID, client without a notebook grant, bad redirect URI, or a missing or invalid parameter. The built-in client on a network address. |
| Authorize | `400 invalid_target` | `resource` is not the listener's `/mcp` URL. |
| Authorize | `400 invalid_scope` | `scope` lacks `library:read` or has an unknown scope. |
| Authorize | `429 rate_limited` | Too many requests for registered clients from this peer or in total. Wait for `Retry-After`. |
| Authorize | Redirect with `error=access_denied` | The owner denied, the prompt timed out after 90 seconds, or the registration changed while the prompt was open. |
| Authorize | Redirect with `error=temporarily_unavailable` | Another prompt is open, or too many approvals are outstanding. |
| Token | `400 invalid_request` | Bad form or content type, or a `client_secret` form field. |
| Token | `400 unsupported_grant_type` | A grant other than `authorization_code`, `client_credentials` or `refresh_token`. |
| Token | `401 invalid_client` | Wrong or rotated secret, unknown or revoked client, malformed Basic credentials, or a `client_id` form field that differs from the Basic client ID. The response has `WWW-Authenticate: Basic realm="Faristol"`. |
| Token | `400 invalid_client` | No client authentication, and the client is not the built-in client on a loopback address. |
| Token | `400 invalid_target` | `resource` is not the listener's `/mcp` URL. |
| Token | `400 invalid_scope` | A refresh request asks for a `scope` outside the approved scope. |
| Token | `400 invalid_grant` | A refresh token that is unknown, expired, consumed, or from another client. Replaying a consumed refresh token also revokes its family. Also returned when someone rotated the secret, or removed the grant or moved it to another library, since approval. |
| Token | `400 invalid_grant` | The code is unknown, expired or already used, belongs to another client, or does not match `redirect_uri` or `code_verifier`. Also returned when someone rotated the secret, or removed the grant or moved it to another library, since approval. |
| Token | `429 rate_limited` | Too many Basic-authenticated requests from this peer or in total. Wait for `Retry-After`. |
| Token | `503 temporarily_unavailable` | Faristol cannot read the client registry. Retry after `Retry-After`. |

### MCP read tools

Fetch the tool names and schemas with `tools/list`. On `tools/call`, set
`Mcp-Name` to the tool name in `params.name`. The tools return a structured
result with the same stable item IDs, path projections and readable content as
Faristol's REST reads. [MCP tools](https://modelcontextprotocol.io/specification/2026-07-28/server/tools)

| Tool | Arguments | Result |
| --- | --- | --- |
| `list_notebooks` | Optional `limit` and `cursor` | Page of notebooks at the root of the grant |
| `list_notebook_contents` | `notebookId`, optional `limit` and `cursor` | Page of immediate child notebooks and notes |
| `read_note` | `noteId` | Note metadata, scoped notebook path, body and `revision` |
| `read_notebook` | `notebookId` | Notebook metadata, scoped path and `revision` |
| `search_library` | `query`, optional `field`, `limit` and `cursor` | Page of hits with matched fields and readable body excerpts |
| `list_attachments` | `noteId`, optional `limit` and `cursor` | Page of the attachments that the note links |
| `read_attachment` | `noteId`, `resourceId` | The attachment record, and the image or a download ticket. See [MCP attachment transfers](#mcp-attachment-transfers) |

Pages default to 50 items and accept limits from 1 to 100. If `nextCursor` is a
string, pass it as `cursor` with the same arguments on the next call. A null
`nextCursor` ends the list. Cursors are tied to the approval or registered
client, the library, the grant and the tool call. Item paths stop at the granted
notebook. For search, use `all`, `notebookTitle`, `noteTitle` or `noteBody` as `field`. The default is `all`.
A valid tool call that cannot read the requested item returns a tool error with
`isError` set to true.

### MCP write tools

Only registered clients get write tools. `tools/list` shows a write tool only
when the token has its scope. A call to a write tool without that scope returns
the tool error `insufficient_scope: The token does not grant this tool.` Each
write tool runs the same checks as its REST operation: the notebook grant, the
write queue, conditional writes and idempotency.

| Tool | Scope | Arguments | REST operation |
| --- | --- | --- | --- |
| `create_note` | `notes:write` | `title`, `notebookId`, `body` | `POST /v1/notes` |
| `update_note` | `notes:write` | `noteId`, `revision`, at least one of `title` and `body` | `PATCH /v1/notes/{noteId}` |
| `move_note` | `notes:write` | `noteId`, `revision`, `notebookId` | `PATCH /v1/notes/{noteId}` with `notebookId` |
| `trash_note` | `notes:write` | `noteId`, `revision` | `POST /v1/notes/{noteId}/trash` |
| `create_attachment_upload` | `notes:write` | `noteId`, `revision`, `filename`, `mediaType`, `size` | `POST /v1/notes/{noteId}/attachments`, through `PUT /transfers/upload` |
| `unlink_attachment` | `notes:write` | `noteId`, `resourceId`, `revision` | `DELETE /v1/notes/{noteId}/attachments/{resourceId}` |
| `create_notebook` | `notebooks:write` | `title`, `parentId` (an ID, or `null` for the library root) | `POST /v1/notebooks` |
| `rename_notebook` | `notebooks:write` | `notebookId`, `revision`, `title` | `PATCH /v1/notebooks/{notebookId}` with `title` |
| `move_notebook` | `notebooks:write` | `notebookId`, `revision`, `parentId` (an ID, or `null` for the library root) | `PATCH /v1/notebooks/{notebookId}` with `parentId` |
| `trash_notebook` | `notebooks:write` | `notebookId`, `revision` | `POST /v1/notebooks/{notebookId}/trash` |

Every write tool also accepts an optional `idempotencyKey`. The tools for
restore is not available over MCP. Use the REST API for it.

The update, move, rename and trash tools require `revision`. Get it from
`read_note` or `read_notebook`. It is the REST `ETag` string with its double
quotes included. Send it unchanged. A stale revision returns a tool error that
starts with `stale_revision:`. Read the item again before you retry. Each
write tool returns the new `revision`. The note tools return the note with its
body. The notebook tools return the notebook. The trash tools return `kind`,
`id`, `state`, `parentId` and `changedCount`.

`idempotencyKey` uses the same format as the REST `Idempotency-Key`. When you
send no key, Faristol makes a new key for each call, and a retry is a new write.
To retry safely after `write_unconfirmed` or `operation_in_progress`, send the
same call with the same `idempotencyKey`. The [REST retry rules](#conditional-writes-and-retries)
apply.

A failed write returns a tool error with `isError` set to true. Its text is
`<code>: <message>`, with the codes from [Error codes](#error-codes), for example
`permission_denied: The client cannot write to this item.` The Web Clipper
backend refuses `trash_notebook` with `permission_denied`, as it refuses REST
notebook trash. See [Trash and restore](#trash-and-restore).

Faristol admits up to 8 write tool calls per second, with at most 2 running at
the same time. Read tool calls have a separate budget of 32 per second, with at
most 8 running at the same time. A call over the budget returns the tool error
`The library is busy. Retry shortly.`

`/mcp` refuses a request body larger than 65,536 bytes (64 KB) with HTTP 413,
before any tool runs. The limit applies to the full JSON-RPC request, so a note
`body` must be smaller after JSON encoding. Use the REST API for larger notes.

### MCP attachment transfers

`list_attachments` and `read_attachment` need only `library:read`, so every
registered client and every approved client can call them. `list_attachments`
returns the REST attachment records. A record has `id`, `title`, `mediaType`,
`sizeBytes` and `downloadPath`. `read_attachment` returns the same record.

A call to `read_attachment` for a PNG, JPEG, GIF or WebP image of 1 to
1,048,576 bytes (1 MiB) also returns an MCP image content block with the image.
For any other file, the result adds `downloadUrl`, `ticket`, `ticketHeader` and
`expiresAt`. Send `GET` to `downloadUrl` with the ticket in the header that
`ticketHeader` names.

`create_attachment_upload` needs `notes:write`. Its arguments are `noteId`,
`revision`, `filename`, `mediaType` and `size`, and an optional
`idempotencyKey`. `size` is the largest body that the upload accepts. It can be
from 1 to 33,554,432 bytes. A larger `size` returns `attachment_too_large`. The
result has `uploadUrl`, `method` (always `PUT`), `ticket`, `ticketHeader`,
`expiresAt` and `idempotencyKey`. Send the raw file bytes with `PUT` to
`uploadUrl`, with the ticket in the header that `ticketHeader` names. The body
is the file itself, not a multipart form.

A transfer ticket is a bearer secret for one transfer:

- It lives for 5 minutes and works once. Any presentation uses it up, including
  a request that Faristol then refuses.
- Send it only in the `Faristol-Transfer-Ticket` header. Never put it in
  `Authorization` or in the URL. Send one ticket per request. A request with
  more than one ticket is refused and uses up each of them.
- Revoking a registered client or changing its grant in any way ends its open
  tickets.
- `/transfers/*` accepts no bearer token. `/mcp` and `/v1` ignore tickets.
- Tickets do not survive a listener restart. Turning **Enable MCP Server** off
  drops every ticket.
- Transfer requests do not count against the MCP read and write budgets.

`PUT /transfers/upload` returns these responses:

| Status | Code | Meaning |
| --- | --- | --- |
| 201 | | The attachment record, with the same body and headers as the REST upload, including `Location` and `Faristol-Note-ETag`. |
| 403 | `invalid_ticket` | The ticket is missing, unknown, used, expired, revoked, or for a download. |
| 404 | `not_found` | The note is absent or not visible. |
| 409 | `idempotency_key_reused` | The key saved a different upload. |
| 411 | `length_required` | The request has neither `Content-Length` nor chunked encoding. |
| 412 | `stale_revision` | The note changed after the ticket was issued. |
| 413 | `attachment_too_large` | The body is larger than `size`. |

Faristol answers `Expect: 100-continue` with `100 Continue` only after the
ticket passes. A refused upload gets its final response instead.

`GET /transfers/download` streams the file with the headers of the REST
download. It returns `403 invalid_ticket` for a bad ticket and `404 not_found`
when the note no longer links the file.

If a `PUT` response is lost, do not reuse the ticket. Call
`create_attachment_upload` again with the same `idempotencyKey` and the original
arguments. Send the same bytes with the new ticket. Faristol replays the saved
`201`. Different bytes return `409 idempotency_key_reused`.

## Authentication and library access

Send the registered client ID and secret using HTTP Basic to `POST /oauth/token` with the form field `grant_type=client_credentials`. Send the returned opaque token as `Authorization: Bearer <token>` on v1 requests. Tokens expire after 900 seconds. Obtain a fresh token with the client credentials. Secret rotation invalidates the old secret and that client's tokens. Revocation applies on the next request. Restarting Faristol clears access tokens and preserves client registrations. The token endpoint rate-limits attempts and returns `429 rate_limited` with `Retry-After` when throttled. [OAuth 2.0 client authentication and client credentials](https://www.rfc-editor.org/rfc/rfc6749.html#section-4.4)

The token form accepts only `grant_type`, `scope` and `resource`. Any other field returns `400 invalid_request`. Omit `resource` to get a REST token. Set `resource` to the listener's `/mcp` URL, such as `https://192.0.2.10:8443/mcp`, to get an [MCP token](#registered-clients-on-any-address). Faristol parses the value, compares it with that URL and returns `400` with `{"error":"invalid_target"}` for any other URL. An MCP token gets `401 invalid_token` on v1 requests, and a REST token gets 401 on `/mcp`. [OAuth 2.0 resource indicators](https://www.rfc-editor.org/rfc/rfc8707.html)

Every v1 operation requires `library:read`. New registrations grant read access in a selected subtree. `notes:write` adds note and attachment mutations. `notebooks:write` adds notebook mutations, including changing the trash state of a notebook and its contents. A notebook trash or restore does not grant separate edits to descendant notes. The same scopes control the [MCP write tools](#mcp-write-tools) of a registered client. The MCP Approve flow issues `library:read` only. Omit `scope` in the client credentials request to get every scope the registration grants. A requested scope that the registration does not grant returns `400` with `{"error":"invalid_scope"}`. A registered client that signs in with the authorization code flow follows a [different scope rule](#sign-in-as-a-registered-client). Scopes supplement the registration's library, subtree and content permissions. Faristol resolves the active registration and authorization on every request. Serving a different library requires the owner's explicit selection and grants for that library.

Faristol checks the source, destination and all affected descendants before a tree mutation. Creating or moving a notebook at the library root requires a library-wide grant. A scoped client can create or move items under a writable notebook in its grant. Faristol refuses changes to locked, encrypted, shared or unsupported items when the library's rules prevent the change. Every attachment lookup checks for a link in the specified readable note. Wrong-library, out-of-scope and absent item IDs get the same `404 not_found` on direct lookup. A known, visible item with insufficient write permission gets `403 permission_denied`. An invisible descendant can block a requested tree mutation with a generic denial that gives away neither its identity nor its fields.

## Browse and search

List the visible roots with `GET /v1/notebooks`. List a notebook's immediate child notebooks and note summaries with `GET /v1/notebooks/{notebookId}/contents`, then follow child IDs to descend. List every visible live note with `GET /v1/notes`, without walking notebooks. Notes and notebooks have separate direct lookup URLs. Paths show IDs and titles in root-to-leaf order. When an ancestor is outside the grant, the path starts at the first visible notebook and reports `complete: false`. Use IDs to distinguish duplicate titles. A projected root has `parentId: null` even if it has a parent outside the grant.

Listings and search use `limit` and an opaque `nextCursor`. Start with no cursor. Keep the same URL, filters and limit when following it. Results use ascending item ID order, with item kind as the tie-breaker in mixed lists. Cursors are bound to the client, library, grant and query. If the dataset changes during a listing, Faristol may invalidate its cursor with `400 invalid_cursor`. Restart from the first page when a cursor is invalid. The final page returns `nextCursor: null`.

`GET /v1/notes` accepts two optional filters. `updatedSince` keeps notes whose `updatedAt` is at or after the given time. Use RFC 3339 with `Z` or an explicit offset, such as `2026-12-01T00:00:00Z` or `2026-12-01T09:00:00%2B01:00`, and URL-encode a `+`. Faristol compares in milliseconds. `notebookId` keeps notes inside that notebook and its visible descendants. The list stays in ID order, not `updatedAt` order. It lists live visible notes only and cannot report deletions or lost access. Use `GET /v1/trash` for trash. On the Web Clipper backend, a note changed outside Faristol after the last catalog load can be missing from the list.

`GET /v1/search` also accepts `notebookId`. The scope notebook counts as inside its own scope, so its title can be a hit. A `notebookId` that is malformed, missing, in trash or outside the grant returns `404 not_found`. A cursor reused with a different `updatedSince` or `notebookId` returns `400 invalid_cursor`.

Fetch the contract that your Faristol release implements with `GET /v1/openapi.yaml`. It returns `application/yaml` and needs only a valid REST token. Read the raw body, not JSON. An older release returns `404`. Use `docs/api/openapi.yaml` at that release's tag instead.

Search trims leading and trailing whitespace, then looks for a case-insensitive Unicode substring in the selected notebook title, note title or Markdown body. An empty trimmed query is invalid. `field=all` searches all three fields and returns each matching item once. A body match may include a plain-text excerpt of up to 240 characters. Faristol filters permissions before it matches or builds paths and excerpts. Normal browse, search, direct reads and attachment URLs exclude trash, including items under an ancestor in trash. Use `GET /v1/trash` to discover trash entries and their revisions.

## Conditional writes and retries

Save the quoted strong `ETag` from the last read and send it as `If-Match` on edits, moves, trash, restore and attachment changes. Get a trashed item's `etag` from the trash list. Attachment mutations use the note revision. An upload also returns the new note revision in `Faristol-Note-ETag`. A missing condition returns `428 precondition_required`, a wildcard, list or weak condition returns `400 invalid_request`, and a stale condition returns `412 stale_revision`. Read the item again and reconcile the change before submitting a fresh request. A PATCH changes only the supplied fields. IDs, existing links and unrelated fields survive other changes, including moves. A Markdown replacement can intentionally change its links.

Faristol routes desktop and API mutations through one write queue per process. It checks the current state before writing and confirms the result by reading the selected backend before sending success. With a sync folder, Faristol uses its existing preflight, atomic file replacement and readback. A confirmed sync-folder write is available for Joplin to import on its next sync. With Web Clipper, Faristol uses narrow upstream updates and rereads affected items. With Joplin Server, Faristol reads the item, compares it with the expected revision, uploads it and reads it back. While Joplin Server cannot be reached, a write fails with `backend_unavailable`, and Faristol keeps nothing to send later. Joplin can write independently, and neither Web Clipper nor Joplin Server offers a conditional compare-and-swap. Faristol reports a detected stale preflight as `stale_revision` and returns `write_unconfirmed` if it cannot establish the outcome of an attempted write. Faristol reconciles confirmed writes into its notebook tree and search index and keeps open drafts recoverable.

Send an `Idempotency-Key` on every v1 mutation. A UUID is a suitable key. Save the method, URL, payload and original `If-Match` with the key. Faristol binds the key to the client registration and library, and matches the method, route and arguments, condition, and payload. For uploads, the payload comparison uses the file bytes and part metadata, independent of the multipart boundary. A completed retry returns the saved status, body, `Location` and revision headers even if the original `If-Match` is now stale. Authorization is checked before any replay, including access to the saved response and affected items. Every exchange gets a new `X-Request-ID`, which also appears in an error body. Reusing the key for a different mutation returns `409 idempotency_key_reused`.

Faristol stores the key, request fingerprint and planned item IDs before the first backend write. It records confirmed outcomes and terminal failures once admitted, keeps them for 24 hours after completion, and preserves them across restarts. Pending operations keep their records until resolved. A request rejected before admission, such as a missing condition or denied grant, does not reserve the key. A matching request still running returns `409 operation_in_progress`. If a response was lost or Faristol returns `503 write_unconfirmed`, retry the same request and key. After the retention window, inspect the library before attempting another create because the key may now be treated as new.

## Attachments

Pass a single `file` part with a filename to the note's attachment collection. The upload limit is 33,554,432 bytes of file content. Faristol stores the bytes in the Joplin resource format, appends the Joplin Markdown link, and verifies both before returning `201`. Downloads stream as `application/octet-stream` through the note URL with a sanitized filename. The download limit is 33,554,432 bytes for images and 2,147,483,648 bytes for other files. The attachment record includes the original media type. Use bounded buffers for transfers, including size checks while reading the body.

Unlink removes active Markdown links and embeds to that resource in the specified note. Keep the visible label or alt text when present and preserve unrelated Markdown, including literal links inside code. Duplicate occurrences of the same resource in the note are removed together. The resource bytes and any links from other notes remain. A failed upload may leave a resource pending cleanup. Use Faristol's existing ownership and reference checks before deleting bytes created during the failed request. If a link or its absence cannot be verified, retain the resource for recovery.

## Trash and restore

A trash operation preserves item IDs, parent relationships, Markdown and resources. A notebook trash changes the live notebook and its live descendants, including nested notebooks and notes. Entries already in trash keep their original trash state and remain outside the new batch. Faristol records which entries it moved as a batch. A correctly conditioned request to trash an already trashed item succeeds with `changedCount: 0` and keeps its revision and batch.

Faristol requires a complete descendant inventory before trashing a live notebook. Joplin Desktop 3.7.24's Web Clipper can omit locked notes and provides no way to confirm that its inventory is complete. Faristol returns `403 permission_denied` for Clipper notebook trash cascades before sending any writes. Individual note trash and restore and sync-folder notebook trash and restore remain available under the usual preconditions.

A restore with no `parentId` returns the item to its original live parent, or to the library root if the notebook was originally a true root. An explicit `parentId` must resolve to a live, writable notebook. `null` explicitly requests the library root for a notebook and requires a library-wide grant. A missing, trashed or inaccessible original parent produces `422 restore_parent_unavailable` without identifying a hidden parent. A denied but visible destination returns `403 permission_denied`. A destination in the restored subtree returns `422 invalid_move`. Faristol never selects an alternate parent for the caller. A trash entry with a missing or restricted parent is visible only if the item's scope can still be established, for example from its authorized journal history or a library-wide grant.

When Faristol restores a notebook it trashed, it restores the still-trashed members of that batch beneath it and preserves their internal parent IDs. A member previously restored or moved into a separate trash operation stays in its current state. Purged members stay absent. If the remaining batch cannot be restored as a valid tree, return `409 invalid_state` without starting the change. When trash originated outside Faristol and batch membership is unknown, restoring the notebook restores that notebook alone. Clients can list the remaining trash and restore descendants individually, with parents first. A correctly conditioned restore of an already live item succeeds with `changedCount: 0` if no other parent is requested. Use the move operation to change a live item's parent.

Faristol checks recorded members omitted by Clipper's listings by ID. If a member is locked or Faristol cannot confirm that it was purged or left the batch, a new restore returns `403 permission_denied` without exposing member details.

### Interrupted operations

Faristol persists the operation intent and per-item plan before changing the backend. The plan includes the affected IDs and parent links, preflight revisions, desired trash state and enough operation-owned state to recognize a completed step on readback. The trash batch record lasts as long as members may still be restored, independent of the request key's replay window.

On restart or retry, Faristol reads each affected item. It records steps already confirmed, completes only pending steps whose expected state still matches, then verifies every affected item and confirms the saved outcome. It reapplies neither completed steps nor an entire upstream recursive delete. While an authorized read or write intersects an unfinished subtree, Faristol returns `503 write_unconfirmed` for that request to avoid exposing a partial result. If outside changes, missing items or changed permissions make continuation unsafe, Faristol leaves the intent pending and returns `409 recovery_required` on an authorized retry. Faristol retains the state needed for the owner to reconcile the affected items and resume the original operation. Recovery never overwrites newer or unauthorized data. Faristol's write queue and read behavior provide one Faristol outcome. Joplin Desktop may see intermediate sync-folder states if it syncs between file replacements.

The [Joplin round-trip evidence](joplin-trash-restore.md) records why the adapters need explicit item-level confirmation. [Joplin Data API](https://joplinapp.org/help/api/references/rest_api/)

## Error codes

Except for OAuth token errors, errors return `code`, `message` and `requestId`. Branch on the code. Detail messages may change.

| HTTP status | Code | Meaning |
| --- | --- | --- |
| 400 | `invalid_request` | Invalid arguments, request body or conditional header syntax. This includes an `updatedSince` value that is not RFC 3339 with `Z` or an offset. |
| 400 | `invalid_cursor` | Continuation is invalid for this request, including a cursor reused with a changed `updatedSince` or `notebookId`. Fetch the first page. |
| 401 | `invalid_token` | The token is missing, invalid, expired or revoked. |
| 403 | `invalid_ticket` | A transfer ticket is missing, unknown, used, expired, revoked or for the other transfer. See [MCP attachment transfers](#mcp-attachment-transfers). |
| 403 | `permission_denied` | The current grant forbids the operation. |
| 403 | `content_restricted` | Library content rules forbid the operation. |
| 404 | `not_found` | The requested item or note-scoped link is absent or not visible. This includes a `notebookId` filter that is malformed, absent, in trash or outside the grant. |
| 409 | `invalid_state` | The item cannot make the requested transition from its current state. |
| 409 | `idempotency_key_reused` | The key belongs to a different mutation. |
| 409 | `operation_in_progress` | The matching mutation is still running. Retry with the same key. |
| 409 | `recovery_required` | Reconciliation requires owner intervention before the pending operation can continue. |
| 411 | `length_required` | A transfer upload has neither `Content-Length` nor chunked encoding. |
| 412 | `stale_revision` | The supplied revision is stale. Read again before submitting a new mutation. |
| 413 | `payload_too_large` | The note exceeds the selected library's size limit. |
| 413 | `attachment_too_large` | The file exceeds the operation's byte limit. |
| 415 | `unsupported_media_type` | The request uses an unsupported content type. |
| 422 | `invalid_move` | The proposed parent is ineligible or would create a cycle. |
| 422 | `restore_parent_unavailable` | No eligible original parent can be used. Specify an authorized live destination. |
| 428 | `precondition_required` | An existing-item mutation lacks `If-Match`. |
| 503 | `backend_unavailable` | The selected library cannot service the request. |
| 503 | `backend_sign_in_required` | The selected library needs its owner to sign in again in Faristol, for example after a Joplin Server session ended. The token is still valid. Retry after the owner signs in. |
| 503 | `write_unconfirmed` | Write outcome is pending verification or recovery. Retry a mutation with the same key. |
| 500 | `internal_error` | Faristol could not process the request. |

For a temporary interruption Faristol may send `Retry-After` in seconds. Token errors use the OAuth `error` and optional `error_description` fields. The token endpoint uses 400 for invalid requests, grants, scopes or resources, 401 with a Basic challenge for invalid client authentication, 429 for throttling, and 503 when token issuance is temporarily unavailable. [MCP token errors](#mcp-token-errors) lists the errors of the MCP authorization and token endpoints.
