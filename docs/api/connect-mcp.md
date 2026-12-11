# Connect an MCP client

This page has three examples. The MCP Python SDK example uses the read-only
Approve flow on a loopback address. The Claude Code example signs in as a
registered client with approval in the Faristol window. The `curl` example uses
a registered client with client credentials.

## Connect with the MCP Python SDK

This example uses the official MCP Python SDK 2.3.0 and negotiates Streamable
HTTP revision `2026-07-28`. Follow [Connect a local MCP client](README.md#connect-a-local-mcp-client)
in Faristol and save the connection export as `connection.json`.

Install `mcp==2.3.0` in a Python environment, save the example as
`faristol_mcp.py`, and run `python faristol_mcp.py connection.json "meeting"`.
Replace `meeting` with text from a note in the notebook you intend to approve.
The script searches the approved notebook subtree and prints the first matching note.
This example uses the Approve flow, which works only on a loopback address. To
connect from another computer, use a registered client. It can
[sign in with approval](#connect-claude-code-or-another-authorization-code-client)
or use [client credentials](#connect-with-client-credentials).
The Approve flow is read-only. Faristol issues `library:read` even when a
client asks for the write scopes, so the example requests `library:read`. To
use the MCP write tools, use a registered client with write grants.

The SDK discovers Faristol's OAuth endpoints, sends a PKCE authorization request,
validates the callback and exchanges the code. This example reads the redirect
from the verified HTTPS response and hands the code, state and issuer to the SDK.
The approval itself happens in Faristol's desktop window. Both HTTPS clients use
the certificate from your export and verify the host. Tokens live in memory
for the duration of the script.

```python
import asyncio
import json
import ssl
import sys
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

import httpx2
from mcp import Client
from mcp.client.auth import OAuthClientProvider
from mcp.client.streamable_http import streamable_http_client
from mcp.shared.auth import AuthorizationCodeResult, OAuthClientInformationFull, OAuthClientMetadata

CALLBACK = "http://127.0.0.1:49152/callback"
METADATA = OAuthClientMetadata(
    client_name="Faristol reader",
    redirect_uris=[CALLBACK],
    token_endpoint_auth_method="none",
    grant_types=["authorization_code", "refresh_token"],
    scope="library:read",
)


class Storage:
    tokens = None

    async def get_tokens(self):
        return self.tokens

    async def set_tokens(self, tokens):
        self.tokens = tokens

    async def get_client_info(self):
        return OAuthClientInformationFull(client_id="faristol-local-client", **METADATA.model_dump())

    async def set_client_info(self, client_info):
        raise RuntimeError("Expected Faristol's built-in local client registration")


async def connect(settings_path, query):
    settings = json.loads(Path(settings_path).read_text())
    origin = settings["url"]
    url = origin + "/mcp"
    tls = ssl.create_default_context(cadata=settings["certificate"])
    callback = None

    async with httpx2.AsyncClient(verify=tls, trust_env=False, timeout=100, follow_redirects=False) as consent:
        async def open_authorization(authorization_url):
            nonlocal callback
            if not authorization_url.startswith(origin + "/mcp/oauth/authorize?"):
                raise RuntimeError("Unexpected authorization endpoint")
            response = await consent.get(authorization_url)
            target = response.headers.get("location", "")
            if response.status_code != 303 or target.split("?", 1)[0] != CALLBACK:
                raise RuntimeError("Unexpected authorization response")
            fields = parse_qs(urlsplit(target).query)
            if "error" in fields:
                raise RuntimeError("Faristol did not approve access")
            callback = AuthorizationCodeResult(**{key: fields[key][0] for key in ("code", "state", "iss")})

        async def receive_callback():
            return callback

        oauth = OAuthClientProvider(url, METADATA, Storage(), open_authorization, receive_callback)
        async with httpx2.AsyncClient(verify=tls, trust_env=False, auth=oauth) as http:
            async with Client(streamable_http_client(url, http_client=http)) as client:
                print(f"Connected using MCP {client.protocol_version}")
                result = await client.call_tool("search_library", {"query": query, "field": "noteTitle"})
                if result.is_error:
                    raise RuntimeError("Search failed")
                hits = result.structured_content["items"]
                note = next((hit["item"] for hit in hits if hit["item"]["kind"] == "note"), None)
                if note is None:
                    print("No matching note in the approved notebook")
                    return
                result = await client.call_tool("read_note", {"noteId": note["id"]})
                if result.is_error:
                    raise RuntimeError("Note read failed")
                print(json.dumps(result.structured_content, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    asyncio.run(connect(*sys.argv[1:]))
```

[Official MCP Python SDK](https://github.com/modelcontextprotocol/python-sdk)

## Connect with client credentials

A scripted client with a registered client ID and secret can use MCP on any
listen address, with no Approve prompt. Faristol scopes it to the notebook grant
of its registration. It gets the read tools, plus the note write tools with
**Allow note writes** and the notebook write tools with **Allow notebook
management**. [Registered clients on any address](README.md#registered-clients-on-any-address)
describes the rules, and [MCP write tools](README.md#mcp-write-tools) lists the tools.

MCP clients that support only the authorization code flow can use the same
registered client. See
[Connect Claude Code or another authorization code client](#connect-claude-code-or-another-authorization-code-client).

Turn on **Enable MCP Server** in Faristol first. It is off on a fresh setup,
and while it is off `/mcp` returns 404.

This example uses `curl` and `jq`. Save the connection export as
`connection.json`. Set `FARISTOL_CLIENT_ID` and `FARISTOL_CLIENT_SECRET` from
your credential store. `printf` is a shell builtin, so the secret and the token
go to `curl` through `--config -` and stay out of the process list.

First, request a token bound to the `/mcp` resource. The request sends no
`scope`, so the token gets every scope the registration grants. If your client
sends `scope`, include `library:read` and only the granted scopes. A scope that
the registration does not grant returns `400` with `{"error":"invalid_scope"}`.

```sh
origin=$(jq -r .url connection.json)
jq -r .certificate connection.json > faristol.pem

token=$(printf 'user = "%s:%s"\n' "$FARISTOL_CLIENT_ID" "$FARISTOL_CLIENT_SECRET" |
  curl --fail-with-body --silent --show-error --config - --cacert faristol.pem \
    --data-urlencode grant_type=client_credentials \
    --data-urlencode "resource=$origin/mcp" \
    "$origin/oauth/token" | jq -er '.access_token // empty') ||
  echo 'The token request failed. Check the error above.' >&2
```

Then send `server/discover` to `/mcp` with that token:

```sh
printf 'header = "Authorization: Bearer %s"\n' "$token" |
  curl --fail-with-body --silent --show-error --config - --cacert faristol.pem \
    -H 'Content-Type: application/json' \
    -H 'Accept: application/json, text/event-stream' \
    -H 'Mcp-Protocol-Version: 2026-07-28' \
    -H 'Mcp-Method: server/discover' \
    --data '{"jsonrpc":"2.0","id":1,"method":"server/discover","params":{"_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28","io.modelcontextprotocol/clientCapabilities":{}}}}' \
    "$origin/mcp"
```

To see the tools that the token allows, send the same request with
`tools/list` in both the `Mcp-Method` header and the `method` field.

The token is valid for 900 seconds and only on `/mcp`. Request a new one after
it expires. A token requested without `resource` works only on the REST API.

## Upload and download attachments

Attachment bytes do not travel inside MCP calls. A tool returns a single-use
transfer ticket, and the client moves the bytes over HTTPS with the same
certificate trust as `/mcp`. The ticket is the only credential on these
requests, so send no `Authorization` header. See
[MCP attachment transfers](README.md#mcp-attachment-transfers) for the rules.

To download, call `list_attachments` with `noteId`, then `read_attachment` with
`noteId` and `resourceId`. A small PNG, JPEG, GIF or WebP image of up to 1 MiB
comes back as image content and needs no transfer. For any other file, send
`GET` to `downloadUrl` with the ticket in the header that `ticketHeader` names
(`Faristol-Transfer-Ticket`):

```sh
printf 'header = "Faristol-Transfer-Ticket: %s"\n' "$ticket" |
  curl --fail-with-body --silent --show-error --config - --cacert faristol.pem \
    --output report.pdf "$download_url"
```

To upload, call `read_note` for the `revision`. Then call
`create_attachment_upload` with `noteId`, `revision`, `filename`, `mediaType`
and `size`, the largest body you will send. It needs `notes:write`. Send the raw
file with `PUT` to `uploadUrl`. Do not use a multipart form.

```sh
printf 'header = "Faristol-Transfer-Ticket: %s"\n' "$ticket" |
  curl --fail-with-body --silent --show-error --config - --cacert faristol.pem \
    -X PUT --data-binary @report.pdf "$upload_url"
```

A ticket lives 5 minutes and works once. Even a refused request uses it up. If
the upload fails with `403 invalid_ticket`, `412 stale_revision` or any other
status, call the tool again for a new ticket. After a `412`, read the note
again first.

To retry after a lost response, call `create_attachment_upload` again with the
same `idempotencyKey` and the original arguments. The first result returns the
key. Send the same bytes with the new ticket. If the first upload succeeded,
Faristol replays the saved `201`. If you send different bytes, it returns
`409 idempotency_key_reused`.

Tickets do not survive a listener restart, and turning **Enable MCP Server** off
drops all of them. Revoking a registered client or changing its grant ends its
open tickets.

## Connect Claude Code or another authorization code client

A registered client can sign in with the OAuth authorization code flow on any
listen address, including a LAN or tailnet address. The owner approves each
sign-in in the Faristol window. The token gets the notebook grant and the write
scopes of the registration. [Sign in as a registered client](README.md#sign-in-as-a-registered-client)
describes the rules.

1. In Faristol, create a registered client with a notebook grant, as described
   in [Register the agent and choose its access](connection-setup.md#register-the-agent-and-choose-its-access).
   Turn on **Allow note writes** or **Allow notebook management** if the client
   needs the write tools. Save the client ID and the client secret.
2. Turn on **Enable MCP Server**, start the listener, and use **Copy MCP URL**
   and **Export connection settings…**.
3. Make the browser and the MCP client trust the exported certificate. See
   [Trust the certificate](#trust-the-certificate).
4. Add the server to the MCP client with the MCP URL, the client ID and the
   client secret. The client must authenticate at the token endpoint with HTTP
   Basic (`client_secret_basic`). Faristol does not accept `client_secret_post`.
5. Start the sign-in in the client. The client opens the authorization page in
   the browser, and Faristol shows an approval prompt.
6. In the Faristol window, check the prompt. It shows the client name, the
   client ID, the stored notebook grant and write access, and the address of the
   computer that runs the browser. Choose **Approve** only for a sign-in that you
   or a person you trust started. Choose **Deny** for any other request.

If the window is hidden in background mode, the prompt brings it back and Faristol shows the notification **Faristol: MCP approval needed**. The prompt waits 90 seconds. If nobody answers, the sign-in fails with
`access_denied`. Faristol shows one prompt at a time. A second sign-in while a
prompt is open fails with `temporarily_unavailable`.

The client can omit `scope` or request only `library:read`. Both get every
scope that the registration grants. If the client requests write scopes that the
registration does not grant, Faristol removes them and issues the other scopes.
This rule differs from client credentials, which return `invalid_scope` for an
ungranted scope.

The access token is valid for 900 seconds. The token response also has a
`refresh_token`. The client sends it to `/mcp/oauth/token` with
`grant_type=refresh_token` to get a new access token without a new approval.
Each refresh returns a new refresh token and replaces the previous access token.
The client must store the new refresh token. If it sends an old one again,
Faristol ends the whole session and the client must sign in again.

A session ends 30 days after the approval or 24 hours after its last use. It
also ends when Faristol restarts, the server stops, you turn **Enable MCP
Server** off, you switch library, you rotate the client secret, you remove the
grant, or you revoke the client. The client then signs in again, with a new
approval. To revoke the built-in public client, turn MCP off. See
[Refresh tokens](README.md#refresh-tokens) for the full rules.

With Claude Code, add the server with the client ID. `--client-secret` makes
Claude Code prompt for the secret. It also reads the secret from the
`MCP_CLIENT_SECRET` environment variable. Replace the URL with the one from
**Copy MCP URL**.

```sh
claude mcp add --transport http --client-id "$FARISTOL_CLIENT_ID" --client-secret \
  faristol https://192.0.2.10:8443/mcp
```

Start Claude Code with the certificate in `NODE_EXTRA_CA_CERTS`, then run `/mcp`
and choose the `faristol` server to sign in.

```sh
NODE_EXTRA_CA_CERTS="$PWD/faristol.pem" claude
```

Faristol accepts any callback port, so `--callback-port` is not necessary.

### Trust the certificate

Faristol uses a self-signed certificate. Two programs connect to Faristol over
HTTPS during the sign-in, and both must trust that certificate:

- The browser that opens the authorization page. Import `faristol.pem` into the
  browser's certificate settings, or into the system store that the browser
  uses. If the browser does not trust the certificate, it shows a certificate
  warning instead of the authorization page.
- The MCP client, for discovery, the token request and `/mcp`. Node.js-based
  clients, such as Claude Code, read extra trusted certificates from the file
  in `NODE_EXTRA_CA_CERTS`. Set it before the client starts.

Save the certificate from the connection export with
`jq -r .certificate connection.json > faristol.pem`. Use the exact host from the
exported `url`. The certificate covers only the selected IP address.

### Known limitation: legacy MCP initialization

Faristol supports only the MCP revision `2026-07-28` and its `server/discover`
request. After a successful sign-in, a client that starts the session with a
legacy `initialize` request gets the JSON-RPC error `-32020`
(`Faristol supports MCP 2026-07-28 and server/discover`). The sign-in and the
token are valid, but that client cannot use the tools. This can happen with
Claude Code. A fix needs a separate issue.
