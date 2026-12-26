# Joplin Server and Joplin Cloud sync protocol

Faristol reads and writes a Joplin Server or Joplin Cloud account over HTTPS,
as a client. This document is the protocol contract for that library source.
Each rule cites Joplin client source at commit
[`80dea1733bce`](https://github.com/laurent22/joplin/tree/80dea1733bce382728c1f665e3d7728395c257ad)
(Desktop release v3.7.27, 20 December 2026). On 26 December 2026 this was the
latest stable release tag on `dev`. Source paths below are under
`packages/lib/` at that commit, unless a link names another package. Read the
cited lines again before relying on a rule with a newer Joplin.

This document cites client code only. It links to no `packages/server` code
and copies no code. It marks a claim that client code cannot prove as
**Unverified**. The loopback fake server (task 6) and the Docker check in the
plan's Self Validation must check those claims before code depends on them.

**Status: needs clarification.** Joplin clients do not sign in to Joplin Cloud
with the account email and password. See [Joplin Cloud](#joplin-cloud) and
[Open question: Joplin Cloud sign-in](#open-question-joplin-cloud-sign-in).

## Licence

- `packages/lib` and the `packages/app-*` clients are AGPL-3.0-or-later at
  this commit, not MIT as the plan says. The root licence applies
  AGPL-3.0-or-later to every directory that has no licence file of its own
  ([LICENSE#L1-L10](https://github.com/laurent22/joplin/blob/80dea1733bce/LICENSE#L1-L10)).
  `packages/lib` has no licence file, and its `package.json` says
  `AGPL-3.0-or-later`
  ([package.json#L7](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/package.json#L7)).
  Joplin changed from MIT to AGPL-3.0 in commit `faf0a4ec8dc2`
  (21 December 2022).
- `packages/server` has its own Personal Use License.
- Faristol is GPL-3.0-or-later ([README.md](../../README.md#license)). Faristol
  implements the HTTP behaviour that this document describes. It must not copy
  code from any Joplin package.

## Sync targets

- Joplin Server is sync target 9. Its settings are the server URL
  (`sync.9.path`), "Joplin Server email" (`sync.9.username`) and "Joplin
  Server password" (`sync.9.password`).
  [SyncTargetJoplinServer.ts#L47-L49](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/SyncTargetJoplinServer.ts#L47-L49),
  [#L147-L155](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/SyncTargetJoplinServer.ts#L147-L155),
  [models/settings/builtInMetadata.ts#L356-L395](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/models/settings/builtInMetadata.ts#L356-L395)
- Joplin Cloud is sync target 10. It is not self-hosted.
  [SyncTargetJoplinCloud.ts#L18-L20](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/SyncTargetJoplinCloud.ts#L18-L20),
  [#L38-L40](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/SyncTargetJoplinCloud.ts#L38-L40)
- Both targets use the same API class and file driver, with an empty base
  directory. All paths are at the account root.
  [SyncTargetJoplinServer.ts#L20-L37](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/SyncTargetJoplinServer.ts#L20-L37),
  [SyncTargetJoplinCloud.ts#L87-L95](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/SyncTargetJoplinCloud.ts#L87-L95)
- Joplin Server with SAML (sync target 11) gets its session from
  `GET api/login_with_code/<code>`. It is out of scope for this plan.
  [SyncTargetJoplinServerSAML.ts#L34-L50](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/SyncTargetJoplinServerSAML.ts#L34-L50)

## Requests

- The request URL is the base URL without trailing slashes, then `/`, then the
  API path. So a base URL can have a path prefix.
  [JoplinServerApi.ts#L67-L69](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L67-L69),
  [#L203-L208](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L203-L208)
- Every request except `POST api/sessions` sends the session id in the
  `X-API-AUTH` header. Every request sends `X-API-MIN-VERSION: 2.6.0`, with the
  comment "Need server 2.6 for new lock support".
  [JoplinServerApi.ts#L178-L184](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L178-L184)
  **Unverified:** how an older server reacts to this header.
- A JSON body goes with `Content-Type: application/json` and
  `Content-Length`.
  [JoplinServerApi.ts#L192-L201](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L192-L201)
  An item upload goes with `Content-Type: application/octet-stream`.
  [file-api-driver-joplinServer.ts#L195-L199](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L195-L199)
- A failed response can have a JSON body with `error`. Then the message is
  `error`, and the error code is `code`, or else the HTTP status. For any other
  failed response, the code is the HTTP status. The client also reads
  `Retry-After`, but only the AI client uses that value.
  [JoplinServerApi.ts#L245-L298](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L245-L298)
- The file API repeats a failed call up to 3 times, after waits of 4, 7 and 10
  seconds. It does not repeat 401, 403, `rejectedByTarget`, `isReadOnly`,
  `methodNotSupported` or `failSafe`.
  [file-api-driver-joplinServer.ts#L52-L54](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L52-L54),
  [file-api.ts#L68-L114](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api.ts#L68-L114)
- In debug output, Joplin masks the password and the `X-API-AUTH` value.
  [JoplinServerApi.ts#L132-L148](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L132-L148)

## Session

- The client signs in with `POST api/sessions` and a JSON body with `email`,
  `password`, `apiKey`, `platform`, `type` and `version`.
  [JoplinServerApi.ts#L75-L108](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L75-L108)
  `platform` is 0 (unknown), 1 (Windows), 2 (Linux), 3 (macOS), 4 (Android) or
  5 (iOS). `type` is 0 (unknown), 1 (desktop), 2 (mobile) or 3 (CLI).
  [types.ts#L3-L17](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/types.ts#L3-L17)
- `apiKey` comes from a constant that is an empty string in source, and no
  client code sets it.
  [models/Setting.ts#L311-L313](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/models/Setting.ts#L311-L313)
  **Unverified:** whether release builds set it, and whether a server requires
  `apiKey`, `platform`, `type` or `version`.
- The client reads `id` (the session id) and `user_id` from the response.
  [JoplinServerApi.ts#L43-L46](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L43-L46),
  [#L117-L124](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L117-L124)
- With an empty email or password, the client sends requests with no session.
  [JoplinServerApi.ts#L98-L100](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L98-L100)
- Client code has no session lifetime, no refresh call and no sign-out call.
  The session lives only in process memory, so each app start signs in again.
  [JoplinServerApi.ts#L86-L115](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L86-L115)
  **Unverified:** the server session lifetime.
- When a request fails with 403, the client drops the session, signs in again
  with the stored email and password, and repeats the request once.
  [JoplinServerApi.ts#L324-L338](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L324-L338)
  A 403 while the synchronizer reads `info.json` makes the app ask the user to
  sign in.
  [Synchronizer.ts#L684-L687](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L684-L687)
  **Unverified:** the status that the server returns for a wrong password. The
  client treats every 403 as a session failure.

## Items and paths

- The driver maps a path `p` to `api/items/root:/<p>:`. There are no
  directories, and `mkdir` does nothing.
  [file-api-driver-joplinServer.ts#L77-L81](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L77-L81),
  [#L178-L181](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L178-L181)
- The root holds `<id>.md` items, `info.json`, `.resource/<id>` blobs, and
  `locks/` and `temp/` entries.
  [services/synchronizer/utils/types.ts#L3-L7](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/utils/types.ts#L3-L7),
  [services/synchronizer/utils/resourceRemotePath.ts#L3-L5](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/utils/resourceRemotePath.ts#L3-L5)

The driver uses these calls. Each path is relative to the base URL.

- Metadata: `GET api/items/root:/<p>:`. The client reads `updated_time` and
  `jop_updated_time`. A 404 means that the item does not exist.
  [file-api-driver-joplinServer.ts#L56-L67](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L56-L67),
  [#L83-L91](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L83-L91)
- Content: `GET api/items/root:/<p>:/content`. The body is the raw item. A 404
  means that the item does not exist.
  [#L166-L176](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L166-L176)
- Upload: `PUT api/items/root:/<p>:/content` with the raw body and an optional
  `share_id` query value. The client does not read the response of a single
  upload.
  [#L195-L212](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L195-L212)
- Delete: `DELETE api/items/root:/<p>:`.
  [#L245-L247](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L245-L247)
- Children: `GET api/items/root:/:/children` with an optional `cursor` query
  value. The response has `items` (each with `name`, `updated_time` and
  `jop_updated_time`), `has_more` and `cursor`.
  [#L139-L164](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L139-L164)
- Delta: `GET api/items/root:/:/delta` with an optional `cursor` query value.
  See [Delta](#delta).
- Batch upload: `PUT api/batch_items` with `{"items": [{"name": ..., "body":
  ...}]}`. The response `items` maps each name to a result that can have
  `error`.
  [#L214-L226](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L214-L226),
  [file-api.ts#L17-L20](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api.ts#L17-L20)
- Batch delete: `DELETE api/batch_items` with `{"items": [<path>, ...]}`. An
  old server answers 400 "Not allowed: DELETE".
  [file-api-driver-joplinServer.ts#L228-L243](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L228-L243)

An item has the same serialization as a sync-folder file. The synchronizer
parses downloaded content with the same `BaseItem.unserializeAndValidate`
([Synchronizer.ts#L845-L848](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L845-L848),
[#L1137-L1142](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L1137-L1142)).
See [Item serialization](joplin-filesystem-sync.md#item-serialization).

`updated_time` is the server time of the stored file. `jop_updated_time` is
the item's own `updated_time`, which, as client source says, the server reads
from the item.
[file-api.ts#L22-L39](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api.ts#L22-L39),
[#L193-L205](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api.ts#L193-L205)
Both are Unix times in milliseconds. The client compares `jop_updated_time`
with the local `updated_time`
([Synchronizer.ts#L1195](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L1195)),
and it compares the local `updated_time` with `time.unixMs()`
([#L797](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L797)).

## Delta

- Joplin finds remote changes only through the delta call. The first sync has
  no cursor and walks every page.
  [Synchronizer.ts#L1059-L1090](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L1059-L1090)
  The sync code does not use the children call to find items. The driver
  calls it only to clear the target.
  [file-api-driver-joplinServer.ts#L297-L307](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L297-L307)
- The client sends `cursor` only when it has one. The response has `items`,
  `has_more` and `cursor`. Each item has `item_name`, `type`, `updated_time`
  and `jop_updated_time`.
  [file-api-driver-joplinServer.ts#L93-L125](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L93-L125)
- `type` 3 means that the item was deleted. The client reads no other `type`
  value.
  [#L117-L119](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L117-L119)
  **Unverified:** the values for a create and an update. Faristol treats every
  value other than 3 as "the item exists".
- The client drops entries under `locks/`, `temp/` and `.resource/`
  ([file-api-driver-joplinServer.ts#L101-L116](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L101-L116)),
  and every name that is not `<32 characters>.md`
  ([Synchronizer.ts#L1135](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L1135),
  [models/BaseItem.ts#L183-L191](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/models/BaseItem.ts#L183-L191)).
- The cursor is an opaque string. The client keeps it in a `{cursor}` context
  and sends it back unchanged.
  [file-api-driver-joplinServer.ts#L121-L125](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L121-L125)
  The synchronizer saves the context after it processes each page and stops
  when `has_more` is false. After a cancel, it keeps the previous context.
  [Synchronizer.ts#L1340-L1363](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L1340-L1363)
- An invalid cursor fails with the error code `resyncRequired`. The client then
  drops the cursor and starts again from the beginning.
  [file-api-driver-joplinServer.ts#L128-L134](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L128-L134)
- The client sends no page size. **Unverified:** the server page size.
- The client skips the download when `jop_updated_time` equals the local
  `updated_time`. Otherwise it downloads the content, and it applies the
  content only when its `updated_time` is greater than the local one.
  [Synchronizer.ts#L1110-L1124](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L1110-L1124),
  [#L1195-L1204](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L1195-L1204)
- Client source says that the delta can continue to list a deletion after the
  item is created again.
  [Synchronizer.ts#L1166-L1169](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L1166-L1169)

## Resources

- The blob of a resource is `.resource/<resource id>`, so its content URL is
  `api/items/root:/.resource/<id>:/content`.
  [services/synchronizer/utils/resourceRemotePath.ts#L3-L5](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/utils/resourceRemotePath.ts#L3-L5)
- The client downloads the blob with a content GET into a file.
  [services/ResourceFetcher.ts#L181-L191](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/ResourceFetcher.ts#L181-L191)
- The client uploads the blob first, with the `share_id` query value set to the
  resource's `share_id`. Then it uploads the `<id>.md` item. It skips the blob
  when the blob did not change after the last sync.
  [Synchronizer.ts#L926-L945](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L926-L945),
  [#L964-L969](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L964-L969),
  [services/synchronizer/ItemUploader.ts#L66-L68](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/ItemUploader.ts#L66-L68)
- To delete a resource, the client deletes `<id>.md` first, then
  `.resource/<id>`.
  [services/synchronizer/utils/syncDeleteStep.ts#L36-L42](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/utils/syncDeleteStep.ts#L36-L42)

## Writes and conflicts

- The upload has no conditional form. `PUT` sends only `Content-Type` and the
  optional `share_id`.
  [file-api-driver-joplinServer.ts#L195-L199](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L195-L199)
  The API class sends no `If-Match` or other precondition header.
  [JoplinServerApi.ts#L172-L208](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L172-L208)
- Joplin's own guard is a read before the write. If the remote item exists,
  the client downloads and parses it. If the remote `updated_time` is greater
  than the local `sync_time`, both sides changed, and the client handles a
  conflict instead of an upload.
  [Synchronizer.ts#L808-L869](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L808-L869)
- A gap stays between that read and the `PUT`. Client source describes the
  gap, says that an etag would close it, and leaves it open.
  [Synchronizer.ts#L986-L998](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L986-L998)
- HTTP 409, 413 and 422 on an upload become `rejectedByTarget`, a permanent
  refusal of that item. The synchronizer then marks the item as one it cannot
  sync. A 409 is not a concurrency signal in client code.
  [file-api-driver-joplinServer.ts#L183-L189](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L183-L189),
  [#L202-L204](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L202-L204),
  [Synchronizer.ts#L970-L973](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L970-L973)
- The error code `isReadOnly` means a read-only shared item. The synchronizer
  handles it as a conflict.
  [file-api-driver-joplinServer.ts#L191-L193](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L191-L193),
  [#L206-L208](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L206-L208),
  [Synchronizer.ts#L977-L980](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L977-L980)
- The client stops with an error when a remote item's `updated_time` is more
  than one day in the future.
  [Synchronizer.ts#L795-L805](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L795-L805)

## Locks

- The lock types are Sync (1) and Exclusive (2). The client types are Desktop
  (1), Mobile (2) and CLI (3). A lock lives 3 minutes, and the refresh interval
  is 60 seconds.
  [services/synchronizer/LockHandler.ts#L9-L19](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/LockHandler.ts#L9-L19),
  [#L144-L150](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/LockHandler.ts#L144-L150)
- The driver has three lock calls: `POST api/locks` with `type`, `clientType`
  and `clientId`, `DELETE api/locks/<type>_<clientType>_<clientId>`, and
  `GET api/locks`.
  [file-api-driver-joplinServer.ts#L281-L295](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/file-api-driver-joplinServer.ts#L281-L295)
- Lock handling is off. `LockHandler` sets `enabled_ = false`
  ([LockHandler.ts#L152](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/LockHandler.ts#L152)).
  `acquireLock` returns a null lock when the handler is off and throws when it
  is on
  ([#L458-L461](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/LockHandler.ts#L458-L461)).
  The auto-refresh and `releaseLock` do the same
  ([#L380-L383](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/LockHandler.ts#L380-L383),
  [#L477-L480](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/LockHandler.ts#L477-L480)).
  The synchronizer creates the handler and does not turn it on
  ([Synchronizer.ts#L159-L163](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L159-L163)),
  then calls `acquireLock` before it uploads
  ([#L697-L703](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L697-L703)).
  No client code in `packages/lib`, `packages/app-desktop`,
  `packages/app-mobile` or `packages/app-cli` turns it on.
- So Joplin 3.7.27 clients write without a lock. **Unverified:** whether a
  server refuses a write while a lock from an older client exists.

## info.json, encryption and shares

- The client reads `info.json` as an item at the root. If it is missing, the
  client reads `.sync/version.txt` and treats the target as version 1.
  [services/synchronizer/syncInfoUtils.ts#L130-L155](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/syncInfoUtils.ts#L130-L155)
- `info.json` holds `version`, `e2ee`, `activeMasterKeyId`, `masterKeys`,
  `noteLockKey`, `ppk`, `appMinVersion`, `revisionServiceEnabled` and
  `revisionServiceTtlDays`
  ([syncInfoUtils.ts#L436-L448](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/syncInfoUtils.ts#L436-L448)).
  `e2ee`, `activeMasterKeyId`, `ppk` and the two revision settings are
  `{value, updatedTime}` objects
  ([#L426-L431](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/syncInfoUtils.ts#L426-L431),
  [#L488-L496](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/syncInfoUtils.ts#L488-L496)).
  The supported sync version is 3
  ([models/Setting.ts#L306](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/models/Setting.ts#L306)).
- The default `appMinVersion` is `3.7.0`. A client older than `appMinVersion`
  refuses to sync, except in one forward-compatibility case for `3.7.0`.
  [syncInfoUtils.ts#L47](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/syncInfoUtils.ts#L47),
  [#L725-L737](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/synchronizer/syncInfoUtils.ts#L725-L737)
- The config check reads `info.json` first. If it cannot, it writes, reads and
  deletes `testing.txt`.
  [SyncTargetJoplinServer.ts#L106-L139](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/SyncTargetJoplinServer.ts#L106-L139)
- An encrypted item keeps only `id`, `note_id`, `tag_id`, `parent_id`,
  `share_id`, `updated_time`, `deleted_time`, `type_`, `is_locked` and
  `extracted_resource_ids`, plus `encryption_applied: 1` and
  `encryption_cipher_text`
  ([models/BaseItem.ts#L582-L595](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/models/BaseItem.ts#L582-L595)).
  Joplin refuses a user-side edit of an encrypted item
  ([#L1161-L1162](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/models/BaseItem.ts#L1161-L1162)).
- `share_id` stays plain text, also in an encrypted item
  ([models/BaseItem.ts#L584](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/models/BaseItem.ts#L584)).
  Joplin encrypts a shared item with the master key of its share
  ([#L543](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/models/BaseItem.ts#L543),
  [#L564-L566](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/models/BaseItem.ts#L564-L566)).
- A note's `share_id` must equal the `share_id` of its parent notebook. Before
  each sync, clients fix a note that differs and advance its `updated_time`.
  [models/Folder.ts#L591-L616](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/models/Folder.ts#L591-L616),
  [Synchronizer.ts#L513-L517](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/Synchronizer.ts#L513-L517)

## Joplin Cloud

- The API base URL is `https://api.joplincloud.com`, the website is
  `https://joplincloud.com`, and user content is at
  `https://joplinusercontent.com`.
  [models/settings/builtInMetadata.ts#L427-L448](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/models/settings/builtInMetadata.ts#L427-L448)
  On 26 December 2026, `curl https://api.joplincloud.com/api/ping` returned
  HTTP 200 with `{"status":"ok","message":"Joplin Cloud is running"}`. Client
  code does not call `/api/ping`.
- The API class, the driver, the paths, the delta call and the session request
  are the same as for Joplin Server.
  [SyncTargetJoplinCloud.ts#L87-L95](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/SyncTargetJoplinCloud.ts#L87-L95)
- Joplin Cloud has no email or password field. `sync.10.username` and
  `sync.10.password` are not public settings
  ([builtInMetadata.ts#L449-L460](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/models/settings/builtInMetadata.ts#L449-L460)).
  The target does not require a password, because "the new login method makes
  this information useless", and it signs in through its own screen
  ([SyncTargetJoplinCloud.ts#L67-L76](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/SyncTargetJoplinCloud.ts#L67-L76)).

The desktop, mobile and CLI clients sign in to Joplin Cloud as follows:

1. The client makes a random id.
   [app-desktop/gui/JoplinCloudLoginScreen.tsx#L33](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/app-desktop/gui/JoplinCloudLoginScreen.tsx#L33),
   [app-mobile/components/screens/JoplinCloudLoginScreen.tsx#L81](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/app-mobile/components/screens/JoplinCloudLoginScreen.tsx#L81),
   [app-cli/app/command-sync.ts#L94](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/app-cli/app/command-sync.ts#L94)
2. It opens
   `https://joplincloud.com/applications/<id>/confirm?platform=<n>&type=<n>&version=<app version>`
   in a browser. The user signs in on the website and authorises the app.
   [services/joplinCloudUtils.ts#L85-L93](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/joplinCloudUtils.ts#L85-L93),
   [app-desktop/gui/JoplinCloudLoginScreen.tsx#L64-L68](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/app-desktop/gui/JoplinCloudLoginScreen.tsx#L64-L68),
   [app-cli/app/command-sync.ts#L109-L119](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/app-cli/app/command-sync.ts#L109-L119)
3. Every 2 seconds, the desktop and mobile apps call
   `GET https://api.joplincloud.com/api/application_auth/<id>` with the header
   `X-JOPLIN-CUSTOM-API-KEY` (the constant `sync.10.apiKey`, empty in source).
   The CLI calls it once, after the user answers yes.
   [services/joplinCloudUtils.ts#L104-L116](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/joplinCloudUtils.ts#L104-L116),
   [app-desktop/gui/JoplinCloudLoginScreen.tsx#L27-L54](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/app-desktop/gui/JoplinCloudLoginScreen.tsx#L27-L54),
   [app-mobile/components/screens/JoplinCloudLoginScreen.tsx#L75-L101](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/app-mobile/components/screens/JoplinCloudLoginScreen.tsx#L75-L101)
4. When the JSON `status` is `finished`, the client stores `id` as the username
   and `password` as the password. Then it creates a session with them through
   `POST api/sessions`.
   [services/joplinCloudUtils.ts#L117-L131](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/joplinCloudUtils.ts#L117-L131),
   [JoplinServerApi.ts#L103-L108](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/JoplinServerApi.ts#L103-L108)
5. A pending id stays after an app restart, and the client checks it again at
   the next start.
   [services/joplinCloudUtils.ts#L95-L98](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/joplinCloudUtils.ts#L95-L98),
   [#L140-L157](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/services/joplinCloudUtils.ts#L140-L157)

So on Joplin Cloud, the `email` and `password` fields of the session request
carry an application id and an application password from the browser flow.
They are not the account email and password. The client keeps the application
password as a secure setting
([builtInMetadata.ts#L455-L460](https://github.com/laurent22/joplin/blob/80dea1733bce/packages/lib/models/settings/builtInMetadata.ts#L455-L460)).

- **Unverified:** whether `POST https://api.joplincloud.com/api/sessions`
  accepts the account email and password. No client code does this for Joplin
  Cloud. Only server code, which this research must not use, or a test with a
  real Joplin Cloud account can show it.
- **Unverified:** whether `application_auth` accepts a client that is not
  Joplin and sends an empty `X-JOPLIN-CUSTOM-API-KEY`.

## Consequences for Faristol

- **Sign-in to self-hosted Joplin Server with URL, email and password:
  supported.** Use `POST api/sessions`, then send `X-API-AUTH` on every call.
  Keep the email and password in the keyring, so a 403 can lead to a new
  session and one repeat of the request. With the token-only fallback, a 403
  gives `AuthenticationRequired` and a new password prompt. Bind
  `mutationIdentity` to the normalized base URL and the session `user_id`.
- **Delta refresh: supported.** Walk `root:/:/delta` from the stored cursor
  until `has_more` is false. Store the cursor after each applied page. On
  `resyncRequired`, drop the cursor and reload from the beginning. The first
  load is a delta walk with no cursor. It gives the first cursor too.
- **Revision check before upload: supported, as a read only.** No conditional
  upload exists, and no lock narrows the race. Read the item content before the
  `PUT`, parse its `updated_time`, and return `StaleRevision` when it differs
  from the loaded value. A metadata read of `jop_updated_time` is cheaper.
  **Unverified:** that the metadata response has `jop_updated_time`. The
  driver maps that field but Joplin's upload path reads the content instead. A
  gap stays between the check and the `PUT`, as in Joplin.
- **Read-back: supported.** After the `PUT`, read the content, parse it, and
  compare it with what Faristol wrote before Faristol reports success.
- **Sync locks: not needed.** Joplin 3.7.27 clients take none, so Faristol
  takes none.
- **Refusal of encrypted libraries and items: supported.** Read `info.json`.
  Refuse writes when `e2ee.value` is true, when `version` is not 3, or when
  `appMinVersion` is newer than the validated Joplin version. Refuse to edit an
  item with `encryption_applied: 1`.
- **Joplin Cloud with email and password: not supported by client evidence.**
  See the open question below.

The plan's unverified recollection, checked against this commit:

- `POST /api/sessions {email, password}` gives `{id}`, sent as `X-API-AUTH`:
  correct. The response also has `user_id`, and Joplin also sends `apiKey`,
  `platform`, `type` and `version`.
- `GET` and `PUT /api/items/root:/<id>.md:/content`: correct.
- Resources at `root:/.resource/<id>:/content`: correct.
- `GET /api/items/root:/:/children`: correct, but Joplin sync does not use it.
- `GET /api/items/root:/:/delta?cursor=...`: correct.
- Locks at `/api/locks`: the calls exist in the driver, but no client uses them
  at this commit.
- `packages/lib` is MIT: incorrect. It is AGPL-3.0-or-later.

## Decision: Joplin Cloud sign-in

Decided on 2026-12-26: option 1. This plan delivers self-hosted Joplin Server
only, and Joplin Cloud moves to a follow-up issue.

The plan expected Joplin Cloud to accept email and password. Client code shows a
browser authorisation flow instead. The options were:

1. Self-hosted Joplin Server only in this plan. Joplin Cloud moves to a
   follow-up issue.
2. Joplin Cloud through the browser flow above. Faristol opens the confirm URL,
   polls `application_auth`, and keeps the application id and password in the
   keyring. Risks: Joplin Cloud can refuse a client that is not Joplin
   (unverified). The flow sends Joplin `platform` and `type` numbers. With no
   keyring, Faristol cannot keep the application password, so each session
   expiry needs the browser flow again.
3. Email and password on Joplin Cloud, only after a test with a real Joplin
   Cloud account shows that `POST api/sessions` accepts them. The test needs
   the user's account.

## Fake server scope

The loopback fixture for task 6 implements only these calls:

- `POST /api/sessions` with JSON `email` and `password`. It ignores other
  fields and returns `{"id": ..., "user_id": ...}`. Wrong credentials give 403
  with a JSON `error`.
- Every other route needs a known `X-API-AUTH`. An unknown or expired session
  gives 403.
- `GET /api/items/root:/<name>:` returns `name`, `updated_time` and
  `jop_updated_time`, or 404.
- `GET /api/items/root:/<name>:/content` returns the raw bytes, or 404.
- `PUT /api/items/root:/<name>:/content` stores the raw body and records an
  optional `share_id`. For `<id>.md` it sets `jop_updated_time` from the
  item's `updated_time`. It returns JSON metadata.
- `DELETE /api/items/root:/<name>:`.
- `GET /api/items/root:/:/delta` with an optional `cursor`. A small page size
  lets tests cover `has_more`. A deletion has `type` 3. An unknown cursor
  fails with JSON `code: "resyncRequired"`.
- `GET /api/items/root:/:/children`, only if Faristol uses it.
- Names that contain `/`, such as `.resource/<id>`, work in every item route.
- Test controls:
  - expire a session
  - answer with 5xx, or close the connection
  - change an item as a second client
  - answer an upload with `isReadOnly` or 413
  - serve an `info.json` with `e2ee` on

The fixture does not need `/api/locks`, `/api/batch_items`, the share routes,
`/api/ping` or `application_auth`, unless the user chooses option 2 above.

## What Faristol must do

- After sign-in, send `X-API-AUTH` and `X-API-MIN-VERSION: 2.6.0` on every
  call.
- Never log the password, the session id or the `X-API-AUTH` header.
- Write items with the
  [sync-folder serialization](joplin-filesystem-sync.md#item-serialization),
  with no final newline.
- On every write, set `updated_time` and `user_updated_time` to the current
  time. Joplin skips an item whose `jop_updated_time` equals its local
  `updated_time`, and ignores content that is not newer. Never write a time in
  the future.
- Give a new note the `share_id` of its parent notebook.
- Upload a resource blob before its `<id>.md`. Delete `<id>.md` before its
  blob.
- Map 401 and 403 to `AuthenticationRequired`. Map a network failure or 5xx to
  `BackendUnavailable`. Map 409, 413, 422 and `isReadOnly` to a refused save
  that keeps the draft.
- On `resyncRequired`, reload from no cursor.
- Refuse to write when `info.json` is missing. Joplin reads a missing
  `info.json` as a new or damaged target.
- Write nothing but `<id>.md` items and `.resource/<id>` blobs.
