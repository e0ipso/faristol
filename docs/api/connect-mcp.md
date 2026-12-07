# Connect with the MCP Python SDK

This example uses the official MCP Python SDK 2.3.0 and negotiates Streamable
HTTP revision `2026-07-28`. Follow [Connect a local MCP client](README.md#connect-a-local-mcp-client)
in Faristol and save the connection export as `connection.json`.

Install `mcp==2.3.0` in a Python environment, save the example as
`faristol_mcp.py`, and run `python faristol_mcp.py connection.json "meeting"`.
Replace `meeting` with text from a note in the notebook you intend to approve.
The script searches the approved notebook subtree and prints the first matching note.
This example uses the Approve flow, which works only on a loopback address. To
connect from another computer, use [client credentials](#connect-with-client-credentials).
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
    grant_types=["authorization_code"],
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

Many desktop MCP clients support only the authorization code flow, so they
cannot use this path. Whether the MCP specification defines the
`client_credentials` grant was not checked.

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
