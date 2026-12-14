# Faristol API operations

Run the snippets with the authenticated `faristol` client from [Connect and recover](connection.md). The variables hold private task data. Run the snippets in a script without echoing requests, responses or local variables.

## Helpers

`send` raises `FaristolError` on an unexpected status. The error names the method and the path without its query, so search text stays out of logs.

```python
import json
from urllib.parse import urlencode
from uuid import uuid4

from faristol import FaristolError

def send(request, expected=200):
    method, path, headers, body = request
    with faristol.request(method, path, headers=headers, body=body) as response:
        if response.status != expected:
            raise FaristolError.from_response(f"{method} {path.split('?')[0]}", response)
        return json.load(response), response.headers

def get(path):
    return send(("GET", path, {}, None))

def items(path, **filters):
    query = dict(filters, limit=50)
    while True:
        page, _ = get(f"{path}?{urlencode(query)}")
        yield from page["items"]
        if page["nextCursor"] is None:
            return
        query["cursor"] = page["nextCursor"]

def mutation(method, path, payload=None, *, etag=None):
    headers = {"Idempotency-Key": str(uuid4())}
    if etag is not None:
        headers["If-Match"] = etag
    body = None
    if payload is not None:
        headers["Content-Type"] = "application/json"
        body = json.dumps(payload).encode("utf-8")
    return method, path, headers, body
```

## Read and search

These calls need only `library:read` and change nothing.

```python
roots = list(items("/v1/notebooks"))
titles = {notebook["id"]: notebook["title"] for notebook in roots}

hits = list(items("/v1/search", q="meeting", field="noteTitle"))
if hits:
    note, note_headers = get(f"/v1/notes/{hits[0]['item']['id']}")
    markdown = note["body"]

recent = list(items("/v1/notes", updatedSince="2026-12-01T00:00:00Z"))
in_project = list(items("/v1/notes", notebookId=roots[0]["id"]))
project_hits = list(items("/v1/search", q="meeting", notebookId=roots[0]["id"]))
```

`GET /v1/notes` lists every visible live note in ID order. `updatedSince` is RFC 3339 with `Z` or an offset and keeps notes updated at or after that time. `urlencode` encodes a `+` in an offset for you. `notebookId` limits results to that notebook and its visible descendants, and works on `/v1/search` too. A bad or hidden `notebookId` returns `404 not_found`. The listing cannot show deletions, so read `/v1/trash` for those.

Each search hit has the note or notebook in `item` and the matched fields in `matchedFields`. `field` is `all`, `notebookTitle`, `noteTitle` or `noteBody`. The default is `all`. A visible root may be the boundary of the grant, not the library root. Read `path.complete` on an item before you treat its path as the full library path. Follow child IDs through `/v1/notebooks/{id}/contents`. Keep all filters and the limit the same as you follow `nextCursor`. If Faristol returns `400 invalid_cursor`, discard the cursor and restart the listing.

## Exercise every write on a disposable library

Use a disposable file-system sync target with a dedicated scope notebook and both write grants. Take `scope_root_id` from the visible roots and match it to the notebook the owner selected. Run the rest of the examples in order.

### Browse the grant

```python
roots = list(items("/v1/notebooks"))
root = next(item for item in roots if item["id"] == scope_root_id)
notebook_path = f"/v1/notebooks/{root['id']}"
notebook, _ = get(notebook_path)
contents = list(items(f"{notebook_path}/contents"))
```

### Create and organize notes and notebooks

```python
shelves = "/v1/notebooks"
source, source_headers = send(mutation("POST", shelves, {
    "title": "Disposable source", "parentId": root["id"],
}), 201)
destination, _ = send(mutation("POST", shelves, {
    "title": "Disposable destination", "parentId": root["id"],
}), 201)
source_path = f"{shelves}/{source['id']}"

renamed, renamed_headers = send(mutation("PATCH", source_path, {
    "title": "Disposable renamed",
}, etag=source_headers["ETag"]))
moved, _ = send(mutation("PATCH", source_path, {
    "parentId": destination["id"],
}, etag=renamed_headers["ETag"]))

search_term = f"faristol-skill-{uuid4().hex}"
created, _ = send(mutation("POST", "/v1/notes", {
    "title": "Disposable note", "body": search_term, "notebookId": source["id"],
}), 201)
note_path = f"/v1/notes/{created['id']}"
hits = list(items("/v1/search", q=search_term, field="noteBody"))
original, original_headers = get(note_path)
```

A subtree client creates notebooks under an authorized parent. Creating or moving a notebook at the library root with `parentId: null` requires a library-wide grant. A note uses `notebookId` for its destination. Search results can include private excerpts.

### Retry and reconcile an edit

Save the complete request in private task storage before the first send. This example discards the first response to simulate the caller losing it, then replays the saved request within Faristol's retry window.

```python
edit = mutation("PATCH", note_path, {"body": original["body"] + "\n\nEdited."},
                etag=original_headers["ETag"])
send(edit)
edited, edited_headers = send(edit)

stale = mutation("PATCH", note_path, {"title": "Disposable revised"},
                 etag=original_headers["ETag"])
error, _ = send(stale, 412)  # The 412 body is the error, with code and requestId.
if error["code"] != "stale_revision":
    raise RuntimeError("Expected stale_revision.")

current, current_headers = get(note_path)
# The example changes only the title. Confirm it still matches the basis of the edit.
if current["title"] != original["title"]:
    raise RuntimeError("Reconcile the current title before editing.")
retitled, retitled_headers = send(mutation("PATCH", note_path, {
    "title": "Disposable revised",
}, etag=current_headers["ETag"]))
moved_note, _ = send(mutation("PATCH", note_path, {
    "notebookId": destination["id"],
}, etag=retitled_headers["ETag"]))
```

To see a write scope denial on a visible note, exchange a narrower token for the same client. Faristol denies the mutation with `403 permission_denied`. Use the original grants again for the remaining disposable operations.

```python
_, scope_headers = get(note_path)
faristol.authenticate(scope="library:read")
denied, _ = send(mutation("PATCH", note_path, {"title": "Denied title"},
                          etag=scope_headers["ETag"]), 403)
if denied["code"] != "permission_denied":
    raise RuntimeError("Expected permission_denied.")
faristol.authenticate()
```

### Upload, download and unlink an attachment

Upload one multipart `file` part. This example uses a small synthetic payload in memory. For larger transfers, use bounded buffers and specify the total multipart `Content-Length` for a streamed upload. Keep the original file bytes and part metadata for a retry. Download through the note's `downloadPath` and choose the local destination yourself. The connection helper uses the exported origin even when handling a path from a response.

```python
from tempfile import TemporaryFile

attachments = f"{note_path}/attachments"
data = b"Disposable attachment.\n"
boundary = uuid4().hex
prefix = (
    f"--{boundary}\r\n"
    'Content-Disposition: form-data; name="file"; filename="sample.txt"\r\n'
    "Content-Type: text/plain\r\n\r\n"
).encode("ascii")
payload = prefix + data + f"\r\n--{boundary}--\r\n".encode("ascii")
_, note_headers = get(note_path)
method, path, headers, _ = mutation("POST", attachments, etag=note_headers["ETag"])
headers["Content-Type"] = f"multipart/form-data; boundary={boundary}"
attachment, upload_headers = send((method, path, headers, payload), 201)
listed = next(item for item in items(attachments) if item["id"] == attachment["id"])

with TemporaryFile() as downloaded, faristol.request("GET", listed["downloadPath"]) as response:
    if response.status != 200:
        raise RuntimeError(f"Download returned HTTP {response.status}.")
    remaining = listed["sizeBytes"]
    while remaining:
        chunk = response.read(min(remaining, 64 * 1024))
        if not chunk:
            raise RuntimeError("Incomplete download.")
        downloaded.write(chunk)
        remaining -= len(chunk)
    if response.read(1):
        raise RuntimeError("Download exceeded the expected size.")
    downloaded.seek(0)
    if downloaded.read(len(data) + 1) != data:
        raise RuntimeError("The disposable download differs from the upload.")

unlinked, _ = send(mutation("DELETE", f"{attachments}/{listed['id']}",
                             etag=upload_headers["Faristol-Note-ETag"]))
```

Unlink uses the attachment route `/v1/notes/{noteId}/attachments/{resourceId}`. Do not build it from `downloadPath`. Unlink removes the references in this note and leaves the resource bytes and any other note's links in place. It returns the saved note.

### Trash and restore

Use the live revision to trash. Use the trash entry's quoted `etag` to restore. The empty JSON object asks Faristol to use the original parent. If that parent is no longer available, resolve an authorized live notebook and pass its ID as `parentId` in a new restore request.

```python
def trash_and_restore(path, item_id, kind):
    _, live_headers = get(path)
    trashed, _ = send(mutation("POST", f"{path}/trash", etag=live_headers["ETag"]))
    entry = next(item for item in items("/v1/trash")
                 if item["kind"] == kind and item["id"] == item_id)
    restored, _ = send(mutation("POST", f"{path}/restore", {}, etag=entry["etag"]))
    return trashed, restored

note_trash, note_restore = trash_and_restore(note_path, created["id"], "note")
shelf_trash, shelf_restore = trash_and_restore(
    f"{shelves}/{destination['id']}", destination["id"], "notebook"
)
```

A file-system notebook trash can include the whole live subtree. Check the intended descendants before starting it. Faristol refuses a Web Clipper notebook trash cascade because Clipper cannot confirm a complete descendant inventory. Individual note trash and restore are available with Clipper permissions. Restoring a Faristol-created notebook batch restores its still-trashed members, subject to authorization and current state.

After the demonstration, have the owner stop the listener and revoke the disposable client. Remove the disposable library, runner secret and private task data.
