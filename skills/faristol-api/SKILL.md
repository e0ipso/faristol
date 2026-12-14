---
name: faristol-api
description: Connects to Faristol's HTTPS automation API. Use when browsing or searching a granted Joplin library, reading or changing notes and notebooks, or working with trash and attachments through Faristol.
---

# Faristol API

This skill uses Faristol's REST API (`/v1/`) with the bundled Python client in `scripts/faristol.py`. The client does not speak MCP. If the runner already has Faristol MCP tools, use those tools and read [MCP tools](references/mcp.md) instead.

1. Get three things from the Faristol owner before the first request:
   - The connection settings: the path to the **Export connection settings** JSON file, which holds `url` and the public PEM `certificate`. Or the environment variables `FARISTOL_URL` (or `FARISTOL_HOST` and `FARISTOL_PORT`) and `FARISTOL_CA_CERT_FILE`. An explicit export path wins over the variables.
   - The client ID of a client registered for this runner.
   - The client secret, delivered outside the conversation: through the runner's secret prompt, or as a file that only the runner's user can read. Never ask for the secret in chat. Never put it in a command argument, a script, an environment variable or a log.
   
   Trust only the exported certificate, and connect to the exported address as written. If the owner has not started the listener or registered a client, give them [owner setup](references/connection.md#owner-setup).
2. Create the client and authenticate. `secret_from_file(path)` is a ready lookup for a secret file. The client exchanges the credentials at `POST /oauth/token` with HTTP Basic and `grant_type=client_credentials`, sends the bearer token on `/v1/` requests, renews the token before it expires (900 seconds), and renews once after `401`.
3. Work within the owner's library and notebook grant. `library:read` is required. `notes:write` covers note and attachment changes. `notebooks:write` covers notebook changes. Resolve items by ID and check the destination for moves. Use only disposable library data when running the examples.
4. Save the original request and a fresh `Idempotency-Key` for each intended mutation. Use the quoted strong `ETag` as `If-Match` on existing-item writes. Keep retries with the original key, condition and payload. After a stale revision, read again, reconcile the user's change, and send a new request with a fresh key.
5. On failure, the client raises `FaristolError` with `status`, `code`, `request_id` and `retry_after`. Branch on `code`. Log the operation name, status, code and request ID only. Keep credentials, authorization headers, tokens, search text, note content and attachments out of logs.

```python
import sys
sys.path.insert(0, "<skill directory>/scripts")
from faristol import Faristol, FaristolError, secret_from_file

faristol = Faristol(export_path, client_id, secret_from_file(secret_path))
faristol.authenticate()
with faristol.request("GET", "/v1/notebooks") as response:
    if response.status != 200:
        raise FaristolError.from_response("List notebooks", response)
```

Read [connection and recovery](references/connection.md) for settings, secrets and what to do after a connection or write error. Read [operation examples](references/operations.md) for read-only tasks and a disposable-library walkthrough of every write. For exact schemas, use the [OpenAPI document](https://github.com/e0ipso/faristol/blob/main/docs/api/openapi.yaml). If the owner runs an older release, use the same file at that release's tag.
