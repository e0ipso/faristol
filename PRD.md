# Joplin Folio — Product requirements

**Release scope:** Local-only desktop app for KDE Plasma on Linux.  
**Status:** Design baseline for the first release. The native prototype and interactive mockups demonstrate different parts of the design.

## Product and audience

Folio is for someone who already keeps a working library in Joplin and wants to read, find, and edit those notes on a KDE desktop. A common task is to find *Gate a video* from a partial memory, check that it belongs to the right project, copy a command, and correct the procedure. The user should be able to do that with the internet disconnected, using their existing notebooks, links, and custom emoji.

Folio gives each notebook a recognizable cover. Opening it reveals its immediate contents. The same cover, notebook name, and path follow the user into the reader and search preview. A user who remembers where a note lives can browse to it. A user who remembers only a phrase can search the whole library.

## Design baseline

| Surface | Design to follow | What it specifies |
| --- | --- | --- |
| Library | [Notebook shelf](docs/design/Library.png) · [Dark appearance](<docs/design/Library dark.png>) | Cover grid, notebook names and direct counts, search entry point, resume action |
| Notebook navigation | [Interactive sidebar mockup](<docs/design/Sidebar mockup.html>) · [Branch overview](<docs/design/Notebook hierarchy.png>) | Persistent left sidebar, parent action, child notebooks, direct notes, breadcrumb |
| Reading | [Native note reader](docs/design/Notebook.png) | Reading width, title and date, selectable text, copyable code blocks, tables |
| Search | [Interactive search mockup](<docs/design/Search mockup.html>) | Grouped results, full paths, highlights, preview, open and return |

Where the earlier branch overview and the sidebar mockup differ, use the sidebar mockup. The overview supplies the right-hand shelf. The sidebar is shown inside both branch and leaf notebooks by default. Beside a note or draft, the user can collapse it to a thin rail. Use the search mockup for search behavior and the KDE palette for its production controls.

![Folio’s top-level notebook shelf in the native KDE prototype](docs/design/Library.png)

## First-release requirements

### 1. Open a local Joplin library

Folio’s primary library is the local folder that Joplin Desktop uses as its File system sync target. The user picks that folder, and Folio reads and writes its item files directly. The [Joplin sync-folder format](docs/research/joplin-filesystem-sync.md) is the contract for those files. Joplin’s local Web Clipper service stays available as a secondary source, which Folio reaches over loopback with the port and authorization token from Joplin’s settings. The sample library is a test fixture only. Users never see it.

- Opening, searching, reading, and saving work without an internet connection or cloud account. Folio reads and writes the folder that the user picks. It does not configure or run Joplin’s sync, and it has no remote endpoint, publishing, or collaboration flow in this release. Joplin picks up Folio’s changes on its next sync.
- A successful save means Folio wrote the item into the folder atomically, then read it back and verified it. When Folio uses the Web Clipper service, it keeps the token in memory for the session and never stores it.
- Folio keeps its own preferences on a **Configure Folio** page: the sync folder path, the Web Clipper port, the window state, the notebook and note sort order, and the notebook card size. The token, the host, and the KDE colors, fonts, icons, and spacing are never Folio preferences.
- If the folder or the service is unavailable, the token is rejected, or a save fails, identify the problem and allow retry. Keep an unsaved draft available. Never report success for an unverified save. Folio refuses a folder whose sync target version it does not support and refuses to edit encrypted items. It never deletes or renames item files, except a resource that Folio stored for an import that ended without a note and that no note links. If a note changed on disk after Folio loaded it, Folio keeps the draft and offers a reload. When Joplin syncs a note that also changed elsewhere, Joplin resolves the conflict with its auto-merge or a conflict copy.

### 2. Browse notebooks at any depth

The library shows top-level notebooks. A cover shows the notebook’s title, its configured emoji when present, and separate counts for immediate child notebooks and direct notes. Choosing **None** for notebook card size keeps the colored title panel and omits the cover artwork. **Resume** reopens the last-read note in its notebook.

Opening a notebook with children shows its child covers and its own notes. A notebook containing only notes opens its reader. An empty notebook offers **New note**. A notebook with children and zero direct notes still opens its child shelf.

Inside a notebook, drag the sidebar’s right divider to resize it, or focus the divider and press Left or Right Arrow. Folio remembers the width as notebook depth changes and across restarts. The toggle at the bottom-left of the sidebar and F9 collapse or expand it beside the reader and editor. The toggle stays visible on the collapsed rail. The note column keeps its reading measure and centres when the sidebar is collapsed or overlaid. In a narrow window, the rail stays beside the note and the expanded sidebar opens over it. Picking a note or pressing Escape closes the overlay without changing the stored visibility choice. Restore defaults restores the default width and shows the sidebar beside notes in wide windows. The parent action sits above the current notebook heading. Below it, **Notebooks** lists immediate children and **Notes** lists direct notes. Omit empty sections. Selecting a child replaces the sidebar contents. Selecting a note changes the reader and retains the sidebar’s scroll position and selected row.

The tree above the current notebook contents shows the library’s notebook hierarchy. Expand or collapse branches independently and select any notebook to open it. The tree highlights the open notebook and reveals its ancestors on navigation. Drag the horizontal divider or use Up and Down Arrow while it has focus to adjust how much space each sidebar section gets.

The breadcrumb starts at **Library** and follows parent IDs through the current notebook. Each level is selectable. When the path exceeds the available width, the **…** control exposes a scrollable, keyboard-accessible path. **Alt+↑** goes up one level. Repeated titles must resolve to the correct notebook by ID.

### 3. Give notebooks a recognizable identity

Ship **at least 20 distinct predefined geometric patterns**. A notebook’s default cover is the pattern and associated artwork palette that its ID deterministically selects. Folio uses the default when the notebook has no cover override. Keep the assignment stable across restarts, renames, and moves. Repeat that identity on the shelf, in the sidebar header, and in the search preview swatch. Larger libraries can reuse covers, so the notebook title and path remain visible identifiers.

Joplin’s custom notebook emoji is independent of the cover. Show it wherever the notebook is identified by name, including breadcrumbs and search paths. The user can choose another predefined pattern or import a PNG, JPEG, or WebP image from the cover picker. Folio stores imported images locally for reuse and records each override by notebook ID. Cover choices stay in Folio. Each card has a **Reset cover** action that restores the default cover. The catalog requirement establishes the count and behavior; the remaining artwork can be designed separately.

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

**New note** or **Ctrl+N** creates a Markdown draft in the current notebook. **Edit note** or **F2** opens a WYSIWYG editor that shows formatting as it will read and saves Markdown. A button bar above the editor applies formatting. The editor has no separate preview in this release. A video shows in the editor as its Markdown or HTML source, as written. **Save** or **Ctrl+S** saves the title and body, then returns to reading. Canceling a changed draft or closing its window requires an explicit discard decision. A title or body edit preserves the note ID, notebook, tags, resource references, and unrelated metadata. A note that the user opens and saves without changes keeps its body byte for byte.

To attach a file, the user drags it into the editor. Folio stores the file as a Joplin resource and puts a link to that resource in the note.

Full local Joplin feature coverage remains a longer-term goal. For this release, **Open in Joplin** opens the exact item for history, Joplin tag management, to-do management, and plugin-specific actions. Preserve imported HTML and unsupported markup. Offer read-only presentation or a handoff for content Folio cannot safely edit. Locked content keeps its existing restrictions. See the [earlier feature inventory](docs/research/joplin-feature-coverage.md) for future local coverage.

### 6. Import documents

**Import** brings a Markdown (`.md`) or Word (`.docx`) file into the library as a new note. A wizard asks for the file, confirms the document type, lets the user choose the target notebook, and shows the title and a preview before it creates the note. Word import converts the document with pandoc when pandoc is installed. Without pandoc, the wizard explains how to install it and offers no Word import.

### 7. Large libraries

Folio stays responsive with a very large library: 100,000 notes in 5,000 notebooks up to 8 levels deep, 2 GB of Markdown with notes of up to 5 MB, 20,000 resources, tags, and some encrypted items and conflict copies. With such a library open:

- The first shelf paints within 1 s of the start with a warm file cache. With a cold cache, a progress indication shows within 200 ms.
- The GUI thread never stalls for more than 50 ms while the library loads, while the user searches, scrolls, or switches notebooks.
- Steady resident memory stays below 400 MB.
- With a warm search index, the first page of search results shows within 200 ms.

The [large library budgets](docs/research/large-library-budgets.md) record how the benchmark measures these budgets and its latest results.

## Release acceptance

| Scenario | Pass condition |
| --- | --- |
| Offline round trip | With external networking unavailable, open a disposable sync folder in Folio and set a disposable Joplin Desktop profile to sync to the same folder. Create a note, edit it in Folio, let Joplin sync, then reopen the note in Joplin Desktop. Title, body, notebook, and internal links match. |
| Mixed notebook | Open **🦐 Work › Bravo**. **Procedures** and **Tickets** appear as children, and **Project handoff** appears as a direct note. Open Procedures, switch notes, go up to Bravo, and open Tickets using the sidebar. |
| Deep path | In a 120-level fixture, search for the deepest note, open it, use **Alt+↑** to reach its parent notebook level, and use **…** to jump to the top ancestor. Every ancestor remains reachable in a narrow window. |
| Ambiguous search | Search **Procedures** and distinguish the notebooks under **🦐 Work › Bravo** and **FOSS Dev** by path. Search **premiere** and find **Publishing checklist** by its body. Open it and return to the same result. |
| Notebook identity | Verify at least 20 different motifs. Rename and move a notebook. Its cover assignment and emoji persist. Override a notebook’s cover, then rename it, move it, and restart Folio; the override persists. Reset the cover, then rename, move, and restart again; the default cover persists. |
| KDE theming | With Folio open and a search result selected, switch between Breeze Light, Breeze Dark, and a user-defined high-contrast color scheme. Change the desktop accent. The shelf, sidebar, reader, editor, and search preview adopt the new roles without a restart. Selected text and match highlights remain readable, keyboard focus stays visible, and the cover motif stays recognizable. |
| Fonts and icons | Choose a larger desktop font and a different icon theme. Verify that controls and action icons follow those settings, and that navigation, search, and saving remain usable by keyboard at a narrow window width. |
| Keyboard only | Without a mouse, reach and operate every action. Keyboard focus is always visible. Focus is never lost after navigation, after a dialog closes, after search closes, or after the editor closes. |
| Orca | With the Orca screen reader running, every control has a name. Orca announces the current location and selection, and it announces status and error messages. Page and section titles have the heading role. Heading navigation is not required, because Orca 46 has no heading navigation in Qt applications. |
| Recovery and fidelity | Use a disposable sync folder and a disposable Joplin Desktop profile that syncs to it. Interrupt a save, then change a note in Joplin and let it sync while a Folio draft is open. The draft stays recoverable in both cases. Open a note with tags, an attachment, and plugin markup; verify these survive an unrelated title edit after Joplin syncs again. |
| Large library | Run the large library benchmark (`ctest --test-dir build/dev -L benchmark`) on its generated 100,000-note, 2 GB library. Every budget passes: the first shelf paints within 1 s with a warm cache, progress shows within 200 ms, no GUI-thread stall exceeds 50 ms during load, search, scrolling, or switching notebooks, steady memory stays below 400 MB, and the first search page shows within 200 ms with a warm index. |

## Delivery state

The **native prototype** demonstrates local API access, the full catalog of 20 cover motifs, nested shelves, breadcrumb overflow, Markdown reading, Markdown source editing, and title search. A 120-level API fixture exercised deep navigation. The **interactive HTML designs** demonstrate persistent sidebar navigation and full-text results with previews. Those interactions, the WYSIWYG editor, attachments, the import wizard, the sort order and card size preferences, and validation against a disposable real Joplin profile are first-release work. The first release reads and writes the File system sync folder directly, so it does not need Joplin Desktop to run. The [Joplin sync-folder format](docs/research/joplin-filesystem-sync.md) records the rules Folio follows.
