---
name: faristol-api
description: Connects to Faristol's HTTPS automation API. Use when browsing or searching a granted Joplin library, reading or changing notes and notebooks, or working with trash and attachments through Faristol.
---

# Faristol API

This skill uses Faristol's REST API (`/v1/`) with the bundled Python client in `scripts/faristol.py`. The client does not speak MCP. If the runner already has Faristol MCP tools, use those tools and read [MCP tools](references/mcp.md) instead.

1. Read the settings from the settings directory, `${XDG_CONFIG_HOME:-~/.config}/faristol/`. `Faristol.from_config()` reads these files:

   | File | Content |
   | --- | --- |
   | `config.json` | The file from **Export connection settings…**, unchanged. It holds `url` and the public PEM `certificate`. |
   | `client-id` | The client ID of a client registered for this runner. |
   | `client-secret` | The client secret alone. Only the file's owner can read it (mode `600`). |

   If `from_config()` raises `FileNotFoundError` or `PermissionError`, stop. Give the user the paths from the error and the steps in [Save the settings](references/connection.md#save-the-settings). The user pastes each value into its file. Never ask for the secret in chat. Never put it in a command argument, a script, an environment variable or a log.

   Trust only the exported certificate, and connect to the exported address as written. If the owner has not started the listener or registered a client, give them [owner setup](references/connection.md#owner-setup).
2. Authenticate. The client exchanges the credentials at `POST /oauth/token` with HTTP Basic and `grant_type=client_credentials`, sends the bearer token on `/v1/` requests, renews the token before it expires (900 seconds), and renews once after `401`.
3. Work within the owner's library and notebook grant. `library:read` is required. `notes:write` covers note and attachment changes. `notebooks:write` covers notebook changes. Resolve items by ID and check the destination for moves. Use only disposable library data when running the examples.
4. Save the original request and a fresh `Idempotency-Key` for each intended mutation. Use the quoted strong `ETag` as `If-Match` on existing-item writes. Keep retries with the original key, condition and payload. After a stale revision, read again, reconcile the user's change, and send a new request with a fresh key.
5. On failure, the client raises `FaristolError` with `status`, `code`, `request_id` and `retry_after`. Branch on `code`. Log the operation name, status, code and request ID only. Keep credentials, authorization headers, tokens, search text, note content and attachments out of logs.

```python
import sys
sys.path.insert(0, "<skill directory>/scripts")
from faristol import Faristol, FaristolError

faristol = Faristol.from_config()
faristol.authenticate()
with faristol.request("GET", "/v1/notebooks") as response:
    if response.status != 200:
        raise FaristolError.from_response("List notebooks", response)
```

Read [connection and recovery](references/connection.md) for settings, secrets and what to do after a connection or write error. Read [operation examples](references/operations.md) for read-only tasks and a disposable-library walkthrough of every write. For exact schemas, fetch the contract from the server with `faristol.request("GET", "/v1/openapi.yaml")` and read the raw body with `response.read()`. It is YAML, so do not use `json.load`. If the server returns `404`, the owner runs an older release. Use [docs/api/openapi.yaml](https://github.com/e0ipso/faristol/blob/main/docs/api/openapi.yaml) at that release's tag.
