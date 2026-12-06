# Connect with the MCP Python SDK

This example uses the official MCP Python SDK 2.3.0 and negotiates Streamable
HTTP revision `2026-07-28`. Follow [Connect a local MCP client](README.md#connect-a-local-mcp-client)
in Faristol and save the connection export as `connection.json`.

Install `mcp==2.3.0` in a Python environment, save the example as
`faristol_mcp.py`, and run `python faristol_mcp.py connection.json "meeting"`.
Replace `meeting` with text from a note in the notebook you intend to approve.
The script searches the approved notebook subtree and prints the first matching note.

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
