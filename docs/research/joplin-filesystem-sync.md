# Joplin sync-folder format

Faristol reads and writes the folder that Joplin Desktop uses as its File system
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
- `info.json` holds `version`, `e2ee`, `activeMasterKeyId`, `masterKeys` and `ppk`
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

Faristol therefore cannot take a lock that Joplin respects. A Joplin sync can run
while Faristol writes.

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

## Runtime checks with Joplin Desktop

On 2 December 2026 these checks ran against Joplin Desktop 3.7.24 on Linux
x86-64. Before this run, these five items were open. Each item below gives
the steps and what Joplin wrote to the folder.

### Setup

- The [official v3.7.24 release](https://github.com/laurent22/joplin/releases/tag/v3.7.24)
  supplied `Joplin-3.7.24.AppImage`. `sha256sum` gave
  `64d544b8c865b53d975d1cc9438300465be860dfd9b6c7d4bb6f66a9f3777584`, the
  digest that the release publishes. `sha512sum` matched the published
  `Joplin-3.7.24.AppImage.sha512`. `--appimage-extract` unpacked the
  AppImage, and `package.json` in `app.asar` gave `"version": "3.7.24"`.
- Joplin ran in Bubblewrap with private network, PID, IPC and UTS
  namespaces, a private `/tmp`, Xvfb, a private D-Bus session and a temporary
  `HOME`:
  `joplin --no-sandbox --ozone-platform=x11 --profile <tmp>/profile`.
  `/proc/net/dev` in the namespace listed only `lo`, and the IPv4 route table
  was empty. `curl https://github.com` from the namespace failed with exit
  code 6.
- The profile was new and empty except for `settings.json`, which set
  `sync.target` to `2` (File system), `sync.2.path` to an empty temporary
  folder, the Web Clipper to start, and a random API token. It did not set
  `sync.interval`. The first sync uploaded the welcome notes and created
  `info.json`, `locks/`, `temp/`, `.resource/`, `.sync/` and `.lock/`.
  `.sync/` holds `readme.txt` and `version.txt` with the value `2`. `.lock/`
  stayed empty for the whole run.
- The Data API created the fixtures: a notebook, a note that links a
  25-byte text attachment, a to-do, and a tag on the note. The DevTools
  protocol started each manual sync from **File › Synchronize**. Every check
  below read the sync folder directly. After the run, the profile, the sync folder,
  the AppImage and the extracted files were deleted.

### Note fields at run time

The Data API created a note, and a sync uploaded it. Its file had this title,
body and property block, in this order:

```text
Field fixture

Body line.

[fixture-attachment.txt](:/30f197d3d9654fdebafc4cbfc227d632)

id: 159fd2ec659e4fc1b11e4e0cd3747b8d
parent_id: 91d4191c7b92482386030d275642a9e7
created_time: 2026-12-02T09:59:18.818Z
updated_time: 2026-12-02T09:59:18.818Z
is_conflict: 0
latitude: 0.00000000
longitude: 0.00000000
altitude: 0.0000
author:
source_url:
is_todo: 0
todo_due: 0
todo_completed: 0
source: joplin-desktop
source_application: net.cozic.joplin-desktop
application_data:
order: 1796205558819
user_created_time: 2026-12-02T09:59:18.818Z
user_updated_time: 2026-12-02T09:59:18.818Z
encryption_cipher_text:
encryption_applied: 0
markup_language: 1
is_shared: 0
share_id:
conflict_original_id:
master_key_id:
user_data:
deleted_time: 0
is_locked: 0
extracted_resource_ids:
type_: 1
```

In the file, a key with an empty value is `key: `, with one space after the
colon. The block above leaves out those trailing spaces. All seven notes in
the folder, including the to-do and the welcome notes,
had the same 31 keys in the same order. A to-do differs only in values, for
example `is_todo: 1`. The other item types had these keys:

- Folder (`type_: 2`): `id created_time updated_time user_created_time
  user_updated_time encryption_cipher_text encryption_applied parent_id
  is_shared share_id master_key_id icon user_data deleted_time type_`.
- Resource (`type_: 4`): `id mime filename created_time updated_time
  user_created_time user_updated_time file_extension encryption_cipher_text
  encryption_applied encryption_blob_encrypted size is_shared share_id
  master_key_id user_data blob_updated_time ocr_text ocr_details ocr_status
  ocr_error ocr_driver_id is_locked type_`.
- Tag (`type_: 5`): `id created_time updated_time user_created_time
  user_updated_time encryption_cipher_text encryption_applied is_shared
  parent_id user_data type_`.
- NoteTag (`type_: 6`): `id note_id tag_id created_time updated_time
  user_created_time user_updated_time encryption_cipher_text
  encryption_applied is_shared type_`.

`tail -c 12 <id>.md | od -c` showed that every file Joplin wrote ends with
the last value, `type_: 1`, and no newline. A file with a final newline is
not readable. A plain-text note that ended with `type_: 1\n` failed with
`Error: On file <id>.md: Missing required property: type_`. Joplin skipped
it and logged the error on that sync. The same content without the final
newline synced on the next sync. This agrees with the parser, which stops at
the first blank line from the end.

### `.resource` blobs

The blob of a resource is `.resource/<resource id>`, with no extension. The
fixture attachment had the item file `30f197d3d9654fdebafc4cbfc227d632.md`
with `file_extension: txt`, `mime: text/plain` and `size: 25`. The blob was
`.resource/30f197d3d9654fdebafc4cbfc227d632`, and its SHA-256 matched the
original file
(`f955116ddb04ae57cf942d73dd825cf0272c0671733b08848aaba95a40a52723`). The three
PNG resources of the welcome notes followed the same rule. Their items had
`file_extension: png` and their blobs had no extension. With E2EE on, the
blob keeps its name and its content starts with `JED01`.

### Plain-text item in an E2EE target

The check turned on E2EE with **Options › Encryption › Enable encryption** and a
disposable master password. After the next sync, `info.json` had
`"e2ee": {"value": true, ...}` and one master key, and all 15 item files had
`encryption_applied: 1`. In those files the title and body were gone and the
other plain fields were empty.

Then the check wrote a plain-text note with a new id into the folder root. It
had `encryption_applied: 0`, the fixture notebook as `parent_id`, and no
final newline. The next sync logged
`Sync: createLocal: remote exists but local does not`. The Data API then
returned the note with its plain title and body and `encryption_applied: 0`.
Joplin did not change the remote file. Its SHA-256 was the same after that
sync and after one more sync. Then the Data API changed the note body, and a sync
followed. Joplin logged `Sync: updateRemote: local has
changes`, and the remote file then had `encryption_applied: 1` and no
plain-text title or body.

With E2EE on, Joplin accepts a plain-text item and leaves it plain
on the target until a Joplin client changes it. The write rule in
[What Faristol must do](#what-faristol-must-do) still applies. Faristol must not write
plain text into an E2EE target, because the plain text stays on the target.

### Default sync interval

The settings did not set `sync.interval`. After the last manual sync at
10:59:51, Joplin stayed idle. The log then showed `Running background sync on
timer...` and `Starting scheduled sync` at 11:04:51 and at 11:09:51, 300
seconds apart. No other sync started in that time. In **Options ›
Synchronization**, the interval control showed `5 minutes` with the value
`300`.

The default interval at run time is 300 seconds, as the source says.
Joplin Desktop also syncs soon after a change in the app, and when the user
starts a sync. So a Faristol write can show in Joplin a short time after the
write, or up to five minutes later.

### `temp/`

At 10:59:46 the check put three fixtures in `temp/`:

- `temp/159fd2ec659e4fc1b11e4e0cd3747b8d.md.faristol-tmp`, new.
- `temp/faristol-old.tmp`, with its mtime set to 25 November 2026.
- `temp/faristol-subdir/nested.tmp`.

Nine syncs followed. Two of them started on the timer, and one uploaded
every item again with encryption. After all nine, `ls -A temp temp/faristol-subdir`
listed the three fixtures, and `sha256sum` gave the same hashes as before.
The log had no line that names `temp/` or `timeCheck`.

The 3.7.24 bundle (`main-html.bundle.js` in `app.asar`) calls `tempDirName()`
in one place. `fetchRemoteDateOffset_` writes `temp/timeCheck<random>.txt`
and then deletes that one file. The bundle has no code that lists or clears
`temp/`. The only code that removes a folder that contains `temp/` is
`clearRoot`, which deletes the full sync target. That is a user action, not a
part of a normal sync.

Joplin 3.7.24 does not clear `temp/`, and a normal sync does not
delete a Faristol temporary file in `temp/`, during a write or later. A file in
`temp/` is lost only when a user deletes the full sync target. Joplin also
never reads `temp/` as items, because it lists only the folder root.

## What Faristol must do

- Write atomically. Write a temporary file, then rename it over the item. Keep
  the temporary file where Joplin never reads it as an item: in `temp/`, or in
  the root with a name that has other than exactly one dot, such as
  `<id>.md.faristol-tmp`. The rename must stay on one file system.
- On every write, advance `updated_time` and `user_updated_time` in the file,
  and the file mtime. Joplin skips a file with an unchanged mtime and ignores
  content whose `updated_time` is not newer than its own.
- End the file with the last property value and no newline. Joplin skips a
  file that ends with a newline.
- Give a new item a random 32-character lower-case hexadecimal id.
- Keep every property that Faristol does not change, including keys Faristol does
  not know, and keep `:/<id>` resource references in the body.
- Never delete or rename an item file. Joplin reads a missing file as a
  deletion on every client. The one exception is a resource that Faristol
  stored in this session for a Word import that ended without a note, when
  no note links it (JOPL-0194). Faristol then removes `<id>.md` first and
  `.resource/<id>` second, so no client reads a resource item whose file is
  already gone, and Joplin deletes the resource on its next sync.
- Initialize a target only when it is completely empty, hidden files included.
  Write `info.json` through `temp/` with a rename that never overwrites an
  existing file. Faristol writes `version` 3, `e2ee` off, an empty
  `activeMasterKeyId`, an empty `masterKeys` list, a null `ppk` and
  `appMinVersion` `3.7.0`, each setting with `updatedTime` 0. A Joplin profile
  with encryption on wins the timestamp-0 `e2ee` merge. The folder then has
  `e2ee` on, and Faristol opens it read-only.
- Refuse to write when `info.json` has `e2ee` on, when `version` is not 3, or
  when `appMinVersion` is newer than the Joplin version that Faristol is
  validated against.
