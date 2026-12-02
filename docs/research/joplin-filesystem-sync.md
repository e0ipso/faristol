# Joplin sync-folder format

Folio reads and writes the folder that Joplin Desktop uses as its File system
sync target. This document is the format contract for that folder. Each rule
cites Joplin source at commit
[`dc3d14ada27f`](https://github.com/laurent22/joplin/tree/dc3d14ada27fe83436a88d3e7c11be841f85728e)
(2 December 2026). All source paths below are under `packages/lib/` at that
commit. Read the cited lines again before relying on a rule with a newer
Joplin.

[PRD.md](../../PRD.md) makes this folder the primary library. A wrong guess
about these rules can corrupt the user's sync target, so code that reads or
writes the folder follows this document. When Joplin changes, update the pinned
commit and every anchor together.

## Layout

- Every item is a file in the folder root named `<id>.md`, where the id has
  32 characters. Joplin treats a path as an item only when its last segment
  has exactly one dot, a 32-character stem and the `md` extension.
  [BaseItem.ts#L182-L197](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/models/BaseItem.ts#L182-L197)
- `locks`, `.resource` and `temp` are system directories.
  [services/synchronizer/utils/types.ts#L3-L7](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/services/synchronizer/utils/types.ts#L3-L7)
- The file system driver lists only the root, not subdirectories, when it
  looks for changed items.
  [file-api-driver-local.ts#L71-L75](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/file-api-driver-local.ts#L71-L75),
  [fs-driver-node.ts#L115-L117](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/fs-driver-node.ts#L115-L117)
- `info.json` holds `version`, `e2ee`, `activeMasterKeyId` and `masterKeys`
  ([services/synchronizer/syncInfoUtils.ts#L101-L104](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/services/synchronizer/syncInfoUtils.ts#L101-L104)),
  and `appMinVersion`
  ([#L206-L207](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/services/synchronizer/syncInfoUtils.ts#L206-L207)).
- The supported sync version is 3.
  [models/Setting.ts#L306](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/models/Setting.ts#L306)
- The default `appMinVersion` is `3.7.0`.
  [syncInfoUtils.ts#L54](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/services/synchronizer/syncInfoUtils.ts#L54)
- An old target has no `info.json`. Joplin then reads `.sync/version.txt`
  and treats the target as version 1, which needs an upgrade.
  [syncInfoUtils.ts#L147-L156](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/services/synchronizer/syncInfoUtils.ts#L147-L156)

## Item serialization

Joplin writes an item as the title line, a blank line, the body, a blank line,
then one `key: value` property per line. It leaves out the body when the body
is empty. The title line is present whenever the item has a string title.
[BaseItem.ts#L474-L518](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/models/BaseItem.ts#L474-L518)

Joplin reads an item as follows.
[BaseItem.ts#L634-L700](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/models/BaseItem.ts#L634-L700)

- It reads properties upward from the last line and stops at the first blank
  line. A non-blank line without `:` in that block is an error
  ([#L640-L656](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/models/BaseItem.ts#L640-L656)).
- `type_` is required
  ([#L658](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/models/BaseItem.ts#L658)).
- The first line above the properties block is the title. Joplin skips the
  next line and keeps the rest as the body, for notes only
  ([#L661-L666](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/models/BaseItem.ts#L661-L666)).
- Joplin drops keys that its model does not know
  ([#L669](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/models/BaseItem.ts#L669)).
- A non-empty `id` must be 32 hexadecimal characters
  ([#L680-L682](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/models/BaseItem.ts#L680-L682)),
  and it must equal the id in the file name
  ([#L702-L714](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/models/BaseItem.ts#L702-L714)).
  Joplin skips a malformed item and logs it
  ([Synchronizer.ts#L1286-L1288](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/Synchronizer.ts#L1286-L1288)).

Value encoding:
[BaseItem.ts#L422-L471](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/models/BaseItem.ts#L422-L471)

- The body is written as is, with no escaping.
- Other values escape a newline as `\n` and a carriage return as `\r`. A
  literal backslash sequence `\n` or `\r` gets an extra backslash.
- `created_time`, `updated_time`, `sync_time`, `user_created_time` and
  `user_updated_time` use `YYYY-MM-DDTHH:mm:ss.SSSZ` in UTC. A value of 0 is
  written as an empty value
  ([#L423-L425](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/models/BaseItem.ts#L423-L425)).
- `null` and `undefined` are written as an empty value.

Item types (`type_`): Note 1, Folder 2, Resource 4, Tag 5, NoteTag 6,
MasterKey 9, Revision 13.
[BaseModel.ts#L12-L33](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/BaseModel.ts#L12-L33)

## Change detection

The File system target always uses Joplin's enhanced basic delta.
[file-api.ts#L58-L60](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/file-api.ts#L58-L60)

1. Joplin uses each file's mtime as its remote `updated_time`
   ([file-api-driver-local.ts#L45-L50](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/file-api-driver-local.ts#L45-L50)).
   It skips a file whose mtime equals the value it recorded at the last sync
   ([file-api.ts#L553-L566](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/file-api.ts#L553-L566)).
   Any other mtime, older or newer, sends the file to the next step.
2. The File system driver does not claim accurate timestamps, so Joplin reads
   the content of every file that step 1 passed
   ([Synchronizer.ts#L1265](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/Synchronizer.ts#L1265),
   [file-api.ts#L203-L205](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/file-api.ts#L203-L205)).
3. Joplin applies the content only when the `updated_time` property inside
   the file is greater than the local item's `updated_time`. Otherwise it
   records the new sync time and ignores the file.
   [Synchronizer.ts#L1268-L1282](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/Synchronizer.ts#L1268-L1282)

Joplin source says that file system timestamps have a resolution of about one
second, so two changes in the same second can hide each other.
[file-api-driver-local.ts#L6-L13](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/file-api-driver-local.ts#L6-L13)

## Locks

Sync locks are disabled. `LockHandler` sets `enabled_ = false`
([services/synchronizer/LockHandler.ts#L152](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/services/synchronizer/LockHandler.ts#L152)),
and its lock methods throw when it is enabled
([#L207](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/services/synchronizer/LockHandler.ts#L207),
[#L231](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/services/synchronizer/LockHandler.ts#L231),
[#L383](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/services/synchronizer/LockHandler.ts#L383),
[#L461](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/services/synchronizer/LockHandler.ts#L461)).
Joplin's own upload is a plain `writeFile`, not an atomic replace.
[file-api-driver-local.ts#L147-L156](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/file-api-driver-local.ts#L147-L156)

Folio therefore cannot take a lock that Joplin respects. A Joplin sync can run
while Folio writes.

## Deletion

A missing item file means a deleted item. Joplin compares the files in the
folder with the items it knows and marks every missing one as deleted
([file-api.ts#L625-L652](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/file-api.ts#L625-L652)),
then deletes the local copy
([Synchronizer.ts#L1256-L1258](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/Synchronizer.ts#L1256-L1258)).
Every client that syncs to the folder does the same. Two exceptions apply:

- If 90 % or more of the items are missing and the fail-safe is on, Joplin
  stops the sync instead
  ([file-api.ts#L642-L649](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/file-api.ts#L642-L649)).
- A local item with changes that Joplin holds back from upload becomes a
  conflict instead of a deletion
  ([Synchronizer.ts#L1241-L1252](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/Synchronizer.ts#L1241-L1252)).

## End-to-end encryption

An encrypted item keeps only `id`, `note_id`, `tag_id`, `parent_id`,
`share_id`, `updated_time`, `deleted_time`, `type_`, `is_locked` and
`extracted_resource_ids`, plus `encryption_applied: 1` and
`encryption_cipher_text`. It has no title or body in plain text.
[BaseItem.ts#L591-L604](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/models/BaseItem.ts#L591-L604)

Joplin refuses a user-side save of an encrypted item with "Encrypted items
cannot be modified".
[BaseItem.ts#L1174-L1175](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/models/BaseItem.ts#L1174-L1175)

## Conflicts

When Joplin uploads a local change and the remote `updated_time` is greater
than the local `sync_time`, both sides changed. Joplin then handles a conflict.
[Synchronizer.ts#L921-L925](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/Synchronizer.ts#L921-L925)

For a note, Joplin first tries an auto-merge of title and body against the
last synced base. It skips the merge for encrypted or locked notes.
[services/synchronizer/utils/handleConflictAction.ts#L89-L118](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/services/synchronizer/utils/handleConflictAction.ts#L89-L118)
If the merge is not clean, Joplin makes a conflict copy of the local note.
[handleConflictAction.ts#L174](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/services/synchronizer/utils/handleConflictAction.ts#L174)
The `sync.autoMergeConflicts` setting turns auto-merge on by default.
[models/settings/builtInMetadata.ts#L2401-L2402](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/models/settings/builtInMetadata.ts#L2401-L2402)

## Open checks

These items are not verified. Check them against a disposable Joplin Desktop
profile before code depends on them.

- UNVERIFIED: the full list of note fields that Joplin Desktop writes at run
  time. The source has the model field names, but no item file from a real
  profile was inspected.
- UNVERIFIED: how blobs in `.resource` are named, and how they relate to the
  Resource item file.
- UNVERIFIED: what Joplin does with a plain-text item that something other
  than Joplin wrote into a target with E2EE on.
- UNVERIFIED: the default sync interval at run time. The `sync.interval`
  setting defaults to 300 seconds in source
  ([builtInMetadata.ts#L1915-L1916](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/models/settings/builtInMetadata.ts#L1915-L1916)),
  but Joplin Desktop was not observed.
- UNVERIFIED: whether Joplin ever clears `temp/`. Joplin creates it and uses
  it as its temporary directory
  ([Synchronizer.ts#L539](https://github.com/laurent22/joplin/blob/dc3d14ada27f/packages/lib/Synchronizer.ts#L539)).

## What Folio must do

- Write atomically. Write a temporary file, then rename it over the item. Keep
  the temporary file where Joplin never reads it as an item: in `temp/`, or in
  the root with a name that has other than exactly one dot, such as
  `<id>.md.folio-tmp`. The rename must stay on one file system.
- On every write, advance `updated_time` and `user_updated_time` in the file,
  and the file mtime. Joplin skips a file with an unchanged mtime and ignores
  content whose `updated_time` is not newer than its own.
- Give a new item a random 32-character lower-case hexadecimal id.
- Keep every property that Folio does not change, including keys Folio does
  not know, and keep `:/<id>` resource references in the body.
- Never delete or rename an item file. Joplin reads a missing file as a
  deletion on every client.
- Refuse to write when `info.json` has `e2ee` on, when `version` is not 3, or
  when `appMinVersion` is newer than the Joplin version that Folio is
  validated against.
