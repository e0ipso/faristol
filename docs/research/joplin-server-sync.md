# Joplin Server sync protocol

Faristol reads and writes a self-hosted Joplin Server account over HTTPS, as a client. This
document lists the protocol facts that Faristol depends on. Each cites Joplin client source at
commit
[`80dea1733bce`](https://github.com/laurent22/joplin/tree/80dea1733bce382728c1f665e3d7728395c257ad)
(Desktop v3.7.27, 20 December 2026). Paths are under `packages/lib/` unless a link names another
package. A claim that client code cannot prove is marked **Unverified**; the loopback fake server
and the Docker check in the plan's Self Validation cover those.

`packages/lib` is AGPL-3.0-or-later
([package.json#L7](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/package.json#L7)),
not MIT as the plan said, and `packages/server` has its own licence. Faristol (GPL-3.0-or-later)
implements the HTTP behaviour described here and copies no Joplin code. Links to server code are
evidence of server behaviour only.

## Requests

- The request URL is the base URL without trailing slashes, `/`, then the API path, so a base URL
  can have a path prefix.
  [JoplinServerApi.ts#L203-L208](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L203-L208)
- Every request except `POST api/sessions` sends the session id in `X-API-AUTH`. Every request
  sends `X-API-MIN-VERSION: 2.6.0`.
  [JoplinServerApi.ts#L178-L184](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L178-L184)
- A JSON body goes with `Content-Type: application/json`, an item upload with
  `application/octet-stream`.
  [JoplinServerApi.ts#L192-L201](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L192-L201),
  [file-api-driver-joplinServer.ts#L195-L199](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L195-L199)
- A failed response with a JSON `error` gives that message; the error code is `code`, or else the
  HTTP status.
  [JoplinServerApi.ts#L245-L298](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L245-L298)

## Session

- Sign-in is `POST api/sessions` with JSON `email` and `password` (Joplin also sends `apiKey`,
  `platform`, `type` and `version`). The response has `id`, the session id, and `user_id`.
  [JoplinServerApi.ts#L75-L124](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L75-L124)
  **Unverified:** whether a server requires the extra fields.
- Client code has no session lifetime, refresh or sign-out call.
  [JoplinServerApi.ts#L86-L115](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L86-L115)
  **Unverified:** the server session lifetime.
- On a 403 the client signs in again with the stored email and password and repeats the request
  once.
  [JoplinServerApi.ts#L324-L338](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L324-L338)
  **Unverified:** the status for a wrong password; the client treats every 403 as a session
  failure.

## Items and paths

A path `p` maps to `api/items/root:/<p>:`; there are no directories. The root holds `<id>.md`
items, `info.json` and `.resource/<id>` blobs.
[file-api-driver-joplinServer.ts#L77-L81](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L77-L81),
[services/synchronizer/utils/types.ts#L3-L7](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/utils/types.ts#L3-L7)

- Metadata: `GET api/items/root:/<p>:` returns `updated_time` and `jop_updated_time`; 404 means no
  item.
  [#L56-L91](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L56-L91)
- Content: `GET api/items/root:/<p>:/content` returns the raw item.
  [#L166-L176](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L166-L176)
- Upload: `PUT api/items/root:/<p>:/content` with the raw body and an optional `share_id` query.
  [#L195-L212](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L195-L212)
- Delete: `DELETE api/items/root:/<p>:`.
  [#L245-L247](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L245-L247)

An item has the [sync-folder serialization](joplin-filesystem-sync.md#item-serialization)
([Synchronizer.ts#L845-L848](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L845-L848)).
`updated_time` is the server time of the stored file; `jop_updated_time` is the item's own
`updated_time`, read by the server from the item. Both are Unix milliseconds.
[file-api.ts#L22-L39](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api.ts#L22-L39)

## Delta

- Joplin finds remote changes only through `GET api/items/root:/:/delta`, with `cursor` when it has
  one. The first sync has no cursor and walks every page.
  [Synchronizer.ts#L1059-L1090](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L1059-L1090)
- The response has `items` (`item_name`, `type`, `updated_time`, `jop_updated_time`), `has_more`
  and an opaque `cursor`, sent back unchanged. `type` 3 is a deletion; no other value is read.
  [file-api-driver-joplinServer.ts#L93-L125](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L93-L125)
  **Unverified:** the create and update values; Faristol treats every other value as "exists".
- Entries under `locks/`, `temp/` and `.resource/`, and names that are not `<32 characters>.md`,
  are dropped.
  [file-api-driver-joplinServer.ts#L101-L116](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L101-L116),
  [Synchronizer.ts#L1135](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L1135)
- The synchronizer saves the cursor after each page and stops when `has_more` is false.
  [Synchronizer.ts#L1340-L1363](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L1340-L1363)
- An invalid cursor fails with code `resyncRequired`; the client drops it and starts again.
  [file-api-driver-joplinServer.ts#L128-L134](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L128-L134)
- The client skips an item whose `jop_updated_time` equals the local `updated_time`, and applies
  content only when its `updated_time` is greater.
  [Synchronizer.ts#L1110-L1124](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L1110-L1124),
  [#L1195-L1204](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L1195-L1204)

## Resources

A resource blob is `.resource/<id>`
([resourceRemotePath.ts#L3-L5](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/utils/resourceRemotePath.ts#L3-L5)).
The client uploads the blob before its `<id>.md`
([Synchronizer.ts#L926-L945](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L926-L945))
and deletes `<id>.md` before the blob
([syncDeleteStep.ts#L36-L42](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/utils/syncDeleteStep.ts#L36-L42)).

## Writes and conflicts

- Uploads are unconditional: no `If-Match` or other precondition.
  [JoplinServerApi.ts#L172-L208](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L172-L208)
- Joplin reads the remote item before the write and handles a conflict when its `updated_time` is
  newer than the local `sync_time`. Client source says a gap stays before the `PUT`.
  [Synchronizer.ts#L808-L869](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L808-L869),
  [#L986-L998](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L986-L998)
- 409, 413 and 422 on an upload are a permanent refusal (`rejectedByTarget`), not a concurrency
  signal. Code `isReadOnly` marks a read-only shared item.
  [file-api-driver-joplinServer.ts#L183-L208](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L183-L208)
- The client stops when a remote `updated_time` is more than one day in the future.
  [Synchronizer.ts#L795-L805](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L795-L805)
- Locks are off: `LockHandler` sets `enabled_ = false` and no client turns it on, so 3.7.27 clients
  write without a lock.
  [LockHandler.ts#L152](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/LockHandler.ts#L152)
  **Unverified:** whether a server refuses a write while an older client holds a lock.

## info.json, encryption and shares

- `info.json` is a root item with `version`, `e2ee` (`{value, updatedTime}`) and `appMinVersion`,
  among others. The supported sync version is 3.
  [syncInfoUtils.ts#L426-L448](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/syncInfoUtils.ts#L426-L448),
  [models/Setting.ts#L306](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/models/Setting.ts#L306)
- An encrypted item has `encryption_applied: 1` and `encryption_cipher_text`; `share_id` stays plain
  text. Joplin refuses a user edit of an encrypted item.
  [models/BaseItem.ts#L582-L595](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/models/BaseItem.ts#L582-L595),
  [#L1161-L1162](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/models/BaseItem.ts#L1161-L1162)
- A note's `share_id` must equal its notebook's.
  [models/Folder.ts#L591-L616](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/models/Folder.ts#L591-L616)
- Joplin sends the `share_id` query only when it uploads a resource blob, and only when the
  resource has a `share_id`. It sends none for `<id>.md`.
  [Synchronizer.ts#L944](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L944),
  [file-api-driver-joplinServer.ts#L195-L199](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L195-L199),
  [ItemUploader.ts#L56-L57](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/ItemUploader.ts#L56-L57)
  The server takes the share of `<id>.md` from its content. A blob has no metadata, so only the
  query can set its share. A new blob without it gets no share, so share members do not get it.
  An upload over an existing blob without it keeps the old share.
  [items.ts#L47-L54](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/server/src/routes/api/items.ts#L47-L54),
  [ItemModel.ts#L688-L731](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/server/src/models/ItemModel.ts#L688-L731),
  [ShareModel.ts#L246-L272](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/server/src/models/ShareModel.ts#L246-L272)
  A user who did not accept the share gets 403, without the code `isReadOnly`.
  [ItemModel.ts#L124-L141](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/server/src/models/ItemModel.ts#L124-L141)
  Faristol sends `share_id` on the `PUT` of a `.resource/<id>` blob whose resource has a
  `share_id`, and on no other upload.
- A self-hosted server at this commit has no read-only shares. It reports `can_write: 1` for every
  share member
  [share_users.ts#L43-L49](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/server/src/routes/api/share_users.ts#L43-L49),
  its write check looks only at accepted membership (link above), and it declares `isReadOnly`
  [errors.ts#L9](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/server/src/utils/errors.ts#L9)
  but a search of `packages/server/src` finds no code that uses it.
  **Unverified:** whether Joplin Cloud or another server version refuses with `isReadOnly`.

## Decision: Joplin Cloud sign-in

Joplin Cloud clients sign in through a browser authorisation flow, not the account email and
password
([SyncTargetJoplinCloud.ts#L67-L76](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/SyncTargetJoplinCloud.ts#L67-L76)).
Decided on 2026-12-26: this plan delivers self-hosted Joplin Server only, and Joplin Cloud moves to
a follow-up issue.

## Consequences for Faristol

- Sign in with `POST api/sessions`. With the password in the keyring, a 403 renews the session and
  repeats the request once. With the owner-only file fallback (session only), a 403 gives
  `AuthenticationRequired` and a password prompt. Bind `mutationIdentity` to the normalized base
  URL and `user_id`.
- Load and refresh with delta walks, storing the cursor after each applied page.
- Before an upload, read the item and return `StaleRevision` when its `updated_time` differs from
  the loaded value. After the `PUT`, read it back and compare before reporting success.
- Take no sync lock.
- Refuse writes when `info.json` has `e2ee.value` true, a `version` other than 3, or an
  `appMinVersion` newer than the validated Joplin version, and refuse to edit an encrypted item.
- Refuse a note or notebook move, or a restore to another parent, that changes the item's
  `share_id`, instead of rewriting the `share_id` of the item and its descendants.

## Fake server scope

The loopback fixture implements `POST /api/sessions` (403 with JSON `error` for wrong credentials),
`X-API-AUTH` checks (403 for an unknown or expired session), content read and upload for any name,
including names with `/` (an upload sets `jop_updated_time` from an `<id>.md` item), delete on the
item route, and delta with a page size of 2, `type` 3 deletions and `resyncRequired` for an unknown
cursor. It seeds an `info.json` with `e2ee` off, one notebook and three notes. Its test controls
change an item or a note as a second client, delete an item, expire every session, close the socket
and its connections (offline) and listen again, and answer the first read after the next upload
with 503. Tests can read an item's stored bytes and count requests, sign-ins and requests without
`X-API-MIN-VERSION`.

## What Faristol must do

- Send `X-API-AUTH` and `X-API-MIN-VERSION: 2.6.0` on every call after sign-in. Never log the
  password, the session id or `X-API-AUTH`.
- Write items with the sync-folder serialization and no final newline. Set `updated_time` and
  `user_updated_time` to the current time, never a future one.
- Give a new note its notebook's `share_id`. Upload a blob before its `<id>.md`; delete `<id>.md`
  before its blob. Write nothing but `<id>.md` items and `.resource/<id>` blobs.
- Map 401 and 403 to `AuthenticationRequired`, a network failure or 5xx to `BackendUnavailable`,
  and 409, 413, 422 and `isReadOnly` to a refused save that keeps the draft.
- On `resyncRequired`, reload from no cursor. Refuse to write when `info.json` is missing.
