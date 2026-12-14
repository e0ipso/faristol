# Connect and recover

## What the runner needs

- **Connection settings.** The path to the owner's connection export, or the environment variables below. The export is a JSON object with `url`, the HTTPS origin, and `certificate`, the listener's public PEM certificate. It holds no credentials. Get it from the owner through a channel you trust, because a replaced certificate would let another server pose as Faristol.
- **Client ID.** The ID of a client that the owner registered for this runner. It is not secret, but keep it separate from the export.
- **Client secret.** The owner shows it once, at registration or rotation. Get it outside the conversation: through the runner's secret prompt, or as a file that only the runner's user can read. Keep it out of command arguments, scripts, environment variables, transcripts and the connection export.

Ask the owner for anything that is missing. If they have no listener or client yet, give them [owner setup](#owner-setup).

## Create the client

Put the skill's `scripts/` directory on the Python 3 import path. The client takes a secret lookup: a callable that takes the client ID and returns the secret. `secret_from_file(path)` reads a file that holds only the secret. It refuses a file that the group or others can read, and it keeps the secret only in memory. If the runner has its own secret store, pass a lookup that reads from it instead.

```python
from faristol import Faristol, secret_from_file

faristol = Faristol(export_path, client_id, secret_from_file(secret_path))
faristol.authenticate()
```

If the runner uses a different HTTPS client, configure its destination and trust from the same export and handle the credentials the same way.

## Use environment variables

If the runner has no export file, it can give the address and certificate as environment variables. Pass `None` instead of the export path:

```python
faristol = Faristol(None, client_id, get_faristol_secret)
faristol.authenticate()
```

| Variable | Value |
| --- | --- |
| `FARISTOL_URL` | The HTTPS origin with a port, such as `https://127.0.0.1:8443`. No path, query or user information. |
| `FARISTOL_HOST` | A host name or IP address. An IPv6 address can be bare or in brackets. A zone ID is an error. Use with `FARISTOL_PORT`. |
| `FARISTOL_PORT` | A decimal port from 1 to 65535. Use with `FARISTOL_HOST`. |
| `FARISTOL_CA_CERT_FILE` | The path to a PEM file with exactly one `CERTIFICATE` block. |

Set `FARISTOL_URL`, or set `FARISTOL_HOST` with `FARISTOL_PORT`. Setting `FARISTOL_URL` together with either of the other two is an error. If a variable is missing, the client raises one error that names each missing variable. An empty variable counts as missing.

A non-`None` export path always wins. The client then reads only that file and ignores the variables. An empty string as the export path is an error. The client never reads the client secret from the environment. The secret lookup is the same in both modes.

Use the certificate from the Faristol export. The client trusts only that certificate. It never uses system CAs and never turns off certificate or hostname checks. The certificate has an IP address as its only subject alternative name. Use the IP address, not `localhost`. `FARISTOL_CA_CERT_FILE` can point at the same file as `NODE_EXTRA_CA_CERTS`. The client never reads `NODE_EXTRA_CA_CERTS`.

## Tokens and errors

By default the exchange uses the full registration grants. To narrow a session, call `authenticate(scope="library:read")` or pass a space-separated set of granted scopes that includes `library:read`. A token lives 900 seconds. The client renews it 30 seconds before it expires, with the same scope. After `401` the client renews the token once and sends the same request again, so a pending mutation keeps its key, condition and payload. A second `401` reaches the caller.

A failed token exchange raises `FaristolError`. Pass a failed `/v1/` response to `FaristolError.from_response(operation, response)` to get the same error. The error has `status`, `code`, `request_id` and `retry_after`. Its message holds only those values. Token errors use the OAuth `error` field, such as `invalid_client`, `invalid_scope` or `rate_limited`, and `/v1/` errors use `code`. `code` is in both cases in `FaristolError.code`. If the exchange is throttled, wait `retry_after` seconds. After `invalid_client`, check the saved credentials with the owner, including whether the client was revoked or its secret rotated.

| What happened | What to do |
| --- | --- |
| Certificate or address changed, or TLS verification failed | Stop the connection attempt. Confirm the address and certificate change with the owner, obtain a fresh export from the running listener, and replace the saved URL and trust certificate together. In env mode, replace the `FARISTOL_URL` (or `FARISTOL_HOST` and `FARISTOL_PORT`) value and the certificate file that `FARISTOL_CA_CERT_FILE` names. Create a fresh client context and exchange credentials again with verification enabled. |
| `412 stale_revision` | Read the current item, or find its revision in trash. Compare with the version the edit was based on and reconcile the requested change. Submit the reconciled request with the current ETag and a new key. |
| Timeout, lost response, `409 operation_in_progress`, or `503 write_unconfirmed` | Honor any `Retry-After` delay. Replay the same method, path, payload, condition and idempotency key with the same client. If the task's retry deadline passes, preserve the request and report the pending outcome. Confirm the result before attempting further changes to the item. |
| `409 idempotency_key_reused` or `409 recovery_required` | Stop and inspect the saved request. For `recovery_required`, give the owner the request ID for reconciliation. Completed outcomes are retained for 24 hours. If that window may have elapsed, inspect the library before attempting another create. |
| `403 permission_denied` or `404 not_found` | Check the selected library, item or attachment link, and the grant. For an authorized change that needs wider access, the owner can review the registration in **Edit grants…**. IDs outside the visible scope can return the same `404` as absent IDs. |

## Private task storage

Store pending request payloads and downloaded files in private task storage: a directory that only the runner's user can read, such as one from `tempfile.mkdtemp()`, outside the project, the logs and any synced folder. The replay record may need note Markdown or attachment data. Delete the directory when the task ends and no request is pending.

## Owner setup

Give these steps to the Faristol owner.

1. In Faristol, open the intended library and select **Configure Faristol… → API Server → Use current library**.
2. Choose an address that the runner can reach. Keep the default loopback address, `127.0.0.1`, for a runner on the same computer. For a runner on another computer of the same tailnet, select the Faristol computer's Tailscale IP.
3. Click **Start**, then **Export connection settings…**, and give the file to the runner's operator.
4. Under **Registered clients**, create a named client scoped to the notebook the runner needs. Turn on each write grant only if the runner needs it.
5. Copy the client ID to the runner. Give the client secret to the runner's secret store or put it in a file that only the runner's user can read. Faristol shows the secret only once.
