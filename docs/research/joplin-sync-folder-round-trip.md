# Joplin Desktop sync-folder round trip

On 2 December 2026, Faristol edited and created notes directly in a File system
sync folder, and Joplin Desktop 3.7.24 read them back on its next sync. A
same-note edit in both apps ended in a Joplin conflict copy with no lost text.
Faristol refused to write to an encrypted target in both cases that we tested.
This covers the sync-folder rows of [PRD.md](../../PRD.md) (Offline round
trip, Recovery and fidelity). The connected Web Clipper path is in
[joplin-offline-round-trip.md](joplin-offline-round-trip.md). The folder format
rules are in [joplin-filesystem-sync.md](joplin-filesystem-sync.md).

The sections from Setup to Evidence and cleanup record that run. A second run
on 6 December 2026 created a notebook and a note in it. See
[Notebook and note round trip (6 December 2026)](#notebook-and-note-round-trip-6-december-2026).

## Setup

- Faristol was built from `e513602a579f93aeb3e6d2de22883bacfe426f46` with
  `cmake --preset dev` and `cmake --build --preset dev`, Qt 6.10.2.
- Joplin Desktop came from the
  [official v3.7.24 release](https://github.com/laurent22/joplin/releases/tag/v3.7.24),
  the latest release on that day. The AppImage SHA-256 was
  `64d544b8c865b53d975d1cc9438300465be860dfd9b6c7d4bb6f66a9f3777584`, the
  published digest. `package.json` in the extracted `app.asar` gave
  `"version": "3.7.24"`.
- Joplin and Faristol ran in one Bubblewrap sandbox with private network, PID,
  IPC and UTS namespaces and a private `/tmp`. `/proc/net/dev` listed only
  `lo`, both route tables were empty, and `curl https://github.com` failed with
  exit code 6. The sandbox had its own Xvfb display, KWin, D-Bus session,
  AT-SPI bus, `HOME` and XDG directories.
- Joplin used a new `--profile` directory. Its `settings.json` set
  `sync.target` to `2` (File system), `sync.2.path` to an empty temporary
  folder, `sync.interval` to `0`, the Web Clipper to start, and a random API
  token. A second new profile synced to a second empty folder for the
  encryption step.
- Faristol's settings file under the temporary `XDG_CONFIG_HOME` named the same
  sync folder, so Faristol opened it at start.
- The Data API created and read the fixtures. Clicks on Joplin's
  **Synchronize** button through the DevTools protocol started each manual
  sync. Faristol was driven with `xte` keys and with
  `docs/tools/orca-check/atspi.py`. A JavaScript function cannot start a sync,
  because the Joplin modules are bundled.
- Joplin still syncs about 15 seconds after a local change when
  `sync.interval` is `0` ("Preparing scheduled sync" in its log). Step 4
  depends on this.

## Steps and results

### 1. Create notes in Joplin and sync

The Data API created the notebook `Round trip`, its child `Field notes`, and
three notes in `Field notes`:

- **Faristol edit target**, with an internal link to **Link destination**, a
  34-byte text attachment, an 8 × 8 PNG image, a fenced Mermaid block, a task
  list, and the tags `fixture-alpha` and `fixture-beta`.
- **Link destination**.
- **Conflict target**, with three lines of text.

The sync reported `createRemote: 11`: two notebooks, three notes, two
resources, two tags and two note-tag links.

### 2. Edit a note and create a note in Faristol

Faristol showed both notebooks. **Ctrl+K** found **Faristol edit target** with the
path `Round trip › Field notes`. In the editor (**F2**), **Ctrl+End**, then a
new paragraph `Paragraph added in Faristol.`, then **Ctrl+S**. The diff of the
item file showed only the new paragraph and new `updated_time` and
`user_updated_time` values. The file still ended with `type_: 1` and no
newline.

**Ctrl+N** in the reader opened "New note in Field notes". The title
`Created in Faristol` and two body paragraphs were typed and saved. Faristol wrote
one new item file with `parent_id` set to `Field notes`, the 31 note keys in
Joplin's order, and `source_application` set to the app ID of the tested
revision. No file stayed in `temp/`.

### 3. Sync Joplin and compare

The sync reported `updateLocal: 1` and `createLocal: 1`. Data API reads after
the sync gave these results:

| Check | Result |
| --- | --- |
| Title and notebook of the edited note | Kept |
| Body of the edited note | Equal to the original body plus `\n\nParagraph added in Faristol.` |
| Internal link, attachment link, image link, Mermaid block | Kept, byte for byte |
| Tags | `fixture-alpha`, `fixture-beta` |
| Resources of the note | The same two IDs. The attachment and image bytes matched the originals. |
| New note | **Created in Faristol** in `Field notes` with the typed body |

A second compare of the sync folder showed that Joplin did not rewrite any
file in this sync. The Joplin log had no `On file` or
`Missing required property` errors.

The new note has no working internal link. The WYSIWYG editor saved typed
Markdown link syntax as text, as
`See \[Link destination\](:/<id>) for details.`, and Faristol has no command to
insert a link. Internal links were checked on the edited note. In a note
created in Faristol, a user cannot add an internal link.

### 4. Edit the same note in both apps

**First attempt: Joplin syncs first.** The Data API changed line one of
**Conflict target** in Joplin. Then Faristol opened the note, appended
` Added by Faristol.` to line three and pressed **Ctrl+S**. Joplin's scheduled
sync had uploaded its change before the save. Faristol showed "This note changed
in the sync folder, so Faristol did not save it. Reload to see the current
version. Your draft stays available." and wrote nothing. **Reload** showed
Joplin's text and kept the draft with **Reapply draft** and **Copy draft**.

**Second attempt: both edits before a sync.** From the reloaded version,
Faristol appended ` Added by Faristol.` to line three and saved. The item file
changed. Directly after that, the Data API changed line one in Joplin to
`Line one edited twice in Joplin.`. The next sync logged `noteConflict: 1`
("both remote and local have changes"). Joplin did not auto-merge the two
edits, although they changed different lines. The results were:

- **Conflict target** holds Faristol's version:
  `Line one edited in Joplin. / Line two from Joplin. / Line three from Joplin. Added by Faristol.`
- A conflict copy with `conflict_original_id` set to **Conflict target**
  holds Joplin's version: `Line one edited twice in Joplin.` and the
  original line three.
- Joplin shows the copy in **Conflicts**. Both edits are kept, so no text is
  lost.

### 5. Encrypted targets

**Encrypted before Faristol opens it.** The second Joplin profile synced to the
second folder. **Enable encryption** in **Options › Encryption** with a
random master password, then two syncs. `info.json` had
`"e2ee":{"value":true,...}` and one master key, and all 9 item files had
`encryption_applied: 1`. Faristol opened the folder read-only:

- Its notebook card read **Encrypted notebook** and each note read
  **Encrypted note**, with "This note is encrypted or locked, so Faristol cannot
  show or edit it."
- **Edit note** was disabled, and **Import** and **New note** were not shown.
  **F2** and **Ctrl+N** did nothing.
- SHA-256 and mtime lists of every file in the folder were equal before and
  after these attempts.

**Encrypted while a Faristol draft is open.** Faristol opened the first folder and
**Faristol edit target**, and a new paragraph was typed without saving. The
first Joplin profile then turned on encryption and synced, so all item files
in that folder were encrypted. **Save** in Faristol showed "The sync folder
`<path>` uses end-to-end encryption, so Faristol opens it read-only. Edit these
notes in Joplin Desktop." The draft stayed in the editor with "Unsaved
changes". The file lists before and after the save attempt were equal, and
no file contained the draft text.

## Problems found

- The confirmation that Faristol shows at the bottom of the window ("Saved",
  "Reloaded the current version") has no message frame. Longer text wraps to
  one word per line and covers the editor border. The cause is likely the
  width that `src/Main.qml` gives the `confirmation` `InlineMessage`,
  `Math.min(implicitWidth, ...)`. JOPL-0177 tracks it.
- A note created in Faristol cannot get an internal link. See step 3. The link
  button in JOPL-0046 is the planned editor command for links.
- Joplin made a conflict copy where an auto-merge of separate lines was
  possible. This is Joplin's behavior, not a Faristol defect, and no text was
  lost.

## Evidence and cleanup

The run kept the Joplin logs, item file snapshots after each step, file hash
lists for both encryption checks, and 26 fixture-only screenshots outside the
checkout. The screenshots show the Faristol reader, editor and conflict banner,
Joplin with the Faristol notes and the conflict, and Joplin's encryption
settings. After the run, the sandbox, both Joplin profiles, both sync
folders, the AppImage and the extracted files were deleted. The user's
Joplin profile and sync folders were not used.

## Notebook and note round trip (6 December 2026)

[GitHub issue #11](https://github.com/e0ipso/faristol/issues/11) reports that a
notebook made in Faristol, and a note made in that notebook, did not appear in
Joplin Desktop. The first run did not create a notebook in Faristol. This run
did, first with the dev build and then with the Flatpak bundle. Neither build
reproduced the issue. After one sync, Joplin Desktop 3.7.24 showed the new
notebook under its parent, and the note in it with its title and body.

### Builds

- Dev build: `9f7a468e7ac435b87b4595773970e181976723ca`, built from
  `git archive` outside the checkout with the dev preset (target `faristol`
  only), Qt 6.10.2. The host has no development packages for Qt HTTP Server,
  Qt WebSockets or OpenSSL, so the build used copies of them outside the system
  directories. The binary SHA-256 was
  `ef7faff11fb59e84dd3ff3268814eae3a42950bf04f6a5ac723be15aa3c53a8e`.
- Flatpak bundle: `packaging/flatpak/build.sh` at
  `308ba1fcc5e14d62de2fb825cbe063ecf36ff16e`, with the version `0.1.1`. After
  `9f7a468`, that commit changes only tests and plan files, so the app code is
  the same. The bundle SHA-256 was
  `bc31c48da30775e79c05308871b617afdb0781c94a04a1edb9c5e45ccfbd7702`. The
  OSTree commit was
  `efc80e916573cf86b683417c12a2bff6eb80e8db5bf870ec7854942df9786d2a`. The
  only file system permission of the installed app was
  `xdg-config/kdeglobals:ro`, so the app reached the sync folder only through
  the document portal.
- Joplin Desktop: the same v3.7.24 AppImage as in the first run, SHA-256
  `64d544b8c865b53d975d1cc9438300465be860dfd9b6c7d4bb6f66a9f3777584`.
  `package.json` in `app.asar` gave `"version": "3.7.24"`.
- `git log v0.1.0..HEAD` lists no change to `src/SyncFolderSource.cpp`,
  `src/LibraryCreates.cpp`, `src/Library.cpp` or `src/ApiCreateJournal.cpp`.
  The v0.1.0, v0.1.1 and v0.2.0 releases have the same create and write code.

### Setup changes from the first run

Joplin ran as in the first run. It had a new profile with `sync.target` 2,
`sync.2.path` set to a new empty folder and `sync.interval` 0. It ran in the
offline Bubblewrap sandbox. `/proc/net/dev` listed only `lo`, and
`curl https://github.com` failed with exit code 6. These things changed:

- Inside Bubblewrap, `/sys` is read-only, and `dbus-daemon` stopped with
  "Failed to query AppArmor policy: Read-only file system". The session bus
  and the AT-SPI bus therefore ran with `<apparmor mode="disabled"/>`. The
  session bus also had no service activation, because kglobalaccel5 crashed in
  a loop with it. Two sandbox sessions failed on these problems before Faristol
  wrote anything.
- Faristol opened the folder through **Choose sync folder…** on its first-run
  page, not through a prepared settings file. The dev build showed the KDE
  folder dialog. The Flatpak build showed the KDE portal dialog.
- The Flatpak build did not run in Bubblewrap. This host sets
  `kernel.apparmor_restrict_unprivileged_userns = 1`, so a process in
  Bubblewrap gets no capabilities and cannot mount the FUSE document store.
  Faristol ran on the host network namespace, so it had network access. It had
  a cleared environment and its own `HOME`, XDG directories,
  `XDG_RUNTIME_DIR`, Xvfb display, KWin, AT-SPI and D-Bus session. That bus
  could start only the document portal, the permission store,
  `xdg-desktop-portal`, its KDE backend and the Flatpak session helpers. The
  run did not use the host session bus, the host portals or the host's
  document store at `/run/user/1000/doc`. Joplin stayed in the offline sandbox. The two sessions
  shared only the sync folder.
- The Flatpak bundle was installed in a disposable `FLATPAK_USER_DIR`.

### Steps

Each build had a new Joplin profile and a new sync folder. Faristol got its
clicks and keys through AT-SPI and `xte`, as in the first run.

1. The Data API created a parent notebook in Joplin, and a Joplin sync
   uploaded it.
2. Faristol opened the folder with **Choose sync folder…**. For the Flatpak
   build, see the portal URI problem below.
3. Faristol opened the parent and used **New notebook**. The name was typed,
   then **Create**. Faristol showed "Notebook created".
4. Faristol opened the new notebook and used **New note**. A title and two body
   paragraphs were typed, then **Ctrl+S**. Faristol showed "Saved".
5. Before the Joplin sync, a snapshot kept the file list, the mtimes in
   nanoseconds, the sizes, the SHA-256 values and a copy of each file. For the
   Flatpak build, a second list read the folder from inside the app sandbox,
   at the portal path.
6. A click on **Synchronize** through the DevTools protocol started the Joplin
   sync.
7. The Data API read `GET /folders` and
   `GET /notes/<id>?fields=title,body,parent_id`. Screenshots showed the
   Joplin sidebar and the note.
8. Flatpak build only: Faristol was closed and started again. Then the whole
   portal session stopped, a new one started with the same permission store,
   and Faristol started again.

### Results

| Check | Dev build | Flatpak bundle |
| --- | --- | --- |
| Faristol messages | "Notebook created", then "Saved" | "Notebook created", then "Saved" |
| New notebook file | The same 15 keys, in the same order, as the parent notebook file that Joplin wrote. `parent_id` is the parent. | Same |
| New note file | The 31 note keys in Joplin's order. `parent_id` is the new notebook. | Same |
| File endings | `type_: 2` and `type_: 1`, no final newline | Same |
| mtimes | Later than the last delta timestamp. The notebook mtime equals its `updated_time`. The note mtime is 1 ms later than its `updated_time`. | Later than the last delta timestamp. Each mtime equals its `updated_time`. |
| `temp/` after the save | Empty | Empty. Its mtime changed at the note save, so the write in `temp/` and the rename worked through the portal. |
| App view and real folder | One path for both apps | The same 24 entries with the same mtime in nanoseconds, size and type. The same SHA-256 for all 18 files. |
| Files that the Joplin sync changed | None | None |
| Notebook in Joplin | `Faristol child`, `parent_id` set to `Issue 11 parent` | `Faristol child (Flatpak)`, `parent_id` set to `Issue 11 parent (Flatpak run)` |
| Note in Joplin | `Issue 11 note in Faristol child` with both typed paragraphs, `parent_id` set to the new notebook | `Issue 11 note in Faristol child (Flatpak)` with both typed paragraphs, `parent_id` set to the new notebook |
| Joplin sidebar | The parent expanded with the new notebook under it. The note showed both paragraphs. | Same |
| After a restart | Not tested | Faristol opened the folder again after an app restart and after a new portal session. `flatpak documents` still listed the document with `read write grant-permissions`. |

### Joplin log

The final sync logged these lines in both runs. Only the ids and the timestamp
were different.

```
BasicDelta (enhanced): Report: {"timestamp":<last sync>,"older":0,"newer":2,"equal":10}
Sync: createLocal: remote exists but local does not: (Remote <notebook id>.md)
Sync: createLocal: remote exists but local does not: (Remote <note id>.md)
fetchingTotal: 2
fetchingProcessed: 2
createLocal: 2
Total folders: 3
Total notes: 6
Total resources: 3
checkDisabledSyncItemsNotification: No errors
```

In each whole log, no line had `On file` or `Missing required property`. No
error line had a new id. Joplin had no local item for either id, so it fetched
and created both. This agrees with the change detection rules in
[joplin-filesystem-sync.md](joplin-filesystem-sync.md#change-detection). The
run found no new Joplin rule.

### Problems and deviations

- This run found no Faristol defect, and issue #11 did not reproduce. The
  runs did not test these possible causes. They need details from the
  reporter.
  - Faristol wrote to a folder other than the one Joplin syncs, for example a
    copy, or a folder that another tool syncs between computers.
  - A Joplin sync did not finish.
  - Joplin was a version other than 3.7.24, or used a sync target other than
    File system.
  - The user collapsed the parent notebook in Joplin.
  - A create failed, and the user did not see the message.
- Joplin expanded the parent by default in both runs. In the 3.7.24 bundle,
  Joplin keeps collapsed notebooks in the local setting `collapsedFolderIds`.
  It is not a sync item, so Faristol cannot change it. A parent that the user
  collapsed before can hide a new child notebook.
- **Portal URI, Flatpak build.** The portal dialog returned
  `file://<runtime dir>/doc/4f26810d/sync`. `xdg-desktop-portal` makes this
  URI from the mount point of the document portal, which was in the private
  runtime directory of the test session. Inside the app sandbox, the document
  store is at `/run/user/1000/doc`, so the returned path did not exist there.
  Faristol showed "Faristol cannot find the sync folder <path>" and stored
  nothing. The test then wrote `/run/user/1000/doc/4f26810d/sync`, the path of
  the same document inside the app sandbox, into Faristol's settings file.
  Faristol opened it at start. The document, the app grant and the permissions
  came from the real dialog. In this host's login session, the document portal
  is mounted at `/run/user/1000/doc`, so the dialog would return the path that
  the app sandbox uses. A real login session did not test this.
- When the portal returns a path outside `/run/user/<uid>/doc`, Faristol
  shows an error and writes nothing. The user sees the failure, so this does
  not explain a silent loss.
- `ostree pull-local --untrusted` made hard links from the user's Flatpak
  repository into the disposable installation. It did not copy the objects.
  The object contents did not change. After the disposable installation was
  deleted, the link count of a checked object was 2 again.

### Evidence and cleanup

The runs kept the evidence outside the checkout. It had folder snapshots
after each step, the Joplin logs, the Data API responses, the Faristol logs and
settings files, the test scripts and the Flatpak bundle. It also had 30
screenshots of the disposable sessions, 13 for the dev build and 17 for the
Flatpak build.

After the runs, we deleted the sandboxes, both Joplin profiles, both sync
folders, the session `HOME` and runtime directories, and the disposable Flatpak
installation. We also deleted the AppImage, its extracted files, the source
copy and the build tree. After we wrote this record, we deleted the evidence.
The runs did not use the user's Joplin profile or sync folders. The user's
Flatpak installation and `~/.var/app/com.canpicasoft.faristol` did not change.
