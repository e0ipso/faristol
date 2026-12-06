# Faristol API backend parity

## Test setup

The Linux development run used Faristol's CMake `dev` preset and Joplin Desktop
3.7.24. The Joplin x86-64 AppImage matched SHA-256
`64d544b8c865b53d975d1cc9438300465be860dfd9b6c7d4bb6f66a9f3777584`.
Each real-backend run used a new Joplin profile and private Faristol state,
Xvfb and D-Bus. Bubblewrap isolated the network and process namespaces.
Only loopback was available. The file-system run exported the initial
library from Joplin and used Joplin's Synchronize action to import Faristol's
changes. The Clipper run used Joplin's own Data API service. Faristol requests
used its normal HTTPS server and verified the exported certificate.
Joplin readback used its local Data API, including resource downloads.

The fixture run used the same `dev` build and coverage in
`faristol.headless-api-create`, `faristol.headless-api-server` and
`faristol.loopback-api`. Selected ConnectedReader and SyncFolder Qt Quick
cases used the desktop window with an offscreen display. The real-profile
run also opened Faristol's desktop window inside each sandbox. The test tools
removed their profiles, sync targets, temporary files and private caches.

## Coverage and observations

| Scenario | Fixture evidence | Disposable Joplin readback |
| --- | --- | --- |
| Browse, direct reads and search | Both adapters check notebook contents, direct note and notebook reads, cursor paging and search refresh after an edit. | Both adapters return the original Joplin IDs through Faristol and find the edited note in Faristol search. |
| Notebook and note writes | Both adapters check moves, stale revisions, repeated creates, and source and Faristol model readback. | Joplin reads the moved notebook's parent and the created note. Repeating the create leaves one note. An external Joplin edit changes the Faristol revision. A stale Faristol write returns 412. A fresh request changes the title, preserving Joplin's body, author, source URL, parent and ID. |
| Attachments | Both adapters check uploads, size refusal, replay, download, unlink and shared-resource preservation. Recovery cases model an incomplete sync-folder resource and a Clipper link that failed or lost its response. | A stale upload leaves the note and its resources unchanged. A fresh upload and its replay produce one resource ID and link. Joplin reads the exact bytes and resource link after later edits and trash and restore. |
| Desktop overlap | Both desktop fixtures queue an API update, try to save an open draft and check the conflict. They reapply the draft against the latest note and verify the source and Faristol window. | An HTTPS update commits while a desktop draft is open. The next desktop save reports a conflict. Reload and reapply preserve the draft, and Joplin reads the recovered body with the API title. |
| Sync-folder trash and restore | A subtree write stops at a descendant. Intersecting Faristol reads return 503. An out-of-band descendant edit prevents the original request from resuming. After reconciliation, the original key completes the pending steps without changing the already-written parent. | The probe interrupts a Faristol subtree write in a target exported by Joplin and retries that request. Joplin syncs the completed trash and restore. Item files remain present, and Joplin retains IDs, tree relationships, titles, Markdown, resources and earlier trash timestamps. |
| Web Clipper trash and restore | Faristol refuses unverifiable notebook cascades, including a historical batch with an unreadable member. A safely scoped restore changes the requested notebook. | The refusal returns 403 and every tested subtree item retains its original state. Standalone note trash and restore work. Restoring an externally trashed notebook leaves its separately trashed note in trash. |

The real sync-folder interruption stops a per-item write and retries
while the Faristol server is running. The check observes the 503 and partial
file state in Faristol before retry, then imports the confirmed state into
Joplin. A Joplin sync scheduled during the interruption and an OS crash
during a batch were outside this run. The real Clipper scenario exercises
the published refusal, which prevents the cascade from starting.

Joplin's Clipper search initially omitted the new body text after the
desktop save. Faristol search returned the note after Joplin's full-text
index caught up. Faristol's sync-folder search returned the new text from
its own index.

## Fixture entry points

```sh
cmake --preset dev
cmake --build --preset dev --parallel 2 --target faristol faristol-connected-tests faristol-api-create-tests faristol-api-server-tests
ctest --preset dev -V -R '^faristol\.(headless-api-create|headless-api-server|loopback-api)$'
```

The desktop cases cover the queued API update during a desktop save,
fresh-source checks and draft preservation. They live in
[ConnectedReader](../../tests/tst_connected.qml) and
[SyncFolder](../../tests/tst_sync_folder.qml).
The interrupted subtree and recovery refusal live in
[ApiCreateTest](../../tests/apicreatetest.cpp).

See the [disposable file-system round trip](joplin-sync-folder-round-trip.md)
for the sync setup and [locked descendants in Web Clipper](../api/joplin-trash-restore.md#locked-descendants-in-web-clipper)
for the Clipper inventory limitation.
