# MCP tools

Use this page only when the runner already has Faristol MCP tools. The bundled Python client works only with the REST API. It cannot get an MCP token or call `/mcp`. Faristol issues an MCP token only for a token request with `resource` set to the exported `url` followed by `/mcp`. An MCP token gets `401` on `/v1/`, and a REST token gets `401` on `/mcp`. The owner connects the MCP client. The steps are in [Connect an MCP client](https://github.com/e0ipso/faristol/blob/main/docs/api/connect-mcp.md).

## Revisions and retries

The update, move, rename and trash tools need `revision`. Get it from `read_note` or `read_notebook`. It is the REST `ETag`, double quotes included. Send it unchanged. After a tool error that starts with `stale_revision:`, read the item again and reconcile the change before you retry.

Send your own `idempotencyKey` on every write tool call. Without one, Faristol makes a new key for each call, and a retry becomes a new write. After `write_unconfirmed` or `operation_in_progress`, send the same call with the same key. Restore is not available over MCP. Use the REST API for it.

## Attachments

Use `list_attachments`, `read_attachment`, `create_attachment_upload` and `unlink_attachment`.

- `read_attachment` returns a PNG, JPEG, GIF or WebP image of up to 1 MiB as image content. For any other file it returns `downloadUrl` and a ticket. Send `GET` to `downloadUrl`.
- `create_attachment_upload` returns `uploadUrl` and a ticket. Send the raw file bytes with `PUT` to `uploadUrl`. Do not use a multipart form.
- Send the ticket only in the `Faristol-Transfer-Ticket` header. Send no `Authorization` header. Trust the exported certificate on these requests too.
- A ticket lives 5 minutes and works once, even if the request fails. Never log a ticket.
- After a lost `PUT` response, call `create_attachment_upload` again with the same `idempotencyKey` and the original arguments. Then send the same bytes with the new ticket.
- After `412 stale_revision` on a transfer, read the note again and request a new ticket.
