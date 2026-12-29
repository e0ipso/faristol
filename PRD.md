# Faristol — Product requirements

**Desktop baseline** — Local-first desktop app for KDE Plasma on Linux.\
**Planned API epic** — Opt-in HTTPS access to the user's Joplin library for automation.

## Product and audience

Faristol is for someone who already keeps a working library in Joplin and wants to read, find, and edit those notes on a KDE desktop. A common task is to find *Gate a video* from a partial memory, check that it belongs to the right project, copy a command, and correct the procedure. The user should be able to do that with the internet disconnected, using their existing notebooks, links, and custom emoji.

Faristol gives each notebook a recognizable cover. Opening it reveals its immediate contents. The same cover, notebook name, and path follow the user into the reader and search preview. A user who remembers where a note lives can browse to it. A user who remembers only a phrase can search the whole library.

The API gives the same user a way to let agent skills search, edit, and organize their library. The user decides when the server runs, where it listens, and what each client can access.

## Design baseline

| Surface | Design to follow | What it specifies |
| --- | --- | --- |
| Library | [Notebook shelf](docs/design/Library.png) · [Dark appearance](<docs/design/Library dark.png>) | Cover grid, notebook names and direct counts, search entry point, resume action |
| Notebook navigation | [Interactive sidebar mockup](<docs/design/Sidebar mockup.html>) · [Branch overview](<docs/design/Notebook hierarchy.png>) | Persistent left sidebar, parent action, child notebooks, direct notes, breadcrumb |
| Reading | [Native note reader](docs/design/Notebook.png) | Reading width, title and date, selectable text, copyable code blocks, tables |
| Search | [Interactive search mockup](<docs/design/Search mockup.html>) | Grouped results, full paths, highlights, preview, open and return |

Where the earlier branch overview and the sidebar mockup differ, use the sidebar mockup. The overview supplies the right-hand shelf. The sidebar is shown inside both branch and leaf notebooks by default. Beside a note or draft, the user can collapse it to a thin rail. Use the search mockup for search behavior and the KDE palette for its production controls.

![Faristol’s top-level notebook shelf in the native KDE prototype](docs/design/Library.png)

## First-release requirements

### 1. Open a local Joplin library

Faristol opens a library from one of three sources: a File system sync folder, Joplin’s local Web Clipper service, or a self-hosted [Joplin Server account](#joplin-server-source). The primary library is the local folder that Joplin Desktop uses as its File system sync target. The user picks that folder, and Faristol reads and writes its item files directly. The [Joplin sync-folder format](docs/research/joplin-filesystem-sync.md) is the contract for those files. Joplin’s local Web Clipper service stays available as a secondary source, which Faristol reaches over loopback with the port and authorization token from Joplin’s settings. The sample library is a test fixture only. Users never see it.

- A user without a Joplin library can click **Start a new library…** on the first-run page and choose an empty folder. Faristol refuses a folder that is missing, not a folder, not writable, or not completely empty, hidden files included. It writes `info.json` without overwriting an existing file, then opens the folder. The user can then create top-level notebooks with **New notebook**, on the shelf and on the empty-library message.

- With a sync folder or the Web Clipper service, opening, searching, reading, and saving work without an internet connection or cloud account. Faristol reads and writes the folder that the user picks. Joplin manages sync and picks up Faristol’s changes on its next sync. With Joplin Server, Faristol talks to the server itself. With the server unreachable, the cached library opens, searches and reads. The [API epic](#automation-api) adds opt-in access for automation.
- A successful save means Faristol wrote the item into the folder atomically, then read it back and verified it. A Joplin Server save is successful only after the server confirms it and Faristol reads it back and verifies it. When Faristol uses the Web Clipper service, it keeps the token in memory for the session and never stores it.
- Faristol keeps its own preferences on a **Configure Faristol** page: the sync folder path, the Web Clipper port, the Joplin Server URL and email, the window state, the notebook and note sort order, the notebook card size, and the text size. The Web Clipper host is loopback and its token is session-only. The active KDE theme provides colors, fonts, icons, and spacing.
- If the folder, the service, or the server is unavailable, the token or sign-in is rejected, or a save fails, identify the problem and allow retry. Keep an unsaved draft available. Never report success for an unverified save. Faristol refuses a folder whose sync target version it does not support and refuses to edit encrypted items. It never deletes or renames item files, except a resource that Faristol stored for an import that ended without a note and that no note links. If a note changed on disk after Faristol loaded it, Faristol keeps the draft and offers a reload. When Joplin syncs a note that also changed elsewhere, Joplin resolves the conflict with its auto-merge or a conflict copy.
- **Sync** loads the changes that other apps made to the open library, without a return to the shelf. A toolbar button on the shelf and in notebooks, the application menu, Ctrl+R, and F5 start it. Sync is not available during an edit, in the Scratchpad, or before Faristol has listed the library. With a sync folder or the Web Clipper service, Sync reads the current content there. It cannot make Joplin upload its pending changes.
- After a sync, the sidebars, search results, previews, and the open note show the current content. The selection, expanded notebooks, and scroll positions stay where the items still exist.
- If the open note was removed or moved to the Trash, close it, show its notebook, and tell the user. If the notebook is gone too, show the shelf. If the open notebook was removed and no note is open, show the shelf and tell the user.
- A sync never replaces or discards a draft. If the note changed, keep the draft and offer a reload. If the note was removed, keep the draft and tell the user.
- A failed sync keeps the library that is on screen. Show the reason if the user started the sync. In a sync folder, keep the row of a file that is not a valid item, and read the file again at the next sync. This is not a failure.

#### Joplin Server source

The user signs in to a self-hosted Joplin Server with its URL, email, and password. The [Joplin Server sync protocol](docs/research/joplin-server-sync.md) is the contract for this source.

- **Offline.** The cached library opens, searches, and reads. A save fails, and Faristol keeps the draft. There is no offline write queue; the user saves again when the server is reachable.
- **Sync.** The library also syncs every minute while the window is active, and when the window becomes active. These automatic syncs stay quiet when they fail. If the server holds an item that Faristol cannot read, a sync that the user started reports it and applies the other changes.
- **Conflicts.** The server has no conditional upload, so Faristol reads the current item before it writes. If the note changed after Faristol loaded it, Faristol keeps the draft and offers a reload. Another client can still write between that read and the upload.
- **Credentials.** Faristol keeps the session token and password in the OS keyring. Without a keyring, an owner-only file holds only the server URL, email, and session token, never the password. When that session expires, Faristol asks for the password again.
- **Transport.** Faristol requires `https://`. It refuses plain `http://` except for loopback addresses.

Out of scope for now:

- Joplin Cloud. It signs in through a browser authorization flow and is deferred to a follow-up issue.
- End-to-end encryption (E2EE). Faristol does not decrypt or edit encrypted items.
- An offline write queue.

### 2. Browse notebooks at any depth

The library shows top-level notebooks. A cover shows the notebook’s title, its configured emoji when present, and separate counts for immediate child notebooks and direct notes. Choosing **None** for notebook card size keeps the colored title panel and omits the cover artwork. **Resume** reopens the last-read note in its notebook.

Opening a notebook with children shows its child covers and its own notes. A notebook containing only notes opens its reader. An empty notebook offers **New note**. A notebook with children and zero direct notes still opens its child shelf.

Inside a notebook, drag the sidebar’s right divider to resize it, or focus the divider and press Left or Right Arrow. Faristol remembers the width as notebook depth changes and across restarts. The toggle at the bottom-left of the sidebar and F9 collapse or expand it beside the reader and editor. The toggle stays visible on the collapsed rail. The note column keeps its reading measure and centres when the sidebar is collapsed or overlaid. In a narrow window, the rail stays beside the note and the expanded sidebar opens over it. Picking a note or pressing Escape closes the overlay without changing the stored visibility choice. Restore defaults restores the default width and shows the sidebar beside notes in wide windows. The parent action sits above the current notebook heading. Below it, **Notebooks** lists immediate children and **Notes** lists direct notes. Omit empty sections. Selecting a child replaces the sidebar contents. Selecting a note changes the reader and retains the sidebar’s scroll position and selected row.

The tree above the current notebook contents shows the library’s notebook hierarchy. Expand or collapse branches independently and select any notebook to open it. The tree highlights the open notebook and reveals its ancestors on navigation. Drag the horizontal divider or use Up and Down Arrow while it has focus to adjust how much space each sidebar section gets.

The breadcrumb starts at **Library** and follows parent IDs through the current notebook. Each level is selectable. When the path exceeds the available width, the **…** control exposes a scrollable, keyboard-accessible path. **Alt+↑** goes up one level. Repeated titles must resolve to the correct notebook by ID.

### 3. Give notebooks a recognizable identity

Ship **at least 20 distinct predefined geometric patterns**. A notebook’s default cover is the pattern and associated artwork palette that its ID deterministically selects. Faristol uses the default when the notebook has no cover override. Keep the assignment stable across restarts, renames, and moves. Repeat that identity on the shelf, in the sidebar header, and in the search preview swatch. Larger libraries can reuse covers, so the notebook title and path remain visible identifiers.

Joplin’s custom notebook emoji is independent of the cover. Show it wherever the notebook is identified by name, including breadcrumbs and search paths. The user can choose another predefined pattern or import a PNG, JPEG, or WebP image from the cover picker. Faristol stores imported images locally for reuse and records each override by notebook ID. The user can remove an imported image from the cover picker; notebooks that used it fall back to their default cover. Cover choices stay in Faristol. Each card has a **Reset cover** action that restores the default cover. The catalog requirement establishes the count and behavior; the remaining artwork can be designed separately.

#### KDE theming

- Let Qt Quick Controls and Kirigami inherit the user's KDE application style and color scheme. Bind custom surfaces to semantic `Kirigami.Theme` roles in their local color set. For example, use the View foreground and background for the reader, and pair the selection highlight with its highlighted-text color for selected results. Keep keyboard focus, disabled controls, links, and search hits distinguishable when the scheme changes at runtime. [KDE guidance on colors and themes](https://develop.kde.org/docs/getting-started/kirigami/style-colors/)
- Use the configured desktop font for controls, the configured monospace font for code, and named icons from the user's icon theme for actions. Scale the serif document headings relative to the user's text size. Use Kirigami spacing and icon-size units in custom layouts so a larger font or display scale leaves labels and controls usable. [Kirigami units](https://api.kde.org/qml-org-kde-kirigami-platform-units.html)
- Confine custom artwork colors to notebook covers, header illustrations, and swatches. Keep text over artwork legible against its paired background. A blue-lined notebook keeps its motif when the user chooses a purple accent. Selecting that notebook uses the system selection styling.

### 4. Search, preview, and return

**Ctrl+K** opens global search from the shelf or reader. Search notebook names, note titles, and note bodies locally. Within each result group, rank title matches ahead of body-only matches. Show the total result count and group hits under **Notes** and **Notebooks**.

- Each note result shows its title, containing notebook path, and a short excerpt. For a body-only hit, show the matching passage even when it occurs late in the note. Highlight matching text. A notebook result shows its name, parent path, and direct note count.
- Selecting a result previews it in place. A note preview shows its content and notebook identity. A notebook preview shows its contents. Arrow keys move the selection. **Enter**, **Open note**, or **Open notebook** opens the selected item. **Back to results** restores the query, selection, and list position.
- At narrow widths, show results and preview one at a time with an explicit return action. A blank query prompts for input. A zero-result query keeps the field editable and offers a clear action.

### 5. Read and edit without losing Joplin content

Render Markdown paragraphs, lists, links, tables, and fenced code. Preserve code whitespace and offer a copy action per block. Internal note links open the target in its actual notebook. The reader shows the title and modification date.

The reader also shows inline #tags, images, video, and attachments:

- An inline `#tag` in the note body renders as a link. Activating it opens a search for that tag.
- An image resource renders inline.
- A video renders as an HTML video player.
- Another attachment renders as an item that the user can open in the desktop's default application.

**New note** or **Ctrl+N** creates a Markdown draft in the current notebook. **Edit note** or **F2** opens a WYSIWYG editor that shows formatting as it will read and saves Markdown. A button bar above the editor applies formatting. The editor has no separate preview in this release. The **Markdown source** button or **Ctrl+Shift+M** switches the editor to the note's raw Markdown in a fixed-width font and back; the editor opens in the last mode the user chose. A video shows in the editor as its Markdown or HTML source, as written. **Save** or **Ctrl+S** saves the title and body, then returns to reading. Canceling a changed draft or closing its window requires an explicit discard decision. A title or body edit preserves the note ID, notebook, tags, resource references, and unrelated metadata. A note that the user opens and saves without changes keeps its body byte for byte.

To attach a file, the user drags it into the editor. Faristol stores the file as a Joplin resource and puts a link to that resource in the note.

Full local Joplin feature coverage remains a longer-term goal. For this release, **Open in Joplin** opens the exact item for history, Joplin tag management, to-do management, and plugin-specific actions. Preserve imported HTML and unsupported markup. Offer read-only presentation or a handoff for content Faristol cannot safely edit. Locked content keeps its existing restrictions. See the [earlier feature inventory](docs/research/joplin-feature-coverage.md) for future local coverage.

### 6. Import documents

**Import** brings a Markdown (`.md`) or Word (`.docx`) file into the library as a new note. A wizard asks for the file, confirms the document type, lets the user choose the target notebook, and shows the title and a preview before it creates the note. Word import converts the document with pandoc when pandoc is installed. Without pandoc, the wizard explains how to install it and offers no Word import.

### 7. Large libraries

Faristol stays responsive with a very large library: 100,000 notes in 5,000 notebooks up to 8 levels deep, 2 GB of Markdown with notes of up to 5 MB, 20,000 resources, tags, and some encrypted items and conflict copies. With such a library open:

- The first shelf paints within 1 s of the start with a warm file cache. With a cold cache, a progress indication shows within 200 ms.
- GUI-thread stalls stay within 100 ms during search and 50 ms while the library loads or the user scrolls or switches notebooks.
- Steady resident memory stays below 400 MB.
- With a warm search index, the first page of search results shows within 200 ms.

The [large library budgets](docs/research/large-library-budgets.md) record how the benchmark measures these budgets and its latest results.

## Release acceptance

| Scenario | Pass condition |
| --- | --- |
| Offline round trip | With external networking unavailable, open a disposable sync folder in Faristol and set a disposable Joplin Desktop profile to sync to the same folder. Create a note, edit it in Faristol, let Joplin sync, then reopen the note in Joplin Desktop. Title, body, notebook, and internal links match. |
| Mixed notebook | Open **🦐 Work › Bravo**. **Procedures** and **Tickets** appear as children, and **Project handoff** appears as a direct note. Open Procedures, switch notes, go up to Bravo, and open Tickets using the sidebar. |
| Deep path | In a 120-level fixture, search for the deepest note, open it, use **Alt+↑** to reach its parent notebook level, and use **…** to jump to the top ancestor. Every ancestor remains reachable in a narrow window. |
| Ambiguous search | Search **Procedures** and distinguish the notebooks under **🦐 Work › Bravo** and **FOSS Dev** by path. Search **premiere** and find **Publishing checklist** by its body. Open it and return to the same result. |
| Notebook identity | Verify at least 20 different motifs. Rename and move a notebook. Its cover assignment and emoji persist. Override a notebook’s cover, then rename it, move it, and restart Faristol; the override persists. Reset the cover, then rename, move, and restart again; the default cover persists. |
| KDE theming | With Faristol open and a search result selected, switch between Breeze Light, Breeze Dark, and a user-defined high-contrast color scheme. Change the desktop accent. The shelf, sidebar, reader, editor, and search preview adopt the new roles without a restart. Selected text and match highlights remain readable, keyboard focus stays visible, and the cover motif stays recognizable. |
| Fonts and icons | Choose a larger desktop font and a different icon theme. Verify that controls and action icons follow those settings, and that navigation, search, and saving remain usable by keyboard at a narrow window width. |
| Keyboard only | Without a mouse, reach and operate every action. Keyboard focus is always visible. Focus is never lost after navigation, after a dialog closes, after search closes, or after the editor closes. |
| Orca | With the Orca screen reader running, every control has a name. Orca announces the current location and selection, and it announces status and error messages. Page and section titles have the heading role. Heading navigation is not required, because Orca 46 has no heading navigation in Qt applications. |
| Recovery and fidelity | Use a disposable sync folder and a disposable Joplin Desktop profile that syncs to it. Interrupt a save, then change a note in Joplin and let it sync while a Faristol draft is open. The draft stays recoverable in both cases. Open a note with tags, an attachment, and plugin markup; verify these survive an unrelated title edit after Joplin syncs again. |
| Large library | Run the large library benchmark (`ctest --test-dir build/dev -L benchmark`) on its generated 100,000-note, 2 GB library. Every budget passes: the first shelf paints within 1 s with a warm cache, progress shows within 200 ms, GUI-thread stalls stay within 100 ms during search and 50 ms during load, scrolling, or notebook switching, steady memory stays below 400 MB, and the first search page shows within 200 ms with a warm index. |

## Automation API

Deliver note, notebook, and attachment management, trash and restore, all three library backends, the published API contract, and agent skills in one release. The API becomes available when the complete contract passes release acceptance.

### API contract and library behavior

- Publish a versioned Faristol HTTPS API with resources such as `/v1/notes` and `/v1/notebooks`. Use Joplin's item IDs, notebook parent relationships, Markdown bodies, and resource links. Faristol defines its own HTTP contract and accepts bearer tokens in the `Authorization` header. Joplin's Web Clipper Data API is the reference for the data model and one upstream backend. It uses a query-string token and its own update and trash conventions. [Joplin Data API](https://joplinapp.org/help/api/references/rest_api/)
- Browse top-level and nested notebooks, list their contents, search notebook names, note titles and note bodies, and read notes by ID. Paginate listings and search. Return stable IDs and enough notebook path information to distinguish duplicate titles. Apply client permissions to all listings, search excerpts, and direct lookups.
- Create and edit notes and move them between notebooks. Create, rename, and move notebooks, including moving a notebook to the root. Reject invalid parents and moves that would create a cycle. Moves and edits preserve item IDs and unrelated fields. A Markdown body replacement can intentionally change its links. Existing restrictions on locked, encrypted, shared, or unsupported content apply through the API.
- Trash and restore notes and notebooks. Before implementing those operations, define what happens to descendants, items already in the trash, and items whose original parent is unavailable. The contract must describe recovery after an interrupted subtree operation. Verify the behavior with a disposable Joplin profile on each backend.
- List and download attachments through a readable note. Upload and link a file to a writable note using the same Joplin resource format as desktop attachments. Allow unlinking a resource from a note. Faristol reports a successful upload once it has verified the file and the saved link. Preserve resources shared by other notes and reuse the existing checks when cleaning up a resource Faristol stored during a failed upload. Document size limits and keep transfer memory bounded. Permanent resource deletion is outside this contract. [Desktop attachment behavior](#5-read-and-edit-without-losing-joplin-content)
- Offer the same API contract, including `ETag` and `If-Match`, for the file-system sync target, Web Clipper, and Joplin Server. Apply the same library rules in the desktop app and API. Reconcile successful changes into the notebook tree and search index and keep any open draft recoverable. A successful response confirms the write to the selected backend. Joplin takes up file-system changes on its own sync schedule. On Joplin Server, a write fails while the server is unreachable.

### Conflicts, retries, and permissions

- Route desktop and API mutations through one write queue in the running Faristol process. Check the current state before committing a change. Return a revision token in the `ETag` header and use `If-Match` on edits and moves so a stale request fails without overwriting newer content. Keep the existing file-system preflight, atomic replacement, and readback verification. Joplin can sync independently while Faristol writes, so test how each backend detects and reports conflicts. [HTTP conditional requests](https://www.rfc-editor.org/rfc/rfc9110.html#section-13.1.1) · [Joplin sync-folder writes and locks](docs/research/joplin-filesystem-sync.md#locks)
- Give retryable operations such as note creation and attachment upload a client-supplied request ID. A retry of the same request returns its outcome without creating a second item. Define what the client sees after an interrupted write and how long Faristol remembers request IDs. Publish stable, machine-readable errors for permission denials, stale revisions, invalid moves, and unavailable backends.
- Default new clients to read-only access within a selected notebook subtree. Grant note writes and notebook-management permissions separately. For a move, check the source and destination and any affected subtree. Authorize attachment access through the note that references it. Bind client grants to the chosen library (for Joplin Server, the server URL and account) so switching libraries cannot expose another library with the old grants.

### API Server settings and authentication

- Add **Configure Faristol → API Server**, using the active KDE theme and standard keyboard and screen-reader behavior. The user starts and stops it. After a successful start, Faristol stores the listen address, the port and the library identity. A separate setting, "Start the API server when Faristol opens", is off by default and is available only after a listener is stored; the page shows the address, port and library that the next launch uses. With it on, at the next launch, once the first library has loaded, Faristol starts the server once, and only if that library is the stored one and the stored address is still an address of this computer. If either check fails, or the bind fails, the server stays stopped, Faristol stores nothing, and the API Server page shows the reason. Stop (on the page or the status icon) stops the server for the session and does not change that setting. Quitting Faristol or switching libraries does not change it either. An upgrade keeps the earlier behavior: the setting starts on if the server would have started at the next launch. The listener stops when Faristol quits. An opt-in background mode (off by default) hides the window on close and keeps the listener running behind a status icon. Quitting from the icon or with the quit shortcut still stops it, and the next launch starts it again as above when the setting is on. On Linux, launching Faristol again raises the running instance. Show its status, effective URL, selected library, and registered clients. A library change must require an explicit choice before Faristol serves the new library.
- Use loopback by default. Allow the user to select a specific local address for LAN or Tailscale access. If that address is unavailable, show an actionable error and keep that listener stopped. For Tailscale, the machine running the agent and the Faristol machine join the same tailnet, and its policy permits the connection. Faristol hosts HTTPS directly on its selected address using Qt HTTP Server and `QSslServer`. This requires neither Tailscale Serve nor a Tailscale integration in Faristol. Public internet exposure is outside the release. [Qt HTTP Server security](https://doc.qt.io/qt-6/qthttpserver-security.html) · [Tailscale device connectivity](https://tailscale.com/docs/how-to/connect-to-devices)
- Provide **Export connection settings** with the HTTPS URL and public certificate the client needs to verify Faristol. Generate the certificate for the selected address, protect its private key, and keep it across restarts. Explain how to refresh the agent's trust if the address or certificate changes. The skill uses this trust for its Faristol connection and stores the client secret separately.
- Faristol issues tokens at `POST /oauth/token` using the OAuth 2.0 client credentials grant over HTTPS. The owner creates a named client locally, selects its grants, and sees its generated secret once. Faristol stores a verifier and issues short-lived opaque bearer tokens. Clients obtain a new token when the current one expires. Rotation invalidates the old secret and its tokens. Revocation takes effect on the next request. Restarting Faristol clears active tokens and preserves client registrations. Rate-limit token requests and keep credentials out of logs. [OAuth 2.0 client credentials](https://www.rfc-editor.org/rfc/rfc6749.html#section-4.4)
- Show recent API mutations in settings with the client, operation, item identifier, time, and outcome. Keep note bodies and credentials out of the activity record.

### Agent skills, future headless host, and distribution

- Publish an OpenAPI contract covering operations, scopes, errors, conditional requests, and retry behavior. Ship agent skills that use the connection export and a client secret from the runner's secret store. Document setup, token exchange, and recovery from stale edits, interrupted requests, or certificate changes. Verify the skills on a disposable library.
- Put library operations and the HTTP server into internal C++ library code that the desktop app can link statically. Keep Qt Quick views, desktop preferences, and the desktop lifecycle in the desktop host. Pass the library, listener configuration, and credential and certificate storage explicitly to the server. An integration test must run the same server under `QCoreApplication` with no display session.
- A future Linux daemon can link the same code, take configuration and administer clients locally, and own its process lifecycle. Shipping the daemon is future work. A daemon and a desktop attached to the same library would need one Faristol write owner or an explicit cross-process coordination design because their in-process queues are independent. The file-system backend gives the daemon a direct path to a library. The Web Clipper backend still needs a Joplin Web Clipper service.
- Raise Faristol's Qt minimum to 6.10 and add Qt HTTP Server to the development and release environments for Kubuntu, Fedora, and Arch. The existing native packages carry the statically linked Faristol code and depend on the distro's Qt HTTP Server and TLS runtime as needed. Choose a GPLv3-compatible project license and update the release license metadata before distribution. Extend the existing clean-install package checks to exercise a loopback HTTPS connection and token exchange with a disposable library. [Qt licensing](https://doc.qt.io/qt-6/licensing.html) · [Package matrix](README.md#packaging)

### API release acceptance

| Scenario | Pass condition |
| --- | --- |
| Library operations and fidelity | Run the note, notebook, search, trash, restore, and attachment contract against each backend using disposable profiles or a loopback fixture as appropriate. Verify Joplin round trips in a disposable profile. Confirm stable IDs, valid tree structure, and preservation of unrelated metadata and resource links. |
| Writes, conflicts, and recovery | Exercise overlapping desktop and API writes, a changed source revision, a failed or retried upload, a repeated create, and an interrupted subtree change. Verify the result against the backend, preserve the open draft, and show changes in Faristol and search. |
| Access and revocation | Verify a read-only client, separate note and notebook write permissions, scoped search and attachments, a blocked cross-subtree move, certificate verification, token expiry, revocation of a live token, and a library switch. |
| Listener and agent skills | Start the API on loopback and confirm explicit LAN and same-tailnet connections using the export and a client secret. Stop the listener and close Faristol. Exercise the configured agent skills on a disposable library and check the activity view for their writes. |
| Headless boundary and native packages | Start the shared server in a display-free test. Build and install each supported native package and complete a verified HTTPS and client-credentials exchange against a disposable library in CI. |

## Delivery state

The **native prototype** demonstrates access to Joplin's local Web Clipper API, the full catalog of 20 cover motifs, nested shelves, breadcrumb overflow, Markdown reading, Markdown source editing, and title search. A 120-level API fixture exercised deep navigation. The **interactive HTML designs** demonstrate persistent sidebar navigation and full-text results with previews. Those interactions, the WYSIWYG editor, attachments, the import wizard, the sort order and card size preferences, and validation against a disposable real Joplin profile are first-release work. The first release reads and writes the File system sync folder directly, so it does not need Joplin Desktop to run. The [Joplin sync-folder format](docs/research/joplin-filesystem-sync.md) records the rules Faristol follows.
