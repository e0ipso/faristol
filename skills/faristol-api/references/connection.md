# Connect and recover

## What the runner needs

The runner reads three files from the settings directory, `${XDG_CONFIG_HOME:-~/.config}/faristol/`. A relative or empty `XDG_CONFIG_HOME` is ignored.

| File | Content |
| --- | --- |
| `config.json` | The connection export, unchanged: a JSON object with `url`, the HTTPS origin, and `certificate`, the listener's public PEM certificate. It holds no credentials. Get it from the owner through a channel you trust, because a replaced certificate would let another server pose as Faristol. |
| `client-id` | The ID of a client that the owner registered for this runner. It is not secret. |
| `client-secret` | The client secret alone, readable only by the file's owner. The owner of Faristol sees it once, at registration or rotation. |

If a file is missing, the user saves it with the steps below. If they have no listener or client yet, give them [owner setup](#owner-setup) first.

## Save the settings

Give these steps to the user. Never ask for the client secret in chat, and never write the secret file from a value in the conversation. Keep the secret out of command arguments, scripts, environment variables, transcripts and `config.json`.

1. Copy the file from **Export connection settings…** to `config.json`. Replace `~/Downloads/faristol-connection.json` with the path of the exported file:

   ```sh
   dir="${XDG_CONFIG_HOME:-$HOME/.config}/faristol"
   install -d -m 700 "$dir"
   cp ~/Downloads/faristol-connection.json "$dir/config.json"
   ```

2. Paste the client ID and then the client secret at the prompts. The secret does not show on the screen and does not go into the shell history. The files get mode `600`.

   ```sh
   dir="${XDG_CONFIG_HOME:-$HOME/.config}/faristol"
   (umask 077 \
     && IFS= read -rp 'Client ID: ' id && printf '%s\n' "$id" > "$dir/client-id" \
     && IFS= read -rsp 'Client secret: ' secret && echo && printf '%s\n' "$secret" > "$dir/client-secret")
   ```

After a secret rotation, run step 2 again. After a new export, run step 1 again.

## Create the client

Put the skill's `scripts/` directory on the Python 3 import path, then create the client from the settings directory:

```python
from faristol import Faristol

faristol = Faristol.from_config()
faristol.authenticate()
```

`from_config()` checks all three files before the first request. It raises `FileNotFoundError` with the path of each missing file, and `PermissionError` if the group or others can read `client-secret`. Errors never contain file content. The client reads the secret on each token exchange and keeps it only in memory. `from_config(path)` reads another directory with the same three files.

If the runner has its own secret store, use the constructor instead. It takes the path of the export, the client ID and a secret lookup: a callable that takes the client ID and returns the secret. `secret_from_file(path)` is a lookup for a file that holds only the secret.

```python
from faristol import Faristol, secret_from_file

faristol = Faristol(export_path, client_id, secret_from_file(secret_path))
faristol.authenticate()
```

If the runner uses a different HTTPS client, configure its destination and trust from the same export and handle the credentials the same way.

## Use environment variables

Use this mode only if the runner cannot use the settings directory. It gives the address and certificate as environment variables. Pass `None` instead of the export path to the constructor:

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

A non-`None` export path always wins, and `from_config()` always uses `config.json`. The client then ignores the variables. An empty string as the export path is an error. The client never reads the client ID or secret from the environment.

Use the certificate from the Faristol export. The client trusts only that certificate. It never uses system CAs and never turns off certificate or hostname checks. The certificate has an IP address as its only subject alternative name. Use the IP address, not `localhost`. `FARISTOL_CA_CERT_FILE` can point at the same file as `NODE_EXTRA_CA_CERTS`. The client never reads `NODE_EXTRA_CA_CERTS`.

## Tokens and errors

By default the exchange uses the full registration grants. To narrow a session, call `authenticate(scope="library:read")` or pass a space-separated set of granted scopes that includes `library:read`. A token lives 900 seconds. The client renews it 30 seconds before it expires, with the same scope. After `401` the client renews the token once and sends the same request again, so a pending mutation keeps its key, condition and payload. A second `401` reaches the caller.

A failed token exchange raises `FaristolError`. Pass a failed `/v1/` response to `FaristolError.from_response(operation, response)` to get the same error. The error has `status`, `code`, `request_id` and `retry_after`. Its message holds only those values. Token errors use the OAuth `error` field, such as `invalid_client`, `invalid_scope` or `rate_limited`, and `/v1/` errors use `code`. `code` is in both cases in `FaristolError.code`. If the exchange is throttled, wait `retry_after` seconds. After `invalid_client`, check the saved credentials with the owner, including whether the client was revoked or its secret rotated.

| What happened | What to do |
| --- | --- |
| Certificate or address changed, or TLS verification failed | Stop the connection attempt. Confirm the address and certificate change with the owner, obtain a fresh export from the running listener, and replace `config.json` with the new export. In env mode, replace the `FARISTOL_URL` (or `FARISTOL_HOST` and `FARISTOL_PORT`) value and the certificate file that `FARISTOL_CA_CERT_FILE` names. Create a fresh client context and exchange credentials again with verification enabled. |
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
3. Click **Start**, then **Export connection settings…**. The runner's user saves the file as `config.json` in the settings directory. See [Save the settings](#save-the-settings).
4. Under **Registered clients**, create a named client scoped to the notebook the runner needs. Turn on each write grant only if the runner needs it.
5. The runner's user pastes the client ID and the client secret into `client-id` and `client-secret` with step 2 of [Save the settings](#save-the-settings). Faristol shows the secret only once.
