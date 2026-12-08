---
name: faristol-api
description: Connects to Faristol's HTTPS automation API. Use when browsing or searching a granted Joplin library, reading or changing notes and notebooks, or working with trash and attachments through Faristol.
---

# Faristol API

1. Ask the Faristol owner for an authenticated **Export connection settings** JSON file and a named client registration for the selected library. The export supplies the HTTPS `url` and public PEM `certificate`. Use the exported address and trust only that certificate for this connection. Load the client secret from the runner's secret store by its client ID. Keep the export and credential entries separate. The runner can give the same address and certificate as environment variables instead of the export file: `FARISTOL_URL` (or `FARISTOL_HOST` and `FARISTOL_PORT`) and `FARISTOL_CA_CERT_FILE`, the path to a PEM file with exactly one certificate. An explicit export path wins over the variables. See [connection and recovery](references/connection.md#use-environment-variables).
2. Exchange the credentials at `POST /oauth/token` using HTTP Basic and the form field `grant_type=client_credentials`. Send the returned bearer token on `/v1/` requests. Verify the certificate and address for both calls. Keep credentials, authorization headers, tokens, search text, note content, and attachments out of operational logs. Log the operation name, HTTP status, Faristol error code and request ID when available.
3. Work within the owner's library and notebook grant. `library:read` is required. `notes:write` covers note and attachment changes. `notebooks:write` covers notebook changes. Resolve items by ID and check the destination for moves. Use only disposable library data when running examples.
4. Save the original request and a fresh `Idempotency-Key` for each intended mutation. Use the quoted strong `ETag` as `If-Match` on existing-item writes. Keep retries with the original key, condition and payload. After a stale revision, read again, reconcile the user's change, and send a new request with a fresh key.

Read [connection and recovery](references/connection.md) for a Python client that uses the runner's secret store and for decisions after connection or write errors. Read [operation examples](references/operations.md) for the disposable library walkthrough. For exact schemas, use `docs/api/openapi.yaml` from the Faristol release you are connecting to.
