# Joplin trash and restore round trip

The probe used Joplin Desktop 3.7.24 on Linux. It verified the official AppImage against the release SHA-256 `64d544b8c865b53d975d1cc9438300465be860dfd9b6c7d4bb6f66a9f3777584`. Joplin ran on Xvfb with a new profile and an empty File system sync target in a disposable directory. Bubblewrap isolated the network, PID, IPC and UTS namespaces. Only loopback was available. The probe enabled Clipper with a generated token and removed the profile, target and processes on exit. [Joplin Desktop v3.7.24](https://github.com/laurent22/joplin/releases/tag/v3.7.24)

Each probe tree had a parent notebook, the notebook selected for trash, a nested notebook, a note in each notebook and a third note already in trash. The probe compared stable IDs, titles, parent IDs, Markdown and trash flags. Both trees used the same disposable profile and had separate IDs.

## Web Clipper observations

| Probe | Observed result |
| --- | --- |
| `DELETE /notes/{id}` | Sets a nonzero `deleted_time` and keeps the note's original parent and Markdown. The default listing hides the note. With `include_deleted=1`, it appears. |
| `DELETE /folders/{id}` | Trashes the selected folder and its live descendants. The parent stays live. The note already in trash retained its original stamp. |
| Repeat `DELETE /folders/{id}` | The selected and nested folder deletion stamps changed. The note stamps stayed the same in this fixture. |
| `PUT /folders/{id}` with `{"deleted_time":0}` | Restores the selected folder only. A per-item `PUT` restored the intended descendants while leaving the separately trashed note in trash. |
| `PUT /notes/{id}` with `deleted_time: 0` and another live `parent_id` | Restores and moves the same note in one update. |

The probe used Clipper's query-string token and partial `PUT` behavior. It read objects directly with `fields=id,title,parent_id,deleted_time,updated_time`, plus `body` for notes. It compared default collections with `include_deleted=1`. The latter worked for flat notebook collections in this version. The probe used the default soft deletion and left the permanent-delete option unused. [Joplin Data API](https://joplinapp.org/help/api/references/rest_api/)

## File system procedure

1. Sync the disposable profile with the empty target and locate each item by its `<id>.md` file.
2. Set `deleted_time` to an integer UTC Unix timestamp in milliseconds using atomic file replacement. Advance the file modification time and the serialized `updated_time` and `user_updated_time`. Keep the format's `type_` line last with no final newline.
3. Start a Joplin sync after changing the selected folder file alone. Then change each live descendant's file and sync again. Check flags, listings and the separate trash entry through Clipper after each sync.
4. Set `deleted_time: 0` for the items in the batch and sync again. For a standalone note, verify a trash and restore with an alternate live `parent_id`.

The timestamp formats come from Joplin's item serializer. The probe started sync using the desktop sync button through its private loopback DevTools port. [Joplin v3.7.24 item serializer](https://github.com/laurent22/joplin/blob/v3.7.24/packages/lib/models/BaseItem.ts) · [Local sync format notes](../research/joplin-filesystem-sync.md)

## File system results

| Probe | Observed result |
| --- | --- |
| Initial sync | Joplin exported one item file per note or notebook, including the note already in trash. |
| Change the selected folder file alone | Joplin imported the folder's nonzero trash flag. The child notebook and both previously live notes kept zero trash flags and still appeared in default Clipper listings. |
| Finish writing the subtree | Joplin imported individual changes to the child notebook and both live notes. Default listings then hid all the trashed entries. The older note's trash stamp, IDs, parent IDs, titles and Markdown were preserved. |
| Clear the flags for the batch | Joplin restored the selected notebook and batch descendants to their original relationships. The separately trashed note stayed in trash with its original stamp. |
| Trash and restore a standalone note | Joplin imported the trash flag, then restored the same note when a replacement cleared the flag and set an alternate live parent. |

The combined probe passed 27 assertions and confirmed removal of the temporary profile, sync folder and sandbox processes. It exercised the upstream operations used to choose the contract.

## Locked descendants in Web Clipper

In a disposable Joplin Desktop 3.7.24 profile, a lock-protected live note
disappeared from both the library and notebook note listings. Requesting the
older trash and conflict entries did not bring it back. A direct read by
its known ID still returned `is_locked: 1` and `deleted_time: 0`. Folder
metadata gave no indication that a locked note had been omitted.
[Notes route](https://github.com/laurent22/joplin/blob/v3.7.24/packages/lib/services/rest/routes/notes.ts#L490-L503) ·
[Folder notes route](https://github.com/laurent22/joplin/blob/v3.7.24/packages/lib/services/rest/routes/folders.ts#L27-L35)

A cascade built from those listings can miss a live note. Faristol therefore
[refuses Clipper notebook trash before any upstream writes](README.md#trash-and-restore).
For a recorded restore batch, Faristol can check omitted members by their known
IDs before deciding whether restoration can proceed.

## Consequences for Faristol

Clipper's recursive delete changes several items in one call. A sync-folder change affects one item, and a partially changed subtree is visible upstream. Clipper's item update also restores only one item. Faristol needs to persist the batch membership, confirm each item's intended state and recover any unfinished steps. Parent links and timestamps alone cannot identify every member of an older trash batch. Replay uses Faristol's saved outcome and avoids repeating Clipper's recursive delete. See the [common API rules](README.md).
