# Joplin Desktop sync-folder round trip

On 2 December 2026, Faristol edited and created notes directly in a File system
sync folder, and Joplin Desktop 3.7.24 read them back on its next sync. A
same-note edit in both apps ended in a Joplin conflict copy with no lost text.
Faristol refused to write to an encrypted target in both cases that we tested.
This covers the sync-folder rows of [PRD.md](../../PRD.md) (Offline round
trip, Recovery and fidelity). The connected Web Clipper path is in
[joplin-offline-round-trip.md](joplin-offline-round-trip.md). The folder format
rules are in [joplin-filesystem-sync.md](joplin-filesystem-sync.md).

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
