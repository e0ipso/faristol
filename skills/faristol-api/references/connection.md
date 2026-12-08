# Connect and recover

In Faristol, open the intended library and select **Configure Faristol… → API Server → Use current library**. Choose an address the runner can reach, click **Start**, and click **Export connection settings…**. Keep the default loopback address for a runner on the same machine. Confirm the origin and export with the Faristol owner before using them.

Under **Registered clients**, create a named client scoped to the notebook the runner needs. Enable the two write grants separately as needed. Place the one-time client secret in the runner's secret store under the client ID. The runner needs the client ID and the path to the connection export.

With Python 3 and the skill's `scripts/` directory on the import path, pass the runner's secret lookup to the bundled client. `get_faristol_secret(client_id)` is a runner-supplied callable that returns the matching secret in memory. Keep the secret out of command arguments, code, transcripts and the connection export. If the runner uses a different HTTPS client, configure its destination and trust from the same export and retain the same credential handling.

```python
from faristol import Faristol

faristol = Faristol(export_path, client_id, get_faristol_secret)
faristol.authenticate()
```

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

By default the exchange uses the full registration grants. To narrow a session, call `authenticate(scope="library:read")` or pass a space-separated set of granted scopes that includes `library:read`. Obtain a fresh token before it expires or after `401 invalid_token`. For a pending mutation, reauthenticate as the same client and keep the original request. If the exchange is throttled, honor `Retry-After`. An invalid client response calls for checking the saved credentials with the owner, including whether the client was revoked or its secret rotated.

| What happened | What to do |
| --- | --- |
| Certificate or address changed, or TLS verification failed | Stop the connection attempt. Confirm the address and certificate change with the owner, obtain a fresh export from the running listener, and replace the saved URL and trust certificate together. In env mode, replace the `FARISTOL_URL` (or `FARISTOL_HOST` and `FARISTOL_PORT`) value and the certificate file that `FARISTOL_CA_CERT_FILE` names. Create a fresh client context and exchange credentials again with verification enabled. |
| `412 stale_revision` | Read the current item, or find its revision in trash. Compare with the version the edit was based on and reconcile the requested change. Submit the reconciled request with the current ETag and a new key. |
| Timeout, lost response, `409 operation_in_progress`, or `503 write_unconfirmed` | Honor any `Retry-After` delay. Replay the same method, path, payload, condition and idempotency key with the same client. If the task's retry deadline passes, preserve the request and report the pending outcome. Confirm the result before attempting further changes to the item. |
| `409 idempotency_key_reused` or `409 recovery_required` | Stop and inspect the saved request. For `recovery_required`, give the owner the request ID for reconciliation. Completed outcomes are retained for 24 hours. If that window may have elapsed, inspect the library before attempting another create. |
| `403 permission_denied` or `404 not_found` | Check the selected library, item or attachment link, and the grant. For an authorized change that needs wider access, the owner can review the registration in **Edit grants…**. IDs outside the visible scope can return the same `404` as absent IDs. |

Store pending request payloads and download files in the runner's private task storage. The replay record may need note Markdown or attachment data. Keep it separate from operational logs.
