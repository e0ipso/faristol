pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as C
import QtQuick.Layouts
import QtQuick.Dialogs as D
import QtCore
import org.kde.kirigami as K
import com.canpicasoft.faristol.markdown
import com.canpicasoft.faristol.library
import "NotebookArtwork.js" as NotebookArtwork
import "MarkdownSections.js" as MarkdownSections
import "SearchText.js" as SearchText
import "ReadableColor.js" as ReadableColor

C.ApplicationWindow {
    id: win
    visible: true
    width: defaultWidth; height: defaultHeight
    minimumWidth: 720; minimumHeight: 510
    title: (current?.title ?? book?.title ?? qsTr("Notebooks")) + " — Faristol"
    K.Theme.colorSet: K.Theme.Window
    color: K.Theme.backgroundColor
    // The desktop font. The window font is this font at the chosen text size (issue #71), and
    // textHeight follows the window font, so nothing here may read textHeight or u. Set baseFont,
    // not font, for another base font: a font set directly drops the text size. The Kirigami
    // default font can include the text size, so this is the font from before TextScale scaled it.
    property font baseFont: TextScale.desktopFont
    font: TextScale.scaled(baseFont, textScale)
    // The desktop small and fixed-width fonts at the chosen text size (issue #71).
    readonly property font smallFont: TextScale.scaled(K.Theme.smallFont, textScale)
    readonly property font fixedFont: TextScale.scaled(K.Theme.fixedWidthFont, textScale)
    readonly property real u: K.Units.gridUnit
    readonly property real textHeight: desktopMetrics.height
    FontMetrics {id:desktopMetrics;font:win.font}
    property bool refreshingIcons: false
    // The sidebar and the toolbar take a little of the system accent over the window color, so
    // the app frame stands apart from the note. Qt gives the Highlight color when the platform
    // sets no accent; the slate only covers a transparent accent.
    readonly property color chromeAccent: palette.accent.a > 0 ? palette.accent : "#4a6b82"
    readonly property color chromeColor: Qt.tint(K.Theme.backgroundColor, Qt.alpha(chromeAccent, 0.08))

    function themedIcon(name: string): string {
        return refreshingIcons ? "" : name
    }

    function refreshIcons() {
        // Qt Quick keeps the resolved image until the icon name changes.
        refreshingIcons = true
        refreshingIcons = false
    }

    // Scratchpad has its own models and storage. The connected library stays open behind it.
    property bool inScratchpad: false
    property string fixtureLastReadBeforeScratchpad: ""
    property string librarySearchStateBeforeScratchpad: "complete"
    // qmllint disable unqualified
    property QtObject faristolApiHost: typeof apiServer !== "undefined" ? apiServer : null
    // Background mode and the status icon (issue #40): the DesktopShell that main.cpp sets as
    // desktopShell, or null. It decides whether the final close pass hides the window or quits.
    property QtObject faristolShell: typeof desktopShell !== "undefined" ? desktopShell : null
    readonly property var viewLibrary: inScratchpad ? library.scratchpad : library
    // qmllint enable unqualified
    // The open library's rows live in C++ models that Library keeps up to date (JOPL-0210). `books`
    // and `notes` are every notebook and every note in the chosen sort orders; get(id), has(id),
    // at(index), count and rows() read them. Bindings that read rows by ID depend on the revisions.
    readonly property var books: win.viewLibrary.notebookRows
    readonly property var notes: win.viewLibrary.noteRows
    readonly property int bookRevision: win.viewLibrary.notebooks.revision
    readonly property int noteRevision: win.viewLibrary.notes.revision
    Binding { target: win.viewLibrary.notebookRows; property: "order"; value: win.notebookOrder }
    Binding { target: win.viewLibrary.shelfRows; property: "order"; value: win.notebookOrder }
    Binding { target: win.viewLibrary.noteRows; property: "order"; value: win.noteOrder }
    Binding { target: win.viewLibrary.contentRows; property: "order"; value: win.noteOrder }
    // The shelf and the notes of the shown notebook, or the top shelf and no notes. The sidebar
    // rows set the parentId of both views.
    Binding { target: win.viewLibrary.sidebarRows; property: "parentId"; value: win.book?.id ?? "" }
    Binding { target: win.viewLibrary.sidebarRows; property: "folderHeading"; value: qsTr("Notebooks") }
    Binding { target: win.viewLibrary.sidebarRows; property: "noteHeading"; value: qsTr("Notes") }
    // The search preview lists the previewed notebook's child notebooks and notes (JOPL-0215).
    Binding { target: win.viewLibrary.previewLines; property: "parentId"; value: previewContents.folder?.id ?? "" }
    Binding { target: win.viewLibrary.previewLines.folderRows; property: "order"; value: win.notebookOrder }
    Binding { target: win.viewLibrary.previewLines.noteRows; property: "order"; value: win.noteOrder }
    // The shelf shows its covers in lines as wide as its columns (JOPL-0214).
    Binding { target: win.viewLibrary.shelfLines; property: "columns"; value: shelfList.cols }
    // Rows that tests inject to open the in-memory fixture library (JOPL-0105). Faristol itself
    // leaves them empty, so it never opens that library.
    property var fixtureBooks: []
    property var fixtureNotes: []
    property var book: null
    property var current: null
    property var openingNote: null
    property int noteOpenRequestId: 0
    property int saveRequestId: 0
    property int pendingSaveId: 0
    readonly property bool noteOpenFailed: openingNote?.failed === true
    readonly property var readerNote: current ?? openingNote?.summary ?? null
    // The current note as the reader draws its body: a first line that repeats the title, such as
    // one that Save took the title from, does not show again under the title.
    readonly property var readerBodyNote: {
        const note = current
        if (typeof note?.body !== "string")
            return note ?? null
        const body = MarkdownSections.withoutTitleLine(note.body, note.title, note.markup_language ?? 1)
        return body === note.body ? note : Object.assign({}, note, {body: body})
    }
    // The note last read in the open library, for Resume. A sync folder or Joplin service library
    // keeps it in resumePrefs under resumeKey, so Resume survives a restart (JOPL-0188); a fixture
    // library keeps it for the session only.
    property string lastReadId: ""
    // The resumePrefs key of the open library, or "" when its Resume is not stored.
    property string resumeKey: ""
    // The focused item when restoreFocus queued its move (see focusTakenSince).
    property Item restoreFocusOrigin: null
    // Where the shown library comes from, as a LibrarySource kind: None, Folder, Service (the Web
    // Clipper service), Scratchpad, or Fixture (rows that only tests inject). It takes the kind of
    // the library that becomes ready; a sync folder sets it while it still opens.
    // `library` routes loading, search indexing and saving to the active source.
    property int librarySource: LibrarySource.None
    readonly property bool serviceLibrary: librarySource === LibrarySource.Service
    // With no library open, the first-run state asks for the sync folder (JOPL-0104).
    readonly property bool firstRun: librarySource === LibrarySource.None
    onFirstRunChanged: if (firstRun) restoreFocus("view")
    // What the shown library's source declares (see Library's capability properties).
    // Notes with real Joplin IDs, so a joplin:// handoff can open them.
    readonly property bool canOpenInJoplin: win.viewLibrary.canOpenInJoplin
    // Edits and new notes. A sync folder saves notes (JOPL-0102, JOPL-0154) unless it uses
    // end-to-end encryption.
    readonly property bool canSaveNotes: win.viewLibrary.canSaveNotes
    readonly property bool canCreateNotebooks: win.viewLibrary.canCreateNotebooks
    // Writes to items in a share. A source whose server enforces shares (Joplin Server) offers
    // them; other sources refuse an item with a share_id.
    readonly property bool canEditShared: win.viewLibrary.canEditShared
    property int connectedPort: 41184
    property bool pending: false
    property bool editing: false
    // The import wizard is saving its note (JOPL-0138).
    property bool importing: false
    readonly property alias importWizard: importer
    property bool creating: false
    property string draftTitleBaseline: ""
    property alias draftBodyBaseline: bodyInput.savedText
    // The save preflight found a newer version of the open note, so Reload is offered (JOPL-0136).
    property bool saveConflicted: false
    // The request ID of a running reload, or 0.
    property int reloadRequestId: 0
    // The draft as it was before a reload replaced the editor text, as {title, body}, or null.
    property var reloadedDraft: null
    // Files dropped on the editor that the library is storing (JOPL-0133), in drop order:
    // {requestId, reservation, file, name}.
    property var attachments: []
    property int attachRequestId: 0
    readonly property bool attaching: attachments.length > 0
    property string problem: ""
    // A brief confirmation, such as "Saved", that hides itself and never takes focus.
    property string confirmation: ""
    // The search field's text. `query` is the term whose results show: a search runs on the
    // search index's worker thread (JOPL-0209), and its results and `query` change together.
    readonly property string typedQuery: findBox.text.trim()
    property string query: ""
    property bool searchActive: false
    property bool searchOpened: false
    property bool searchPreviewRequested: false
    property string searchSelectionQuery: ""
    // The query of searchResults, which changes just before `query`.
    property string resultsQuery: ""
    property var searchSelection: null
    // Where the results were when a result opened, from searchListPosition(), or null for the top.
    property var searchPosition: null
    property int searchPreviewRequest: 0
    property var searchPreviewNote: null
    property bool searchPreviewLoading: false
    property string searchPreviewError: ""
    property string searchState: "complete"
    // The note results arrive a page at a time: searchResults.notes holds the pages loaded so far,
    // and searchNoteTotal counts them all. The matching notebooks show after the last note.
    property var searchResults: ({notes: [], notebooks: []})
    property int searchNoteTotal: 0
    property var searchNotebooks: []
    // The search index was not ready, so the results come from note titles only.
    property bool searchTitlesOnly: false
    property int searchGeneration: 0
    property bool searchLoadingMore: false
    // Return was pressed before the typed text's results arrived (see acceptSearch).
    property bool openWhenShown: false
    readonly property int searchPageSize: 50
    // The editor's link picker searches on its own channel of the index, so the two never cancel
    // each other. It shows the first page of results.
    property var linkMatches: []
    property int linkSearchGeneration: 0
    // Notebook lookups for search rows that moved into a notebook missing from the library list.
    // Their request IDs are negative so they never match a note-open request.
    property var searchNotebookRequests: new Map()
    property int searchNotebookRequestId: 0
    // The status bar's keyboard hint names a shortcut that works in the current mode. The first-run
    // page has no library to act on, so it shows none.
    // The toolbar is short of space: its note actions show their icons only (see Action.shrinks).
    readonly property bool compactToolbar: toolbar.compact
    readonly property string shortcutHint: editing ? qsTr("Ctrl+S  Save")
        : searchActive ? qsTr("Enter  Open · Esc  Close")
        : firstRun ? ""
        : canEdit ? qsTr("F2  Edit note")
        : book ? qsTr("Alt+↑  Parent notebook")
        : qsTr("Ctrl+K  Find")
    // Search and find marks: the theme's highlight color, mixed into the background, so the marked
    // text keeps the text color (JOPL-0144). The current match is stronger and has a border.
    readonly property real matchAlpha: 0.3
    readonly property real currentMatchAlpha: 0.5
    // The names of the 20 cover motifs, in NotebookArtwork's order (see Jacket.qml).
    readonly property var motifNames: [qsTr("Origami ribbons"), qsTr("Chevron traces"), qsTr("Modernist rosettes"),
        qsTr("Isometric cubes"), qsTr("Citrus medallions"), qsTr("Coastal contours"), qsTr("Hydraulic tiles"),
        qsTr("Astrolabe"), qsTr("Herringbone"), qsTr("Stepped terraces"), qsTr("Scallop waves"),
        qsTr("Compass stars"), qsTr("Colonnade arches"), qsTr("Woven plaid"), qsTr("Marquetry kites"),
        qsTr("Stained glass"), qsTr("Sunburst"), qsTr("Greek key"), qsTr("Mountain ridges"), qsTr("Honeycomb")]
    // Readable muted text in the window's colors: dates, paths and other secondary information.
    readonly property color secondaryTextColor: ReadableColor.secondary(K.Theme.textColor, K.Theme.backgroundColor)
    // The text of the Joplin connection action on the toolbar and in the application menu.
    readonly property string connectionText: serviceLibrary ? qsTr("Joplin connection") : qsTr("Connect Joplin")
    // The path of the open sync folder, or "" when the library is not a sync folder.
    property string syncFolderPath: ""
    // The status bar names the open library: the sync folder's name, or the Joplin service's port.
    // The full folder path is its tooltip and accessible description.
    readonly property string libraryLabel: librarySource === LibrarySource.Folder && syncFolderPath
        ? qsTr("%1 · %2").arg(sourceName).arg(syncFolderPath.replace(/[\\/]+$/, "").split(/[\\/]/).pop() || syncFolderPath)
        : serviceLibrary ? qsTr("%1 · port %2").arg(sourceName).arg(connectedPort)
        : sourceName
    readonly property string sourceName: librarySource === LibrarySource.Folder ? qsTr("Sync folder")
        : serviceLibrary ? qsTr("Local Joplin")
        : librarySource === LibrarySource.Server ? qsTr("Joplin Server")
        : ""
    // Faristol never reads or writes the legacy "SampleLibrary" category (JOPL-0105).
    // Connection preferences: the sync folder path and the port of
    // the last successful connection. Tokens and other credentials are never stored, and the host is
    // always the loopback address. Keys are read and written explicitly: declared Settings properties
    // would write every default back whenever one key is missing, which erases stored values.
    // A Joplin Server account adds "source" ("server" while it opens at start, "folder" once a sync
    // folder replaces it), "serverUrl" and "serverEmail". Its session and password stay in Library.
    Settings { id: connectionPrefs; category: "Connection" }
    function storedServerAccount() {
        return {url: String(connectionPrefs.value("serverUrl", "")), email: String(connectionPrefs.value("serverEmail", ""))}
    }
    // The stored account as Configure shows it, "email on host", or "". Settings values do not
    // notify, so the functions that write the account set it.
    property string serverAccountLabel: ""
    function readServerAccountLabel() {
        const account = storedServerAccount()
        const host = /^[a-z]+:\/\/([^/]+)/i.exec(account.url)?.[1] ?? account.url
        serverAccountLabel = account.url && account.email ? qsTr("%1 on %2").arg(account.email).arg(host) : ""
    }
    // The account that Library is signing in to, as {url, email}, until the server accepts it, or null.
    property var serverAttempt: null
    readonly property bool serverLibrary: librarySource === LibrarySource.Server && !inScratchpad
    // The Sync button and menu entry show.
    readonly property bool syncShown: library.canSync && !inScratchpad && !firstRun
    // One that runs already does not count: a new request joins it.
    readonly property bool syncReady: !inScratchpad && !editing && !pending && !library.loading && !serverSignIn.visible
    // The user asked for the sync that runs, so the window shows why it fails.
    property bool syncRequested: false
    // Why the last sync failed, also in problem. The next sync clears only this one.
    property string syncProblem: ""
    function startSync() {
        if (!syncShown || !syncReady)
            return
        syncRequested = true
        library.sync()
    }
    function finishSync(reason) {
        const shown = problem === reason
        if (problem === syncProblem)
            problem = ""
        // The sign-in dialog may show the same reason already.
        syncProblem = (syncRequested && !serverSignIn.visible) || shown ? reason : ""
        if (syncProblem)
            problem = syncProblem
        syncRequested = false
    }
    // Not gated on Library.canSync: a sync also goes on with a first listing that stopped.
    function syncServerLibrary() {
        if (serverLibrary && syncReady)
            library.sync()
    }
    // The server library syncs every minute while the window is active, and when it becomes
    // active again. An inactive window sends no requests.
    Timer {
        id: serverSyncTimer
        objectName: "serverSyncTimer"
        interval: 60000
        repeat: true
        running: win.active && win.serverLibrary
        onTriggered: win.syncServerLibrary()
    }
    onActiveChanged: {
        if (active)
            syncServerLibrary()
    }
    // Outside changes: the rows already show them, and the functions below bring the open note, the open
    // notebook and the search along. A sync reports each change once, so its ID waits here until then.
    property var outsideIds: new Set()
    // The request that reads the open note again, or 0.
    property int outsideRequestId: 0
    // The open note was removed elsewhere while its draft is open.
    property bool draftNoteRemoved: false
    // Other operations place the window themselves, so outside changes wait until they end. They also wait
    // for the end of the sync, which can report a note and its notebook apart.
    readonly property bool canFollow: !pending && !win.viewLibrary.syncing && !longDraftShow.running
    onCanFollowChanged: {
        // The read that runs could answer with an older version than a save, so it starts again later.
        outsideRequestId = 0
        if (canFollow)
            Qt.callLater(followOutsideChanges)
    }
    onEditingChanged: {
        if (!editing)
            Qt.callLater(followOutsideChanges)
    }
    // Takes the lists of Library.itemsChangedElsewhere.
    function noteOutsideChanges(changed, removed) {
        const ids = new Set([...changed, ...removed])
        for (const id of [current?.id, openingNote?.summary.id, notebookFirstNote.note?.id, book?.id]) {
            if (ids.has(id))
                outsideIds.add(id)
        }
        outsideRequestId = 0
        if (searchScopeBook && ids.has(searchScopeBook.id))
            searchScopeBook = bookById(searchScopeBook.id) ?? null
        // The index runs a shown search again when the notes change, but not when only notebooks do.
        if (typedQuery)
            searchRefresh.restart()
        if (searchActive && searchSelection?.kind === "note" && ids.has(searchSelection.id) && notes.has(searchSelection.id))
            win.viewLibrary.previewNote(searchSelection.id, ++searchPreviewRequest)
        Qt.callLater(followOutsideChanges)
    }
    function followOutsideChanges() {
        // The draft of a new note keeps the note and the notebook behind it until it closes.
        if (!canFollow || creating)
            return
        // The open notebook is a copy of its row. showBook would close the open note.
        if (book && outsideIds.has(book.id) && hasBook(book.id)) {
            outsideIds.delete(book.id)
            book = bookById(book.id)
        }
        const noteChanged = !!current && outsideIds.has(current.id)
        const bookRemoved = !!book && outsideIds.has(book.id)
        if (!noteChanged && (editing || !bookRemoved))
            return
        if (current && notes.has(current.id)) {
            // Reload already offers the current version to a draft in conflict.
            if (!saveConflicted) {
                // The rows have no body, so the note is read again. openNote would clear the reader.
                outsideRequestId = ++noteOpenRequestId
                win.viewLibrary.loadNote(current.id, outsideRequestId)
            }
        } else if (!editing) {
            leaveRemoved()
        } else if (saveConflicted || !draftNoteRemoved) {
            draftNoteRemoved = true
            saveConflicted = false
            problem = qsTr("This note was removed while you were editing, so Faristol cannot save it. Your draft stays available. Copy the text that you want to keep.")
        }
    }
    function finishOutsideRead(note) {
        outsideRequestId = 0
        if (current?.id !== note.id)
            return
        win.viewLibrary.updateNoteSummary(note)
        win.viewLibrary.recordNote(note)
        if (!editing)
            outsideIds.clear()
        takeNoteVersion(note)
    }
    // Takes the current version of the open note.
    function takeNoteVersion(note) {
        if (!editing) {
            showNoteVersion(note)
            return
        }
        // The version that Save compares with stays, and the ID waits until the draft closes.
        outsideIds.add(note.id)
        if (creating || pending)
            return
        // A note that came back as it was.
        if (draftNoteRemoved) {
            draftNoteRemoved = false
            problem = ""
        }
        if (["title", "body", "parent_id", "updated_time"].some(field => note[field] !== current[field])) {
            saveConflicted = true
            problem = qsTr("This note changed while you were editing. Reload to see the current version. Your draft stays available.")
        } else {
            outsideIds.delete(note.id)
        }
    }
    // Shows another version of the open note, in the notebook that it is in now. Unlike showBook and
    // showNote, this keeps the scroll position and the focus.
    function showNoteVersion(note) {
        const view = readerScroll.contentItem
        const notebook = bookById(note.parent_id) ?? null
        keepNotePosition(() => {
            if (noteOpenFailed) {
                openingNote = null
                problem = ""
            }
            const moved = book?.id !== notebook?.id
            if (moved)
                book = notebook
            current = note
            if (moved)
                toc.currentIndex = sidebarIndex(note.id)
        }, [readerSections.viewAnchor(false) ?? {top: view.contentY - view.originY}, -1])
        if (!shown(focusedItem))
            restoreFocus("reader")
    }
    // Closes the open note, or the open notebook without a note, and shows its notebook or the shelf.
    function leaveRemoved() {
        const notebook = bookById(book?.id) ?? null
        const text = !current ? qsTr("The notebook “%1” was removed outside Faristol, so it closed.").arg(label(book))
            : (book && !notebook ? qsTr("“%1” and its notebook were removed outside Faristol, so the note closed.")
                                 : qsTr("“%1” was removed outside Faristol, so the note closed.")).arg(current.title || qsTr("Untitled note"))
        const focusInNote = within(focusedItem, readerScroll)
        outsideIds.clear()
        showBook(notebook, false)
        problem = text
        if (focusInNote || !shown(focusedItem))
            restoreFocus("view")
    }
    // See Library.connectServer. Returns why Library refuses the account, and then the open library stays.
    function connectServer(url, email, password) {
        const reason = library.connectServer(url, email, password)
        if (reason)
            return reason
        leaveScratchpad()
        serverAttempt = {url: url, email: email}
        syncFolderPath = ""
        librarySource = LibrarySource.None
        lastReadId = ""
        resumeKey = ""
        book = null
        current = null
        problem = ""
        return ""
    }
    // Stores the account for the next start once the server accepts the sign-in. Rows from the
    // offline cache are not enough: they also show while the server cannot be reached.
    function storeServerAccount() {
        if (!serverAttempt)
            return
        connectionPrefs.setValue("source", "server")
        connectionPrefs.setValue("serverUrl", serverAttempt.url)
        connectionPrefs.setValue("serverEmail", serverAttempt.email)
        serverAttempt = null
        readServerAccountLabel()
    }
    // Forgets the account, then opens the configured sync folder or the first-run state, as
    // disconnectLibrary does.
    function signOutServer() {
        if (pending || editing)
            return
        const account = storedServerAccount()
        const closesLibrary = !inScratchpad && (library.sourceKind === LibrarySource.Server || librarySource === LibrarySource.None)
        library.signOutServer(account.url, account.email)
        serverAttempt = null
        for (const key of ["source", "serverUrl", "serverEmail"])
            connectionPrefs.setValue(key, "")
        readServerAccountLabel()
        if (!closesLibrary)
            return
        closeSearch()
        searchNotebookRequests = new Map()
        searchState = "complete"
        openingNote = null
        lastReadId = ""
        resumeKey = ""
        problem = ""
        const folder = String(connectionPrefs.value("syncFolder", ""))
        // home() clears the problem, so it runs before a refused folder sets its reason.
        home()
        if (folder) {
            openSyncFolder(folder)
            return
        }
        librarySource = library.sourceKind
    }
    // The window's size and maximized state, read and written explicitly like connectionPrefs.
    // The size is the windowed size, so a maximized window keeps the size it restores to.
    Settings { id: windowPrefs; category: "Window" }
    // The last-read note ID of each library, for Resume (JOPL-0188), read and written explicitly
    // like connectionPrefs. Only note IDs are stored, never note content. Restore defaults keeps them.
    Settings { id: resumePrefs; category: "Resume" }
    // The resources that Faristol stored and has not deleted yet, as space-separated resource IDs by
    // the resumePrefs key of their library, read and written explicitly like connectionPrefs
    // (JOPL-0196). Only IDs are stored, never content.
    Settings { id: pendingDeletePrefs; category: "PendingDeletes" }
    // The desktop trash and restore requests that have not ended, as a JSON list by the resumePrefs
    // key of their library: {notebook, id, retryKey, restore, revision, etag} (issue #18). Read and
    // written explicitly like connectionPrefs. Only IDs, retry keys and revisions are stored.
    Settings { id: pendingTrashPrefs; category: "PendingTrash" }
    // The resumePrefs key of a library: a sync folder by its path, the Joplin service by its port.
    // Other sources get "", so their Resume is not stored. The path is encoded because "/"
    // separates Settings groups.
    function resumeKeyFor(source) {
        if (source === LibrarySource.Folder) {
            const folder = String(connectionPrefs.value("syncFolder", ""))
            return folder ? "folder-" + encodeURIComponent(folder) : ""
        }
        if (source === LibrarySource.Service) {
            const port = library.servicePort()
            return validPort(port) ? "service-" + port : ""
        }
        return ""
    }
    // Restores Resume for the library that just loaded. A stored note that is no longer in the
    // library is ignored.
    function restoreLastRead() {
        resumeKey = resumeKeyFor(librarySource)
        const id = resumeKey ? String(resumePrefs.value(resumeKey, "")) : ""
        lastReadId = id && notes.has(id) ? id : ""
    }
    // App-wide preferences that Restore defaults on the Configure Faristol page resets (JOPL-0065).
    // Each entry names its Settings object, key and default, and applies the default to the window.
    // Notebook card size (JOPL-0134) and sort order (JOPL-0135) add their entries here. Restore
    // defaults leaves the open sync folder, the window state and per-notebook covers alone, and
    // never touches notes.
    readonly property var appPreferences: [
        {settings: connectionPrefs, key: "port", defaultValue: 41184, apply: value => win.connectedPort = value},
        {settings: shelfPrefs, key: "cardSize", defaultValue: "medium", apply: value => win.cardSize = value},
        {settings: displayPrefs, key: "textSize", defaultValue: "normal", apply: value => win.textSize = value},
        {settings: shelfPrefs, key: "notebookOrder", defaultValue: "title-asc", apply: value => win.setSortOrder("notebookOrder", value)},
        {settings: shelfPrefs, key: "noteOrder", defaultValue: "updated-desc", apply: value => win.setSortOrder("noteOrder", value)},
        {settings: layoutPrefs, key: "showSidebar", defaultValue: true, apply: value => win.sidebarPreferred = value},
        {settings: layoutPrefs, key: "sidebarWidth", defaultValue: 0, apply: value => win.sidebarWidthPreference = value},
        {settings: layoutPrefs, key: "treeShare", defaultValue: 0, apply: value => win.treeSharePreference = value}
    ]
    function restoreDefaultPreferences() {
        for (const preference of appPreferences) {
            preference.settings.setValue(preference.key, preference.defaultValue)
            preference.apply(preference.defaultValue)
        }
    }
    // Shelf display preferences, read and written explicitly like connectionPrefs.
    Settings { id: shelfPrefs; category: "Shelf" }
    // Display preferences such as the text size (issue #71), read and written explicitly like
    // connectionPrefs.
    Settings { id: displayPrefs; category: "Display" }
    // Notebook sidebar preferences, read and written explicitly like connectionPrefs.
    Settings { id: layoutPrefs; category: "Layout" }
    // The editor's last mode (issue #44), read and written explicitly like connectionPrefs. It is not
    // one of appPreferences, so Restore defaults keeps it.
    Settings { id: editorPrefs; category: "Editor" }
    function storedEditorMode() {
        return editorPrefs.value("mode", "rich") === "raw" ? "raw" : "rich"
    }
    // The user's choice to show the sidebar beside a note. The shelf of a notebook with child
    // notebooks always shows it; the choice applies to the reader and the editor.
    property bool sidebarPreferred: true
    // Zero uses a width that follows the window and KDE sizing.
    property real sidebarWidthPreference: 0
    // The share of the sidebar's height that the notebook tree takes, kept across restarts, or 0
    // for the default.
    property real treeSharePreference: 0
    function validTreeShare(value) {
        const share = Number(value)
        return Number.isFinite(share) && share > 0 && share < 1 ? share : 0
    }
    // A note or an empty leaf notebook is open, where the sidebar can be hidden.
    readonly property bool noteView: !!book && !onShelf
    // Below this width, search shows one pane and the notebook sidebar opens over the note.
    readonly property bool narrow: width < 48*u
    // In a narrow window only the rail sits beside the note. Opening the sidebar over the note
    // never changes sidebarPreferred.
    readonly property bool sidebarOverlay: narrow && noteView
    property bool sidebarOverlayOpen: false
    readonly property bool sidebarShown: !!book && (onShelf || (narrow ? sidebarOverlayOpen : sidebarPreferred))
    readonly property bool sidebarHasContentFocus: activeFocusItem !== sidebarAction && contains(sidebar, activeFocusItem)
    onNoteViewChanged: if (!noteView) sidebarOverlayOpen = false
    // Crossing the breakpoint keeps the note's position and the keyboard focus. A focused sidebar
    // stays open over the note in a narrow window; a focused overlay that does not stay beside the
    // note hands the focus to the note.
    // A crossing that shows or hides the sidebar is announced too, so the next toggle always
    // speaks a changed message.
    onNarrowChanged: {
        const focusInSidebar = sidebarHasContentFocus
        // The value sidebarShown had on the other side of the breakpoint.
        const wasShown = !!book && (onShelf || (!narrow ? sidebarOverlayOpen : sidebarPreferred))
        keepNotePosition(() => {
            sidebarOverlayOpen = narrow && noteView && focusInSidebar
            if (focusInSidebar && !sidebarShown)
                focusNote()
        }, drawnNotePositions ?? currentNotePositions())
        // Bindings that depend on narrow may not have updated yet, so compute the new value too.
        const nowShown = !!book && (onShelf || (narrow ? sidebarOverlayOpen : sidebarPreferred))
        if (noteView && nowShown !== wasShown)
            sidebarAnnouncement = nowShown ? qsTr("Sidebar shown") : qsTr("Sidebar hidden")
    }
    function setSidebarShown(shown) {
        if (sidebarOverlay)
            setSidebarOverlayOpen(shown)
        else
            setSidebarPreference(shown)
    }
    function setSidebarOverlayOpen(open) {
        if (!sidebarOverlay || open === sidebarOverlayOpen)
            return
        const focusInSidebar = sidebarHasContentFocus
        sidebarOverlayOpen = open
        sidebarAnnouncement = open ? qsTr("Sidebar shown") : qsTr("Sidebar hidden")
        if (open)
            focusSidebar()
        else if (focusInSidebar)
            focusNote()
    }
    function closeSidebarOverlay() {
        setSidebarOverlayOpen(false)
    }
    // Runs a pick from the sidebar. A pick closes the sidebar that opened over the note, and the
    // note takes the focus when the sidebar no longer shows (JOPL-0203).
    function pickFromSidebar(pick) {
        const focusInSidebar = sidebarHasContentFocus
        pick()
        if (sidebarOverlayOpen) {
            sidebarOverlayOpen = false
            sidebarAnnouncement = qsTr("Sidebar hidden")
        }
        if (focusInSidebar && !sidebarShown)
            focusNote()
    }
    // Focuses the open note's row, else the first row, else the notebook actions.
    function focusSidebar() {
        const row = sidebarIndex(current?.id)
        if (!focusSidebarRow(row >= 0 ? row : sidebarRows.step(-1, 1), Qt.OtherFocusReason))
            focusFirstOf([notebookSettings])
    }
    // The last sidebar change, for assistive technology.
    property string sidebarAnnouncement: ""
    function storedFlag(value, fallback) {
        return value === true || value === "true" ? true : value === false || value === "false" ? false : fallback
    }
    function setSidebarPreference(shown) {
        if (shown === sidebarPreferred)
            return
        const focusInSidebar = sidebarHasContentFocus
        layoutPrefs.setValue("showSidebar", shown)
        keepNotePosition(() => {
            sidebarPreferred = shown
            if (!shown && focusInSidebar)
                focusNote()
        })
        sidebarAnnouncement = shown ? qsTr("Sidebar shown") : qsTr("Sidebar hidden")
    }
    function toggleSidebar() {
        if (noteView && !searchActive)
            setSidebarShown(!sidebarShown)
    }
    function resizeSidebar(width, positions) {
        const adjusted = sidebar.boundWidth(width)
        if (adjusted === sidebar.width)
            return
        if (positions)
            keepNotePosition(() => sidebarWidthPreference = adjusted, positions)
        else
            sidebarWidthPreference = adjusted
    }
    function contains(container, item) {
        for (let node = item; node; node = node.parent) {
            if (node === container)
                return true
        }
        return false
    }
    // Moves keyboard focus to the open note: the draft text while editing, else the reader.
    function focusNote() {
        if (editing)
            bodyInput.forceActiveFocus(Qt.OtherFocusReason)
        else
            readerScroll.forceActiveFocus(Qt.OtherFocusReason)
    }
    // The reader's and the editor's scroll positions while a change of the note column's width or of
    // the note lays the note out again; see keepNotePosition(). Each one is a fraction of the scroll
    // range, -1 for none, or, for the reader only, a part of a long note (NoteSections.viewAnchor) or
    // {top}, the distance from the top.
    property var notePositions: null
    property int notePositionFrames: 0
    readonly property var noteViews: [readerScroll.contentItem, flickableOf(bodyInput.textArea)]
    function flickableOf(item) {
        for (let node = item; node; node = node.parent) {
            if (node instanceof Flickable)
                return node
        }
        return null
    }
    // The positions in the last frame drawn beside a note. A window resize lays the note out
    // again before `narrow` changes, so crossing the breakpoint keeps these (JOPL-0203).
    property var drawnNotePositions: null
    function currentNotePositions() {
        return noteViews.map((view, index) => {
            // A long note in parts keeps the part in view (JOPL-0212).
            if (index === 0 && readerSections.inParts)
                return readerSections.viewAnchor() ?? -1
            const range = view ? view.contentHeight - view.height : 0
            return range > 0 ? (view.contentY - view.originY) / range : -1
        })
    }
    // Runs `change`, which changes the width of the note column or the note, and keeps the part of
    // the note that the reader and the editor show: by default the current part, else `positions`.
    // The layout and the editor's own scrolling settle before the next frames, so the positions are
    // applied again after each of the next two frames.
    function keepNotePosition(change, positions = currentNotePositions()) {
        notePositions = positions
        notePositionFrames = 0
        change()
        applyNotePositions()
        // A window that draws no frames, such as a minimized one, stops after a while.
        notePositionTimer.restart()
    }
    function applyNotePositions() {
        if (!notePositions)
            return
        noteViews.forEach((view, index) => {
            const position = notePositions[index]
            const range = view ? Math.max(0, view.contentHeight - view.height) : 0
            if (position?.part !== undefined)
                readerSections.showAnchor(position)
            else if (position?.top !== undefined)
                view.contentY = view.originY + Math.min(position.top, range)
            else if (view && position >= 0)
                view.contentY = view.originY + position * range
        })
    }
    // A new version of a long note has no height until its parts are cut.
    readonly property bool awaitingParts: readerSections.inParts && !readerSections.partSources.length
    Timer {
        id:notePositionTimer
        interval:1000
        onTriggered: {
            if (win.awaitingParts)
                restart()
            else
                win.notePositions = null
        }
    }
    Connections {
        target:win.notePositions || win.noteView ? win : null
        function onFrameSwapped() {
            if (!win.notePositions) {
                win.drawnNotePositions = win.currentNotePositions()
                return
            }
            win.applyNotePositions()
            if (!win.awaitingParts && ++win.notePositionFrames >= 2)
                win.notePositions = null
        }
    }
    // Notebook card sizes (JOPL-0134). "none" keeps Medium's readable width with room
    // for just the caption.
    readonly property var cardSizes: ({
        none: .8,
        small: .64,
        medium: .8,
        large: 1.04
    })
    property string cardSize: "medium"
    readonly property bool showCardArtwork: cardSize !== "none"
    // The shelf card for each card size: its readable minimum width and its height. The desktop
    // font can grow without the grid unit, so the width follows both. The shelf lays its cards out
    // from these, and Configure Faristol previews them (JOPL-0173).
    readonly property var cardDimensions: Object.keys(cardSizes).reduce((dimensions, size) => {
        const scale = cardSizes[size]
        const cardHeight = size === "none"
            ? 3*textHeight+3*K.Units.smallSpacing+2*K.Units.mediumSpacing
            : scale*Math.min(13*u, height*.279)
        dimensions[size] = Qt.size(scale*Math.max(15*u, 17*textHeight), cardHeight)
        return dimensions
    }, {})
    readonly property size cardDimension: cardDimensions[cardSize] ?? cardDimensions.medium
    function validCardSize(size) {
        return typeof size === "string" && Object.keys(cardSizes).includes(size)
    }
    function setCardSizePreference(size) {
        if (!validCardSize(size))
            return
        shelfPrefs.setValue("cardSize", size)
        cardSize = size
    }
    // Text size steps (issue #71). Normal is the desktop font; the others multiply it. The setting
    // stores the step name, so a factor can change without migrating stored values.
    readonly property var textSizes: ({
        verySmall: .8,
        small: .9,
        normal: 1,
        big: 1.15,
        veryBig: 1.3
    })
    property string textSize: "normal"
    // TextScale also scales the application fonts, which the KDE desktop style draws button and
    // list text with. It changes them before it reports the new factor, so they are ready when the
    // window font is.
    readonly property real textScale: TextScale.factor
    Binding {
        target: TextScale
        property: "factor"
        value: win.textSizes[win.textSize] ?? 1
    }
    function validTextSize(size) {
        return typeof size === "string" && Object.keys(textSizes).includes(size)
    }
    function setTextSizePreference(size) {
        if (!validTextSize(size))
            return
        displayPrefs.setValue("textSize", size)
        textSize = size
    }
    // Notebook and note sort orders (JOPL-0135), as "<key>-<direction>". Every library source uses
    // the same order. The defaults keep the earlier order: notebooks by title, notes newest first.
    readonly property var sortKeys: ({title: "title", updated: "updated_time", created: "created_time"})
    property string notebookOrder: "title-asc"
    property string noteOrder: "updated-desc"
    function validSortOrder(order) {
        const parts = typeof order === "string" ? order.split("-") : []
        return parts.length === 2 && Object.keys(sortKeys).includes(parts[0]) && ["asc", "desc"].includes(parts[1])
    }
    function setSortOrder(name, order) {
        if (!validSortOrder(order))
            return
        // The row views follow the order through their bindings.
        win[name] = order
    }
    function setSortPreference(name, order) {
        if (!validSortOrder(order))
            return
        shelfPrefs.setValue(name, order)
        setSortOrder(name, order)
    }
    function setPortPreference(port) {
        if (!validPort(port))
            return
        connectionPrefs.setValue("port", port)
        connectedPort = port
    }
    // Cover overrides keep a motif index or an imported image ID, keyed by notebook ID.
    // Faristol keeps them locally, and Restore Defaults keeps them.
    // A reset writes an empty value, which the artwork reads as no override.
    Settings { id: coverPrefs; category: "NotebookCovers" }
    // Settings values do not notify, so this revision makes cover bindings read them again.
    property int coverRevision: 0
    function coverOverride(id) {
        return coverRevision >= 0 && id ? coverPrefs.value(id) : undefined
    }
    function hasCoverOverride(book) {
        if (!book)
            return false
        const override = coverOverride(book.id)
        return NotebookArtwork.motifIndex(override) >= 0 || coverImageUrl(override).toString() !== ""
    }
    // qmllint disable unqualified
    function coverImageUrl(id) {
        return typeof id === "string" && id.startsWith("image:") ? library.coverImageUrl(id) : ""
    }
    // qmllint enable unqualified
    // The shelf card, the sidebar header and the search swatch all use this, so they stay identical.
    function artworkFor(book) {
        const override = coverOverride(book.id)
        const artwork = NotebookArtwork.forNotebook(book, undefined, override)
        const imageSource = coverImageUrl(override)
        if (imageSource.toString())
            artwork.imageSource = imageSource
        return artwork
    }
    function setCover(book, cover) {
        if (!book || (NotebookArtwork.motifIndex(cover) < 0 && coverImageUrl(cover).toString() === ""))
            return
        coverPrefs.setValue(book.id, cover)
        ++coverRevision
    }
    // Returns keyboard focus to a notebook card on the shelf, for example after the cover picker.
    function focusCover(id) {
        if (!focusShelfEntry(shelfRows.indexOf(id)))
            restoreFocus("view")
    }
    function resetCover(book) {
        if (!hasCoverOverride(book))
            return
        coverPrefs.setValue(book.id, undefined)
        ++coverRevision
    }
    // After an imported cover is removed, the shown library's notebooks that used it get the
    // default cover again, as Reset cover gives. Settings cannot list its keys, so an override in
    // another library stays, and it reads as no override because the image is gone.
    function forgetCoverImage(id) {
        for (const book of byId.rows()) {
            if (coverPrefs.value(book.id) === id)
                coverPrefs.setValue(book.id, undefined)
        }
        ++coverRevision
    }
    // The control that has the focus, or had it before the window became inactive or the control went.
    property Item focusedItem: null
    // Focus outside the shelf ends the shelf's focus tracking (keepShelfFocus). The list row that
    // has the focus is kept for a trash (focusedList).
    onActiveFocusItemChanged: {
        const focused = activeFocusItem
        if (focused?.parent && focused !== contentItem)
            focusedItem = focused
        if (focused && focused !== contentItem && shown(focused) && !within(focused, shelfList))
            shelfList.focusedId = ""
        trackFocusedList(focused)
    }
    readonly property int defaultWidth: 1240
    readonly property int defaultHeight: 812
    property bool windowStateRestored: false
    // Resize and state changes arrive in either order, so the state is stored once they settle.
    Timer { id: windowStateTimer; interval: 250; onTriggered: win.storeWindowState() }
    onWidthChanged: if (windowStateRestored) windowStateTimer.restart()
    onHeightChanged: if (windowStateRestored) windowStateTimer.restart()
    onVisibilityChanged: if (windowStateRestored) windowStateTimer.restart()
    Component.onDestruction: if (windowStateTimer.running) storeWindowState()
    // A stored length as a whole number of pixels, or NaN when it is missing or invalid.
    function storedLength(value) {
        const length = typeof value === "string" && value.trim() ? Number(value) : value
        return typeof length === "number" && Number.isFinite(length) && length > 0 ? Math.round(length) : NaN
    }
    function clampedLength(length, minimum, available) {
        return Math.max(minimum, available > 0 ? Math.min(length, available) : length)
    }
    function restoreWindowState() {
        const storedWidth = storedLength(windowPrefs.value("width"))
        const storedHeight = storedLength(windowPrefs.value("height"))
        if (Number.isNaN(storedWidth) || Number.isNaN(storedHeight)) {
            width = defaultWidth
            height = defaultHeight
        } else {
            width = clampedLength(storedWidth, minimumWidth, Screen.desktopAvailableWidth)
            height = clampedLength(storedHeight, minimumHeight, Screen.desktopAvailableHeight)
        }
        const maximized = windowPrefs.value("maximized", false)
        if (maximized === true || maximized === "true")
            visibility = Window.Maximized
        windowStateRestored = true
    }
    // Minimized, full-screen and hidden windows keep the stored state.
    function storeWindowState() {
        if (visibility === Window.Maximized) {
            windowPrefs.setValue("maximized", true)
        } else if (visibility === Window.Windowed) {
            windowPrefs.setValue("maximized", false)
            windowPrefs.setValue("width", width)
            windowPrefs.setValue("height", height)
        }
    }
    Component.onCompleted: {
        restoreWindowState()
        // The window starts with no library open, as its librarySource says.
        library.close()
        if (fixtureBooks.length || fixtureNotes.length)
            library.openFixture(fixtureBooks, fixtureNotes)
        const port = connectionPrefs.value("port")
        connectedPort = validPort(port) ? Number(port) : 41184
        const size = shelfPrefs.value("cardSize")
        cardSize = validCardSize(size) ? size : "medium"
        const textStep = displayPrefs.value("textSize")
        textSize = validTextSize(textStep) ? textStep : "normal"
        for (const name of ["notebookOrder", "noteOrder"]) {
            const order = shelfPrefs.value(name)
            if (validSortOrder(order))
                win[name] = order
        }
        sidebarPreferred = storedFlag(layoutPrefs.value("showSidebar"), true)
        const storedSidebarWidth = Number(layoutPrefs.value("sidebarWidth", 0))
        sidebarWidthPreference = Number.isFinite(storedSidebarWidth) && storedSidebarWidth > 0 ? storedSidebarWidth : 0
        treeSharePreference = validTreeShare(layoutPrefs.value("treeShare", 0))
        readServerAccountLabel()
        const account = storedServerAccount()
        if (connectionPrefs.value("source", "") === "server" && account.url && account.email) {
            // The stored session opens the account; onServerConnectionFailed asks for a password.
            problem = connectServer(account.url, account.email, "")
            return
        }
        const folder = connectionPrefs.value("syncFolder", "")
        if (folder)
            openSyncFolder(String(folder))
    }
    function validPort(value) {
        const port = typeof value === "string" && value.trim() ? Number(value) : value
        return Number.isInteger(port) && port >= 1 && port <= 65535
    }
    // Opens the sync folder if it passes validation and remembers it. A folder that fails
    // leaves an empty library with the reason. JOPL-0101 loads the folder's notebooks and notes.
    function openSyncFolder(folder) {
        leaveScratchpad()
        return applySyncFolderResult(folder, library.openSyncFolder(folder))
    }
    // Sets the state after the library tried to open a sync folder. `reason` is empty when the
    // folder opened, which remembers it, or why it did not, which leaves an empty library.
    function applySyncFolderResult(folder, reason) {
        if (!reason) {
            connectionPrefs.setValue("syncFolder", folder)
            if (connectionPrefs.value("source", "") === "server")
                connectionPrefs.setValue("source", "folder")
            serverAttempt = null
        }
        syncFolderPath = reason ? "" : folder
        librarySource = reason ? LibrarySource.None : LibrarySource.Folder
        lastReadId = ""
        resumeKey = ""
        book = null
        current = null
        problem = reason
        return !reason
    }
    // The local path of a folder that the folder dialog returns, or an empty string for a
    // folder that is not on this computer.
    function localFolderPath(folderUrl) {
        const text = String(folderUrl ?? "")
        if (!text.startsWith("file://"))
            return ""
        let path
        try {
            path = decodeURIComponent(text.slice("file://".length))
        } catch (error) {
            return ""
        }
        // A drive letter path: file:///C:/Joplin is C:/Joplin.
        if (/^\/[A-Za-z]:\//.test(path))
            return path.slice(1)
        return path.startsWith("/") ? path : ""
    }
    // Opens the folder dialog at the stored sync folder, if there is one.
    function showSyncFolderDialog() {
        if (pending)
            return
        const folder = String(connectionPrefs.value("syncFolder", ""))
        if (folder.startsWith("/"))
            syncFolderDialog.currentFolder = "file://" + folder.split("/").map(encodeURIComponent).join("/")
        syncFolderDialog.open()
    }
    // Opens the folder chosen in the folder dialog. The folder is validated, opened and, when it
    // opens, stored by openSyncFolder. A refused folder shows its reason in the first-run state.
    function chooseSyncFolder(folderUrl) {
        if (pending)
            return false
        const path = localFolderPath(folderUrl)
        if (!path) {
            problem = qsTr("Choose a folder on this computer.")
            return false
        }
        return openSyncFolder(path)
    }
    // Opens the folder dialog for a new library.
    function showNewLibraryDialog() {
        if (pending)
            return
        newLibraryDialog.open()
    }
    // Starts a new library in the folder chosen in the new-library dialog. The library
    // initializes the empty folder and opens it. A refused folder shows its reason in the
    // first-run state, as in chooseSyncFolder.
    function createSyncFolder(folderUrl) {
        if (pending)
            return false
        const path = localFolderPath(folderUrl)
        if (!path) {
            problem = qsTr("Choose a folder on this computer.")
            return false
        }
        leaveScratchpad()
        return applySyncFolderResult(path, library.createSyncFolder(path))
    }
    function emoji(b) {
        if (!b) return ""
        if (b.emoji) return b.emoji
        try { const icon=typeof b.icon==="string"?JSON.parse(b.icon):b.icon; return icon?.emoji||"" } catch(e){ return "" }
    }
    // Every notebook by ID, with get(id) and has(id). Bindings use bookById() and hasBook(),
    // which also depend on the notebook rows.
    readonly property var byId: win.viewLibrary.notebooks
    function bookById(id) {
        return bookRevision >= 0 && id ? byId.get(id) : undefined
    }
    function hasBook(id) {
        return bookRevision >= 0 && !!id && byId.has(id)
    }
    readonly property var resumeNote: {
        const note = noteRevision >= 0 && lastReadId ? notes.get(lastReadId) : undefined
        return note && (serviceLibrary || hasBook(note.parent_id)) ? note : null
    }
    function label(b){ const mark=emoji(b); return (mark?mark+" ":"")+b.title }
    function lineage(b){
        const trail=[], seen=new Set()
        while(b&&!seen.has(b.id)){
            trail.push({id:b.id,label:label(b)})
            seen.add(b.id)
            b=bookById(b.parent_id)
        }
        return trail.reverse()
    }
    function path(b){return lineage(b).map(p=>p.label).join("  ›  ")}
    // The child notebooks of a notebook in order, or the top shelf for null, as an array.
    function subbooks(b){
        return win.viewLibrary.notebookRows.revision >= 0 ? win.viewLibrary.notebookRows.childrenOf(b ? b.id : "") : []
    }
    // The notes of a notebook in order, as an array. The views read contents instead.
    function children(b){
        return b && win.viewLibrary.noteRows.revision >= 0 ? win.viewLibrary.noteRows.childrenOf(b.id) : []
    }
    function subbookCount(b){return b && bookRevision >= 0 ? win.viewLibrary.notebooks.childCount(b.id) : 0}
    function noteCount(b){return b && noteRevision >= 0 ? win.viewLibrary.notes.childCount(b.id) : 0}
    // The shown notebook's child notebooks and notes, sorted, and the sidebar rows made of them.
    readonly property var shelfRows: win.viewLibrary.shelfRows
    readonly property var contents: win.viewLibrary.contentRows
    readonly property var sidebarRows: win.viewLibrary.sidebarRows
    readonly property bool emptyNotebook: !!book && !contents.count && !shelfRows.count
    readonly property bool onShelf: !editing && !readerNote && (!book || shelfRows.count > 0)
    // The search preview marks the query in its title, prose and code. The reader marks nothing.
    readonly property var previewHighlighter: {
        const search = SearchText.searchMatcher(query)
        return search ? text => SearchText.matchRanges(text, search.matcher) : null
    }
    readonly property var searchHits: searchResults.notes.concat(searchResults.notebooks)
    // The service finds its results a page at a time and gives no total (JOPL-0213), so its
    // count is the notes loaded so far until the last page.
    readonly property bool searchCountKnown: !win.viewLibrary.searchIndex.remote || searchResults.notes.length >= searchNoteTotal
    readonly property int searchCount: (searchCountKnown ? searchNoteTotal : searchResults.notes.length) + searchNotebooks.length
    readonly property var selectedSearchResult: searchHits.find(isSearchSelected) ?? null
    readonly property var previewBook: {
        const result = selectedSearchResult
        if (result?.kind === "note" && searchPreviewNote)
            return bookById(searchPreviewNote.parent_id)
        return bookById(result?.notebookId)
    }
    // Focus stays in the search field while Up and Down move the selection,
    // so the field describes the selected result to assistive technology.
    readonly property string searchSelectionText: {
        const result = selectedSearchResult
        if (!result)
            return ""
        const position = qsTr("%1 of %2").arg(searchHits.indexOf(result) + 1).arg(searchCount)
        return [searchResultTitle(result), result.path, position].filter(part => !!part).join(", ")
    }

    onSearchHitsChanged: {
        if (searchActive)
            updateSearchSelection()
    }

    // Typing runs the first change at once, then waits until the typing pauses (JOPL-0209).
    onTypedQueryChanged: {
        // Text typed after Return is a new search, so nothing opens by itself.
        openWhenShown = false
        if (!typedQuery) {
            // An empty field searches nothing, so the next text runs at once.
            runSearch(searchPageSize)
            searchDebounce.waiting = false
            searchDebounce.stop()
        } else if (!searchDebounce.running) {
            runSearch(searchPageSize)
            searchDebounce.waiting = false
            searchDebounce.restart()
        } else {
            // The search that runs now is for older text, so it stops and its results never show.
            searchGeneration = win.viewLibrary.searchIndex.cancel(0)
            searchDebounce.waiting = true
            searchDebounce.restart()
        }
    }
    Timer {
        id: searchDebounce
        property bool waiting: false
        interval: 150
        onTriggered: {
            if (waiting) {
                waiting = false
                win.runSearch(win.searchPageSize)
                restart()
            }
        }
    }
    // The index or the notes changed, so the shown results run again, as many as are loaded.
    Timer {
        id: searchRefresh
        interval: 100
        onTriggered: {
            if (win.typedQuery && !searchDebounce.waiting)
                win.runSearch(Math.max(win.searchPageSize, win.searchResults.notes.length))
        }
    }
    Connections {
        target: win.viewLibrary.searchIndex
        function onChanged() {
            if (win.typedQuery)
                searchRefresh.restart()
            if (formatBar.noteQuery)
                win.runLinkSearch()
        }
        function onResultsReady(generation, term, notes, offset, total, titlesOnly) {
            if (generation === win.linkSearchGeneration)
                win.showLinkMatches(notes)
            else
                win.showSearchResults(generation, term, notes, offset, total, titlesOnly)
        }
    }

    function runLinkSearch() {
        const term = formatBar.noteQuery
        linkSearchGeneration = win.viewLibrary.searchIndex.search(term, searchPageSize, 1)
        if (!term)
            linkMatches = []
    }

    function showLinkMatches(notes) {
        linkMatches = notes.map(searchResult)
    }

    // The search scope. Search starts in All notebooks, as Ctrl+K is global. Started inside a
    // notebook, it can narrow to that notebook and the notebooks below it. Faristol's own index
    // applies the scope before it ranks, counts and pages the results; the Joplin service searches
    // the whole library, so it offers no scope.
    property var searchScopeBook: null
    property bool searchInNotebook: false
    readonly property bool canScopeSearch: !!searchScopeBook && !win.viewLibrary.searchIndex.remote
    readonly property bool searchScoped: searchInNotebook && canScopeSearch
    // The IDs of a notebook and of every notebook below it.
    function notebookSubtree(b) {
        const ids = []
        const queue = b ? [b] : []
        const seen = new Set()
        while (queue.length) {
            const next = queue.shift()
            if (seen.has(next.id))
                continue
            seen.add(next.id)
            ids.push(next.id)
            for (const child of subbooks(next))
                queue.push(child)
        }
        return ids
    }
    function setSearchInNotebook(inNotebook) {
        if (searchInNotebook === inNotebook)
            return
        searchInNotebook = inNotebook
        // Results in another scope are a new list: the selection and the list start at the top.
        searchSelectionQuery = ""
        if (typedQuery)
            runSearch(searchPageSize)
    }
    // Starts a search for the field's text; a newer search makes the older ones stop.
    function runSearch(count) {
        searchLoadingMore = false
        searchGeneration = win.viewLibrary.searchIndex.search(typedQuery, count, 0,
                                                              searchScoped ? notebookSubtree(searchScopeBook) : [])
        if (!typedQuery)
            showSearchResults(searchGeneration, "", [], 0, 0, false)
    }

    function showSearchResults(generation, term, notes, offset, total, titlesOnly) {
        if (generation !== searchGeneration || offset !== (offset ? searchResults.notes.length : 0))
            return
        const page = notes.map(searchResult)
        // The service may find notes in notebooks that the shelf does not list yet (JOPL-0213).
        if (win.viewLibrary.searchIndex.remote) {
            for (const note of notes)
                resolveSearchNotebook(note.notebookId)
        }
        const loaded = offset ? searchResults.notes.concat(page) : page
        const position = offset ? searchListPosition() : null
        if (!offset)
            searchNotebooks = notebookResults(term)
        searchLoadingMore = false
        searchNoteTotal = total
        searchTitlesOnly = titlesOnly
        // The selection reads the results' query, then `query` follows, so the preview's loading
        // status is spoken before the search's own.
        resultsQuery = term
        searchResults = {notes: loaded, notebooks: loaded.length >= total ? searchNotebooks : []}
        query = term
        // A new page replaces the list's model, so the list goes back to where it was.
        if (offset)
            setSearchPosition(position)
        if (openWhenShown && !offset && term === typedQuery) {
            openWhenShown = false
            if (term)
                openSearchResult(selectedSearchResult)
        }
    }

    // A note result from the index as a plain object with its path. The list and the selection
    // compare results by identity, so each one is made once.
    function searchResult(note) {
        return {
            kind: "note", id: note.id, notebookId: note.notebookId, title: note.title, titleMatch: note.titleMatch,
            path: path(bookById(note.notebookId)), excerpt: note.excerpt,
            matchRanges: {title: Array.from(note.matchRanges.title), excerpt: Array.from(note.matchRanges.excerpt)}
        }
    }

    // Return opens the selected result. Typed text whose results have not arrived runs now, and
    // its first result opens when they do.
    function acceptSearch() {
        if (typedQuery && (typedQuery !== query || searchDebounce.waiting)) {
            searchDebounce.waiting = false
            runSearch(searchPageSize)
            openWhenShown = true
        } else if (query) {
            openSearchResult(selectedSearchResult)
        }
    }

    // Asks for the next page of note results, when the list or the selection reaches the end.
    function loadMoreSearchResults() {
        if (searchLoadingMore || !query || searchResults.notes.length >= searchNoteTotal)
            return
        searchLoadingMore = true
        win.viewLibrary.searchIndex.more(searchGeneration, searchResults.notes.length, searchPageSize)
    }

    // The notebooks whose titles hold the term, in the search scope. A tag search lists no notebooks.
    function notebookResults(term) {
        const search = SearchText.searchMatcher(term)
        if (!search || search.tag)
            return []
        const results = []
        const scope = searchScoped ? new Set(notebookSubtree(searchScopeBook)) : null
        for (const notebook of books.rows()) {
            if (scope && !scope.has(notebook.id))
                continue
            const titleRanges = SearchText.matchRanges(notebook.title, search.matcher)
            if (titleRanges.length) {
                results.push({
                    kind: "notebook", id: notebook.id, notebookId: notebook.id, title: notebook.title,
                    path: path(bookById(notebook.parent_id)), emoji: emoji(notebook), titleMatch: true, excerpt: "",
                    matchRanges: {title: titleRanges, excerpt: []}, directNoteCount: noteCount(notebook)
                })
            }
        }
        return results
    }

    // Library has updated the note rows and the search index; a moved row may need its notebook.
    function reconcileSearchNotes(updated) {
        for (const row of updated)
            resolveSearchNotebook(row.parent_id)
    }

    function resolveSearchNotebook(id) {
        if (!id || hasBook(id) || Array.from(searchNotebookRequests.values()).includes(id))
            return
        const requestId = -(++searchNotebookRequestId)
        searchNotebookRequests = new Map(searchNotebookRequests).set(requestId, id)
        win.viewLibrary.loadNotebook(id, requestId)
    }

    function addNotebook(notebook) {
        win.viewLibrary.addNotebook(notebook)
    }

    function retrySearch() {
        searchState = "loading"
        win.viewLibrary.retrySearchLoad()
        // A search on the service runs again (JOPL-0213).
        if (win.viewLibrary.searchIndex.remote && typedQuery)
            runSearch(Math.max(searchPageSize, searchResults.notes.length))
    }

    // A cover's child notebook and note counts, shared by its caption and its accessible text.
    function bookCounts(book) {
        const nested = subbookCount(book), count = noteCount(book)
        const notes = count + (count === 1 ? qsTr(" note") : qsTr(" notes"))
        return nested ? [nested + (nested === 1 ? qsTr(" notebook") : qsTr(" notebooks")), notes] : [notes]
    }

    function searchResultTitle(result) {
        return (result.emoji ? result.emoji + " " : "") + result.title
    }

    function resultCountText(count, complete) {
        if (complete)
            return count === 1 ? qsTr("1 result") : qsTr("%1 results").arg(count)
        return count === 1 ? qsTr("1 result so far") : qsTr("%1 results so far").arg(count)
    }

    function startSearch() {
        if (editing || pending)
            return
        if (searchOpened) {
            returnToSearch()
            return
        }
        // A new search starts in All notebooks. "This notebook" is the one open now, if any.
        searchScopeBook = book
        searchInNotebook = false
        searchActive = true
        updateSearchSelection()
        findBox.forceActiveFocus(Qt.ShortcutFocusReason)
    }

    // A tag link starts a new search for that tag, even when the reader was opened from another search.
    function searchTag(tag) {
        if (editing || pending)
            return
        if (searchOpened)
            closeSearch()
        findBox.text = "#" + tag
        startSearch()
    }

    function closeSearch() {
        // The search field and the Close search action hide with the workspace.
        if (searchActive)
            restoreFocus("search")
        searchActive = false
        searchOpened = false
        searchPreviewRequested = false
        searchSelection = null
        searchSelectionQuery = ""
        searchPosition = null
        findBox.clear()
        setSearchPosition(null)
        loadSearchPreview(null)
    }

    // The results list makes only the rows near its view and estimates the height of the others,
    // so its contentY changes meaning as it makes rows. A position is the top row and the distance
    // from that row's top, or the distance from the list's start (its originY, where the header
    // sits) while the header is at the top.
    function searchListPosition() {
        const view = resultsList
        const row = view.indexAt(view.width / 2, view.contentY)
        const item = row >= 0 ? view.itemAtIndex(row) : null
        return item ? {row, offset: view.contentY - item.y} : {row: -1, offset: view.contentY - view.originY}
    }
    // Scrolls the results to a position from searchListPosition(), or to the top for null. The
    // list makes the top row first, so its size estimate holds the rows of that view.
    function setSearchPosition(position) {
        const view = resultsList
        if (position && position.row >= 0 && position.row < view.count) {
            view.positionViewAtIndex(position.row, ListView.Beginning)
            view.forceLayout()
            const item = view.itemAtIndex(position.row)
            if (item) {
                view.contentY = item.y + position.offset
                return
            }
        }
        view.contentY = view.originY + (position?.row < 0 ? position.offset : 0)
    }

    function isSearchSelected(result) {
        return !!searchSelection && searchSelection.kind === result.kind && searchSelection.id === result.id
    }

    function updateSearchSelection() {
        const newQuery = searchSelectionQuery !== resultsQuery
        if (newQuery) {
            searchSelectionQuery = resultsQuery
            searchPreviewRequested = false
            setSearchPosition(null)
        }
        // Read the hits now: the selectedSearchResult binding can still hold a result that the new
        // hits no longer have.
        const selected = newQuery ? null : searchHits.find(isSearchSelected) ?? null
        selectSearchResult(selected ?? searchHits[0] ?? null)
    }

    function selectSearchResult(result) {
        if (result ? isSearchSelected(result) : !searchSelection)
            return
        searchSelection = result ? {kind: result.kind, id: result.id} : null
        loadSearchPreview(result)
    }

    function showSearchPreview(reason: int) {
        searchPreviewRequested = true
        backFromSearchPreview.forceActiveFocus(reason)
    }

    function moveSearchSelection(step) {
        if (!searchHits.length)
            return
        const index = searchHits.findIndex(isSearchSelected)
        const next = Math.max(0, Math.min(index + step, searchHits.length - 1))
        selectSearchResult(searchHits[next])
        // The selection loads the next page before it reaches the last loaded result.
        if (next >= searchResults.notes.length - 5)
            loadMoreSearchResults()
        // The list makes the row if it has none yet, and scrolls only as far as it must.
        resultsList.positionViewAtIndex(next, ListView.Contain)
    }

    // A body-only result's preview opens at its first body match, once the body is laid out,
    // unless the person scrolled the preview first. After that the scroll is theirs.
    onSearchPreviewNoteChanged: {
        previewMatches.reset()
        previewMatchStart.tries = 0
        if (searchPreviewNote)
            previewMatchStart.restart()
    }
    Timer {
        id:previewMatchStart
        property int tries:0
        interval:50
        onTriggered:win.showFirstPreviewMatch()
    }
    function showFirstPreviewMatch() {
        const view = previewScroll.contentItem
        if (!searchPreviewNote || view.moving || view.contentY > 0)
            return
        previewMatches.refresh()
        // The title's marks count too, but they lay out before the body's, so wait for a body mark.
        const bodyMarks = previewMatches.count - previewMatches.leadingMarks().length
        const bodyOnly = !selectedSearchResult?.matchRanges?.title?.length
        if (bodyMarks && bodyOnly)
            previewMatches.first()
        else if (!bodyMarks && ++previewMatchStart.tries < 20)
            previewMatchStart.restart()
    }

    function loadSearchPreview(result) {
        ++searchPreviewRequest
        searchPreviewNote = null
        searchPreviewLoading = false
        searchPreviewError = ""
        previewScroll.contentItem.contentY = 0
        if (result?.kind !== "note")
            return
        searchPreviewLoading = true
        win.viewLibrary.previewNote(result.id, searchPreviewRequest)
    }

    function showSearchPreviewNote(note) {
        searchPreviewLoading = false
        searchPreviewError = ""
        searchPreviewNote = note
    }

    function openSearchResult(result) {
        if (!searchActive || editing || pending || !result)
            return
        const note = result.kind === "note" ? notes.get(result.id) : null
        const notebook = result.kind === "notebook" ? bookById(result.id) : null
        if (!note && !notebook)
            return
        searchPosition = searchListPosition()
        searchOpened = true
        searchPreviewRequested = false
        searchActive = false
        loadSearchPreview(null)
        if (note)
            openNoteInNotebook(note)
        else
            openBook(notebook)
    }

    function returnToSearch() {
        if (!searchOpened || editing || pending)
            return
        searchOpened = false
        searchActive = true
        const restored = selectedSearchResult
        updateSearchSelection()
        if (restored && isSearchSelected(restored))
            loadSearchPreview(restored)
        findBox.forceActiveFocus(Qt.OtherFocusReason)
        const position = searchPosition
        const term = query
        Qt.callLater(() => {
            if (searchActive && query === term)
                setSearchPosition(position)
        })
    }

    function highlightedSearchText(text, ranges, color, prefix = "") {
        const escape = value => value.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
        let html = escape(prefix), cursor = 0
        for (const range of ranges) {
            const end = range.start + range.length
            html += escape(text.slice(cursor, range.start)) + "<b><u><font color='" + color + "'>"
                  + escape(text.slice(range.start, end)) + "</font></u></b>"
            cursor = end
        }
        return html + escape(text.slice(cursor))
    }
    // An outside change moves the focus itself, so it calls this without `moveFocus`.
    function showBook(b, moveFocus = true){
        notebookFirstNote.stop()
        notebookFirstNote.note = null
        const changedBook = book?.id !== b?.id
        const deferSidebar = changedBook && !!b && !narrow && sidebarPreferred && !subbookCount(b) && noteCount(b) > 0
        if (deferSidebar)
            notebookSidebarDeferred = true
        openingNote=null
        book=b;problem="";current=null
        if (!b || (changedBook && !deferSidebar)) {
            notebookSidebarFrame.stop()
            notebookSidebarDeferred = false
        }
        if (changedBook && !notebookSidebarDeferred && toc.contentY !== toc.originY)
            toc.positionViewAtBeginning()
        if (shelfList.contentY !== shelfList.originY)
            shelfList.positionViewAtBeginning()
        if (notebookSidebarDeferred)
            notebookSidebarFrame.restart()
        else if (moveFocus)
            restoreFocus("view")
    }
    // A transition that hides the focused control calls this, so keyboard focus lands on a
    // visible item: "view" after notebook navigation, "search" after search closes and
    // "reader" after a draft closes. Focus moves after the event, when the new view has its
    // items and a closing popup has returned its own focus.
    // A control that takes the focus before the move runs keeps it (see focusTakenSince).
    function restoreFocus(target) {
        restoreFocusOrigin = activeFocusItem
        Qt.callLater(restoreQueuedFocus, target)
    }
    function restoreQueuedFocus(target) {
        const origin = restoreFocusOrigin
        restoreFocusOrigin = null
        if (!focusTakenSince(origin))
            focusTarget(target)
    }
    // Runs the focus move `move` after the event, as a dialog that gives the focus back when it
    // has closed does, unless a control takes the focus first.
    function queueFocusMove(move) {
        const origin = activeFocusItem
        Qt.callLater(() => {
            if (!focusTakenSince(origin))
                move()
        })
    }
    // Whether a shown control took the focus from `origin`, which is still shown, after a focus
    // move was queued there. A click, a key or another dialog put the focus there on purpose, so
    // the queued move must not take it away. Focus that fell back to the window, because
    // `origin` was hidden or destroyed or a closing popup gave it back, is not taken.
    function focusTakenSince(origin) {
        const focused = activeFocusItem
        return !!origin && focused !== origin && shown(origin)
            && !!focused?.parent && focused !== contentItem && shown(focused)
    }
    function focusTarget(target) {
        if (editing || searchActive || discard.visible || connection.visible)
            return
        if (firstRun) {
            firstRunPage.focusFirstAction()
            return
        }
        if (target === "search" && focusFirstOf([searchAction, findBox, libraryAction]))
            return
        if (notebookNavigation.navigationFocus)
            return
        if (target === "reader" && current && focusSidebarRow(sidebarIndex(current.id)))
            return
        const row = sidebarIndex(current?.id)
        if (focusSidebarRow(row >= 0 ? row : sidebarRows.step(-1, 1)))
            return
        // With the sidebar hidden (JOPL-0202), the note takes the focus.
        focusFirstOf([shelfEntry(0), writeFirstNote, notebookSettings, readerScroll, findBox, libraryAction])
    }
    function within(item, ancestor) {
        for (let node = item; node; node = node.parent) {
            if (node === ancestor)
                return true
        }
        return false
    }
    function shown(item) {
        for (let node = item; node; node = node.parent) {
            if (!node.visible)
                return false
        }
        return !!item
    }
    // Elides each word that is wider than a line, so wrapped text breaks only between words.
    function fitWords(text, metrics, lineWidth) {
        if (lineWidth <= 0)
            return text
        return text.split(/(\s+)/).map(part => /^\s*$/.test(part) || metrics.advanceWidth(part) <= lineWidth
            ? part : metrics.elidedText(part, Text.ElideRight, lineWidth)).join("")
    }
    // The KDE style draws keyboard focus for the Tab reason, as on the note open Retry button.
    function focusFirstOf(items) {
        const item = items.find(candidate => shown(candidate) && candidate.enabled)
        item?.forceActiveFocus(Qt.TabFocusReason)
        return !!item
    }
    // The next entry row from a sidebar row, skipping section headings.
    function stepSidebarRow(index, step) {
        return sidebarRows.step(index, step)
    }
    // Scrolls a flickable only as far as needed to show part of an item, by default all of it.
    function reveal(flickable, item, top = 0, height = item.height) {
        const y = item.mapToItem(flickable.contentItem, 0, top).y
        let target = flickable.contentY
        if (y + height > flickable.contentY + flickable.height)
            target = y + height - flickable.height
        if (y < target)
            target = y
        flickable.contentY = Math.max(flickable.originY, Math.min(target,
            flickable.originY + flickable.contentHeight - flickable.height))
    }
    // Moves the focus from a sidebar row to the next item outside the list, in the Tab order.
    // The list reuses its rows, so the item after a row in the focus chain can be another row.
    function leaveSidebar(row, forward) {
        let item = row
        for (let step = 0; step < 1000; ++step) {
            item = item.nextItemInFocusChain(forward)
            if (!item || item === row)
                return false
            if (!within(item, toc) && shown(item) && item.enabled) {
                item.forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
                return true
            }
        }
        return false
    }
    // The cover or note at this position of the shelf, covers first, scrolled into view; or null.
    // The shelf makes the lines near its view only (JOPL-0214).
    function shelfEntry(position) {
        if (position < 0 || !shown(shelfList))
            return null
        const note = position - shelfRows.count
        const line = note < 0 ? win.viewLibrary.shelfLines.folderLine(position) : win.viewLibrary.shelfLines.noteLine(note)
        if (line < 0)
            return null
        shelfList.positionViewAtIndex(line, ListView.Contain)
        const item = shelfList.itemAtIndex(line)
        return (note < 0 ? item?.coverAt(position) : item?.note) ?? null
    }
    function focusShelfEntry(position, reason = Qt.TabFocusReason) {
        const item = shelfEntry(position)
        if (!item?.enabled)
            return false
        item.forceActiveFocus(reason)
        return true
    }
    // After the shelf lines change, moves the focus to the cover or note with this ID, when the
    // focused line now shows another one or the focus was lost with a line.
    function keepShelfFocus(id) {
        const focused = activeFocusItem
        if (id !== shelfList.focusedId)
            return
        if (focused?.shelfEntry && shown(focused)) {
            if ((focused.modelData ?? focused.record)?.id === id)
                return
        } else if (focused && focused !== contentItem && shown(focused) && !within(focused, shelfList)) {
            return
        }
        const cover = shelfRows.indexOf(id)
        const note = contents.indexOf(id)
        focusShelfEntry(cover >= 0 ? cover : note >= 0 ? shelfRows.count + note : -1)
    }
    // Moves the focus from a shelf cover or note to the next item outside them, in the Tab order.
    // The list reuses its lines, so the item after an entry in the focus chain can be another entry.
    function leaveShelf(entry, forward) {
        let item = entry
        for (let step = 0; step < 1000; ++step) {
            item = item.nextItemInFocusChain(forward)
            if (!item || item === entry)
                return false
            if (!item.shelfEntry && shown(item) && item.enabled) {
                item.forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
                return true
            }
        }
        return false
    }
    // Scrolls the search preview so that its contents row `index` shows whole.
    function revealPreviewRow(index) {
        const outer = previewScroll.contentItem
        const top = previewContentsArea.rowsTop + index*previewContentsArea.rowHeight
        let target = outer.contentY
        if (top + previewContentsArea.rowHeight > outer.contentY + outer.height)
            target = top + previewContentsArea.rowHeight - outer.height
        if (top < target)
            target = top
        outer.contentY = Math.max(outer.originY, Math.min(target, outer.originY + outer.contentHeight - outer.height))
    }
    function focusPreviewRow(index, reason = Qt.TabFocusReason) {
        if (index < 0 || index >= previewContentsList.count)
            return false
        revealPreviewRow(index)
        previewContentsList.forceLayout()
        const row = previewContentsList.itemAtIndex(index)
        if (!row?.enabled)
            return false
        row.forceActiveFocus(reason)
        return true
    }
    // Moves the focus from a preview contents row to the next item outside the rows.
    function leavePreviewRows(row, forward) {
        let item = row
        for (let step = 0; step < 1000; ++step) {
            item = item.nextItemInFocusChain(forward)
            if (!item || item === row)
                return false
            if (!item.previewEntry && shown(item) && item.enabled) {
                item.forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
                return true
            }
        }
        return false
    }
    function sidebarIndex(id) {
        return id ? sidebarRows.indexOf(id) : -1
    }
    function focusSidebarRow(index, reason = Qt.TabFocusReason) {
        if (index < 0 || !shown(toc))
            return false
        toc.positionViewAtIndex(index, ListView.Contain)
        const row = toc.itemAtIndex(index)?.item
        if (!row?.enabled)
            return false
        // Focus the row before it becomes current, so it keeps this focus reason.
        row.forceActiveFocus(reason)
        toc.currentIndex = index
        return true
    }
    function containSidebarRow(index) {
        if (toc.currentIndex === index && toc.itemAtIndex(index)?.item?.activeFocus)
            toc.positionViewAtIndex(index, ListView.Contain)
    }
    function openBook(b,n){
        if(editing||pending||!b)return
        const changedBook = book?.id !== b.id
        showBook(b)
        // The notebook is shown, so contents holds its notes in order.
        const first=n || (!subbookCount(b) && contents.count && contents.at(0))
        if (!first)
            return
        if (n || !changedBook) {
            openNote(first)
            return
        }
        notebookFirstNote.note = first
        notebookFirstNote.notebookId = b.id
        if (!notebookSidebarDeferred)
            notebookFirstNote.start()
    }
    // Let the notebook heading and sidebar frame paint before making the visible rows.
    property bool notebookSidebarDeferred:false
    Timer {
        id:notebookSidebarFrame
        interval:16
        onTriggered: {
            win.notebookSidebarDeferred = false
            if (toc.contentY !== toc.originY)
                toc.positionViewAtBeginning()
            if (win.current)
                toc.currentIndex = win.sidebarIndex(win.current.id)
            if (!notebookFirstNote.note || !win.sidebarShown)
                win.restoreFocus(win.current ? "reader" : "view")
            if (notebookFirstNote.note)
                notebookFirstNote.start()
        }
    }
    Timer {
        id:notebookFirstNote
        property var note:null
        property string notebookId
        // Give the sidebar layout a frame before starting the automatic note open.
        interval:16
        onTriggered: {
            const first = note
            note = null
            if (win.book?.id === notebookId && !win.current)
                win.openNote(first)
        }
    }
    function openNoteInNotebook(note) {
        if (editing || pending || !note)
            return
        const notebook = bookById(note.parent_id)
        if (notebook)
            openBook(notebook, note)
        else if (serviceLibrary) {
            showBook(null)
            openNote(note)
        }
    }
    function resumeReading() {
        openNoteInNotebook(resumeNote)
    }
    function up(){
        if(!book||pending||editing)return
        const parent=bookById(book.parent_id)
        if(parent)openBook(parent);else home()
    }
    function openNote(n){
        if(editing||pending||!n)return
        notebookFirstNote.stop()
        notebookFirstNote.note = null
        problem=""
        openingNote = {
            requestId: ++noteOpenRequestId,
            notebookId: book?.id,
            summary: {id:n.id,parent_id:n.parent_id,title:n.title,updated_time:n.updated_time},
            failed: false
        }
        current=null
        readerScroll.contentItem.contentY=0
        pending=true
        noteOpenFrame.queued = null
        noteOpenFrame.restart()
        win.viewLibrary.loadNote(n.id, openingNote.requestId)
    }
    Timer {
        id:noteOpenFrame
        interval:16
        property var queued:null
        onTriggered: {
            const result = queued
            queued = null
            if (result && win.isOpeningNote(result.requestId))
                win.applyOpenNote(result.note, result.reason)
        }
    }
    function isOpeningNote(requestId) {
        return !!openingNote && !noteOpenFailed && openingNote.requestId === requestId
            && openingNote.notebookId === book?.id
    }
    function retryNoteOpen() {
        if (noteOpenFailed && openingNote.notebookId === book?.id)
            openNote(openingNote.summary)
    }
    function finishNoteOpen(note, reason) {
        // Let the opening view draw before a fast read starts setting up a long body.
        if (noteOpenFrame.running && readerSections.laysOutInParts(note)) {
            noteOpenFrame.queued = {requestId: openingNote.requestId, note, reason}
            return
        }
        applyOpenNote(note, reason)
    }
    function applyOpenNote(note, reason) {
        win.viewLibrary.recordNote(note)
        win.viewLibrary.updateNoteSummary(note)
        const notebook = bookById(note.parent_id)
        if (book?.id !== notebook?.id)
            showBook(notebook ?? null)
        problem = reason
        readNote(note)
        openingNote = null
        pending = false
    }
    function showNote(n){
        // An attachment link from the previous note no longer opens when its load ends.
        pendingLinkResource=""
        notePositions=null
        current=n
        readerScroll.contentItem.contentY=0
        // The sidebar's current row follows the open note and takes focus, as before.
        const row = sidebarIndex(n.id)
        if (row >= 0)
            toc.currentIndex = row
        if (book && !toc.activeFocus && !notebookNavigation.navigationFocus)
            focusSidebarRow(row)
    }
    function readNote(n){
        showNote(n)
        lastReadId=n.id
        if(resumeKey)resumePrefs.setValue(resumeKey,n.id)
    }
    // Hands a loaded attachment to the desktop's default application (JOPL-0129).
    function openAttachment(id){
        if(win.viewLibrary.openResource(id))
            confirm(qsTr("Opening in the default application"))
        else
            problem=qsTr("Faristol could not open this attachment.")
    }
    function openInJoplin(noteId){
        Qt.openUrlExternally("joplin://x-callback-url/openNote?id="+encodeURIComponent(noteId))
    }
    // The resource ID of a link the person followed while that resource was loading (JOPL-0183).
    property string pendingLinkResource:""
    function followLink(href){
        pendingLinkResource=""
        const tag=MarkdownSections.linkedTag(href)
        if(tag){
            searchTag(tag)
            return
        }
        const match=String(href).match(/(?:^:|^qrc:)\/([0-9a-f]{32})(?:#.*)?$/i)
        if(match){
            const targetId=match[1]
            const note=notes.get(targetId)
            if(note)openNoteInNotebook(note)
            else followResourceLink(targetId)
        }else if(/^https?:\/\//i.test(href))Qt.openUrlExternally(href)
    }
    // A link inside prose can point to an attachment. A loaded video or file opens in the default
    // application; one that is loading opens when it settles. Other IDs go to Joplin (JOPL-0183).
    function followResourceLink(id){
        const resource=win.viewLibrary.resource(id)
        if(resource.state==="loading"){
            pendingLinkResource=id
        }else if(resource.state==="ready"&&resource.kind!=="image"){
            openAttachment(id)
        }else if(canOpenInJoplin){
            openInJoplin(id)
        }
    }
    Connections {
        target:win.pendingLinkResource ? win.viewLibrary : null
        function onResourceChanged(id) {
            if (id.toLowerCase() !== win.pendingLinkResource.toLowerCase())
                return
            win.pendingLinkResource = ""
            win.followResourceLink(id)
        }
    }
    function openScratchpad() {
        if (pending || editing || importing || inScratchpad)
            return
        const scratch = library.scratchpad
        const reason = scratch.openScratchpad()
        if (reason) {
            problem = reason
            return
        }
        closeSearch()
        searchNotebookRequests = new Map()
        librarySearchStateBeforeScratchpad = searchState
        searchState = "loading"
        fixtureLastReadBeforeScratchpad = librarySource === LibrarySource.Fixture ? lastReadId : ""
        pendingLinkResource = ""
        book = null
        current = null
        inScratchpad = true
        librarySource = scratch.sourceKind
        lastReadId = ""
        resumeKey = ""
        openBook(books.at(0))
    }

    function leaveScratchpad() {
        if (!inScratchpad)
            return
        closeSearch()
        searchNotebookRequests = new Map()
        openingNote = null
        book = null
        current = null
        pendingLinkResource = ""
        inScratchpad = false
        library.scratchpad.close()
        librarySource = library.sourceKind
        searchState = librarySearchStateBeforeScratchpad
        restoreLastRead()
        if (librarySource === LibrarySource.Fixture && notes.has(fixtureLastReadBeforeScratchpad))
            lastReadId = fixtureLastReadBeforeScratchpad
        fixtureLastReadBeforeScratchpad = ""
    }

    function deleteScratchNote() {
        if (!inScratchpad || pending || editing || !current)
            return
        const reason = win.viewLibrary.deleteScratchNote(current)
        if (reason) {
            problem = reason
            return
        }
        if (lastReadId === current.id)
            lastReadId = ""
        openBook(book)
        confirm(qsTr("Deleted"))
    }

    function home(){
        if(editing||pending)return
        leaveScratchpad()
        openingNote=null
        book=null;current=null
        closeSearch()
        problem=""
        shelfList.positionViewAtBeginning()
        restoreFocus("view")
    }
    // The active source decides which notes Faristol may edit.
    readonly property bool canEdit: !!current && canSaveNotes && current.parent_id === book?.id
        && win.viewLibrary.editable(current)
    // Why the open note cannot be edited, from the source's read_only_reason, or "" when it can be
    // edited. The reader notice, the Edit tooltip and the draft state show it (JOPL-0137).
    readonly property string readOnlyText: !current || canEdit ? ""
        : readOnlyMessage(current.read_only_reason || (canSaveNotes ? "" : "library"))
    function readOnlyMessage(reason) {
        switch (reason) {
        case "encrypted": return qsTr("This note is encrypted or locked, so Faristol cannot show or edit it.")
        case "format": return qsTr("Faristol cannot show or edit notes in this format.")
        case "trash": return qsTr("This note is in the trash. Restore it in Joplin to edit it.")
        case "shared": return qsTr("This note is shared. Faristol does not edit shared notes.")
        case "html": return qsTr("This is an HTML note. Faristol edits Markdown notes only.")
        case "library": return qsTr("Faristol does not edit notes in this library.")
        default: return ""
        }
    }
    readonly property bool titleChanged: titleInput.text !== draftTitleBaseline
    // Keep the draft comparison in the document so QML does not hash the whole body.
    readonly property bool bodyChanged: bodyInput.differsFromSaved
    readonly property bool draftChanged: titleChanged || bodyChanged
    // The draft has text other than white space. The test stops at the first such character.
    readonly property bool draftHasText: /\S/.test(titleInput.text) || /\S/.test(bodyInput.text)
    // The title that a draft with an empty title field saves, from the start of its body. Only the
    // start is read, so a long body costs nothing more per key press.
    readonly property string derivedTitle: editing && !titleInput.text.trim()
        ? MarkdownSections.draftTitle(bodyInput.text.slice(0, 4096)) : ""
    // The title that Save writes: the one typed, or else the one from the body.
    readonly property string draftSaveTitle: titleInput.text.trim() || derivedTitle
    readonly property bool canSave: editing && !pending && !attaching && (creating || draftChanged)
        && canSaveNotes && (creating || canEdit)
        && ((!creating && !titleChanged) || draftHasText)
    // Tells the writer why Save is or is not available.
    readonly property string draftState: !editing ? ""
        : pending ? qsTr("Saving…")
        : attaching ? qsTr("Attaching files…")
        : !canSaveNotes || (!creating && !canEdit) ? (!creating && readOnlyText) || qsTr("Saving is unavailable")
        : (creating || titleChanged) && !draftHasText ? qsTr("Write something to save")
        : creating ? qsTr("Not saved yet")
        : draftChanged ? qsTr("Unsaved changes")
        : qsTr("No changes to save")
    function startNoteInNotebook(notebookId) {
        const destination = bookById(notebookId)
        if (editing || pending || !canSaveNotes || !destination)
            return
        pickFromSidebar(() => {
            if (book?.id !== notebookId)
                showBook(destination)
        })
        edit(true)
    }
    function edit(isNew){
        if(pending||!book||!canSaveNotes||(!isNew&&!canEdit))return
        longDraftShow.stop()
        openingNote=null
        // The mode goes first, so a body that opens as raw Markdown does not load as formatted text.
        bodyInput.mode=storedEditorMode()
        creating=isNew; attachments=[]; titleInput.text=isNew?"":current.title; bodyInput.text=isNew?"":current.body
        draftTitleBaseline=titleInput.text
        draftBodyBaseline=bodyInput.text
        if (!isNew && bodyInput.loading) {
            longDraftShow.requestId = noteOpenRequestId
            longDraftShow.noteId = current.id
            longDraftShow.start()
        } else {
            showDraft(isNew)
        }
    }
    function showDraft(isNew) {
        editing=true;problem="";clearReload()
        // A new note starts in the body; an empty title comes from it on save.
        if (!isNew && bodyInput.loading) {
            longDraftFocus.previous = activeFocusItem
            longDraftFocus.restart()
        } else
            bodyInput.forceActiveFocus()
    }
    Timer {
        id:longDraftShow
        interval:16
        property int requestId
        property string noteId
        // Start loading the body first and lay out the draft on the next frame.
        onTriggered: {
            if (!win.editing && !win.pending && win.canEdit && win.noteOpenRequestId === requestId && win.current?.id === noteId)
                win.showDraft(false)
        }
    }
    Timer {
        id:longDraftFocus
        interval:16
        property Item previous:null
        onTriggered: {
            if (win.editing && !win.creating && (win.activeFocusItem === previous || !win.shown(win.activeFocusItem)))
                bodyInput.forceActiveFocus()
            previous = null
        }
    }
    function clearReload() {
        saveConflicted = false
        draftNoteRemoved = false
        reloadRequestId = 0
        reloadedDraft = null
    }
    // Reads the current version of the note whose save found a conflict. Nothing is written.
    function reloadNote() {
        if (!saveConflicted || !editing || creating || pending || !current)
            return
        reloadRequestId = ++noteOpenRequestId
        pending = true
        win.viewLibrary.loadNote(current.id, reloadRequestId)
    }
    // Shows the current version in the editor and keeps the replaced draft to copy or reapply.
    function finishReload(note) {
        reloadedDraft = {title: titleInput.text, body: bodyInput.text}
        reloadRequestId = 0
        saveConflicted = false
        pending = false
        problem = ""
        win.viewLibrary.updateNoteSummary(note)
        win.viewLibrary.recordNote(note)
        if (win.book?.id !== note.parent_id && win.hasBook(note.parent_id))
            win.book = win.bookById(note.parent_id)
        current = note
        titleInput.text = note.title
        bodyInput.text = typeof note.body === "string" ? note.body : ""
        draftTitleBaseline = titleInput.text
        draftBodyBaseline = bodyInput.text
        confirm(qsTr("Reloaded the current version"))
    }
    function reapplyDraft() {
        if (!reloadedDraft || pending)
            return
        titleInput.text = reloadedDraft.title
        bodyInput.text = reloadedDraft.body
        reloadedDraft = null
        bodyInput.forceActiveFocus()
    }
    // Stores each file dropped on the editor as a resource of the open library. Its link goes in at
    // the drop position when the library confirms it; a failure keeps the draft and shows why.
    function attachFiles(urls, position) {
        if (!editing || pending)
            return
        const added = urls.map(file => ({
            requestId: ++attachRequestId,
            reservation: bodyInput.reserveInsertion(position),
            file: file,
            name: decodeURIComponent(String(file).replace(/[/]+$/, "").split("/").pop())
        }))
        problem = ""
        attachments = attachments.concat(added)
        for (const entry of added)
            win.viewLibrary.attachFile(entry.file, entry.requestId, creating ? book.id : current.id)
    }
    function finishAttach(requestId, resource, reason) {
        const entry = attachments.find(item => item.requestId === requestId)
        if (!entry)
            return
        attachments = attachments.filter(item => item !== entry)
        if (!resource) {
            bodyInput.releaseInsertion(entry.reservation)
            problem = reason
            return
        }
        const stored = Object.assign({}, resource, {title: resource.title || entry.name})
        if (bodyInput.insertResource(entry.reservation, stored, entry.file))
            confirm(qsTr("Attached “%1”").arg(stored.title))
    }
    function save(){
        if(!canSave)return
        const changes={}
        if(creating||titleChanged)changes.title=draftSaveTitle
        if(creating||bodyChanged)changes.body=bodyInput.text
        const original=creating?{}:current
        submitSave(book.id, original, changes)
    }
    function submitSave(notebookId, original, changes) {
        pending = true
        pendingSaveId = ++saveRequestId
        win.viewLibrary.saveNote(notebookId, original, changes, pendingSaveId)
    }
    // Library has already put the saved note in the note rows and the search index.
    function applySave(n){
        if(creating && (n.title !== draftSaveTitle || n.body !== bodyInput.text)) {
            current=n;creating=false
            draftTitleBaseline=n.title
            draftBodyBaseline=n.body
            problem=qsTr("Joplin confirmed the original save. Your newer edits are still unsaved.")
            return
        }
        // The save checked the current version, so no earlier outside change is left to read.
        outsideIds.delete(n.id)
        editing=false;creating=false;problem="";clearReload();readNote(n)
        // readNote() focuses the note's sidebar row. With the sidebar hidden, the reader takes
        // the focus from the closed draft (JOPL-0206).
        if (!sidebarShown)
            focusNote()
        confirm(qsTr("Saved"))
    }
    function confirm(text) {
        // Clear first, so a repeated confirmation still changes the accessible name.
        confirmation=""
        confirmation=text
        confirmationTimer.restart()
    }
    // Notebooks in tree order. Only the import wizard needs each row's full path.
    function notebookTree(includePaths = false) {
        const rows = [], seen = new Set(), shelves = new Map()
        // One pass groups the sorted notebooks by shelf, as subbooks() would one shelf at a time.
        for (const notebook of books.rows()) {
            const shelf = hasBook(notebook.parent_id) ? notebook.parent_id : ""
            if (!shelves.has(shelf))
                shelves.set(shelf, [])
            shelves.get(shelf).push(notebook)
        }
        const add = (parent, depth) => {
            for (const notebook of shelves.get(parent ? parent.id : "") ?? []) {
                if (seen.has(notebook.id))
                    continue
                seen.add(notebook.id)
                const row = {id: notebook.id, label: label(notebook), depth: depth}
                if (includePaths)
                    row.path = path(notebook)
                rows.push(row)
                add(notebook, depth + 1)
            }
        }
        add(null, 0)
        return rows
    }
    // The notebooks in tree order, in the {value, text, depth, parent, path} shape of
    // NotebookScopePicker, for the Move dialogs.
    function notebookPickerRows() {
        return notebookTree(true).map(row => ({value: row.id, text: row.label, depth: row.depth, path: row.path,
                                               parent: notebookParent(bookById(row.id))}))
    }
    readonly property bool canImport: !inScratchpad && canSaveNotes && books.count > 0 && !editing && !pending && !searchActive
    function startImport() {
        if (!canImport)
            return
        importer.notebooks = notebookTree(true)
        importer.defaultNotebookId = book?.id ?? ""
        importer.start()
    }
    // The import that is storing images or saving its note: {notebookId, title, body, links,
    // waiting, total}. `links` maps an image link of `body` to its resource link, and `waiting`
    // lists the images the library has not stored yet as {requestId, link, url} (JOPL-0179).
    property var importRequest: null
    // The resource IDs of images that this wizard session stored, by image file URL. A retry after
    // a failed save uses them again instead of storing the images twice. Closing the wizard deletes
    // the ones that no imported note links (JOPL-0194).
    property var importedImages: ({})
    // Deletes of stored resources that the library has not answered, by resource ID:
    // {key, retry} (JOPL-0196).
    property var deleteRequests: ({})
    // The window waits for deleteRequests before it closes, up to closeDeadline.
    property bool closingAfterDeletes: false
    // The deletes that Faristol still has to make in the library `key`, as {id, note}: the resource
    // ID, and the unconfirmed note of the import that stored it, or "". Settings keep only IDs:
    // "<id>" or "<id>:<note>" (JOPL-0201).
    function pendingDeletes(key) {
        return String(pendingDeletePrefs.value(key, "")).split(" ").map(entry => /^([0-9a-f]{32})(?::([0-9a-f]{32}))?$/.exec(entry))
            .filter(match => match).map(match => ({id: match[1], note: match[2] ?? ""}))
    }
    function setPendingDeletes(key, entries) {
        pendingDeletePrefs.setValue(key, entries.map(entry => entry.note ? entry.id + ":" + entry.note : entry.id).join(" "))
    }
    // Deletes resources that this library stored, unless a note links them. `entries` are
    // {id, note}, as pendingDeletes gives them. Each entry goes to the pending list before its
    // request, so a delete that fails or never answers, as when Faristol quits, is tried again on the
    // next load of the library. `retry` marks that one retry, which checks the note again.
    function deleteStoredResources(entries, retry) {
        if (!entries.length)
            return
        const key = resumeKey
        const pending = key ? pendingDeletes(key) : []
        if (key && !retry)
            setPendingDeletes(key, pending.concat(entries.filter(entry => !pending.some(other => other.id === entry.id))))
        const requests = Object.assign({}, deleteRequests)
        for (const entry of entries)
            requests[entry.id] = {key: key, retry: retry}
        deleteRequests = requests
        for (const entry of entries) {
            if (retry)
                library.deletePendingResource(entry.id, entry.note)
            else
                library.deleteUnlinkedResource(entry.id)
        }
    }
    function finishDelete(id, deleted) {
        const request = deleteRequests[id]
        if (!request)
            return
        const requests = Object.assign({}, deleteRequests)
        delete requests[id]
        deleteRequests = requests
        // A pending delete gets one retry, so a resource that a note links is not tried again.
        if (request.key && (deleted || request.retry))
            setPendingDeletes(request.key, pendingDeletes(request.key).filter(other => other.id !== id))
        if (closingAfterDeletes && !Object.keys(requests).length)
            Qt.callLater(finishClosing)
    }
    // Images stored for an import that ended without a note. Each source checks the unconfirmed
    // note before discardCreateDraft forgets it (JOPL-0194), and a retry checks it again (JOPL-0201).
    function cleanUpImport() {
        const note = win.viewLibrary.unconfirmedNote()
        deleteStoredResources(Object.values(importedImages).map(id => ({id: id, note: note})), false)
        importedImages = {}
        // A create that Faristol could not confirm must not become the next import or new note.
        if (importer.problem)
            win.viewLibrary.discardCreateDraft()
    }
    function finishClosing() {
        if (!closingAfterDeletes)
            return
        closeDeadline.stop()
        close()
        closingAfterDeletes = false
    }
    Timer { id: closeDeadline; interval: 3000; onTriggered: win.finishClosing() }
    // Creates the imported note through the same create path as New note, in the chosen notebook.
    // A Word document's images become resources of the library first, and the note links them.
    function importNote(notebookId, title, body, images) {
        if (inScratchpad || pending || !canSaveNotes || !hasBook(notebookId))
            return
        importing = true
        pending = true
        const links = {}, waiting = []
        for (const image of images ?? []) {
            const stored = importedImages[importImageKey(notebookId, image.url)]
            if (stored)
                links[image.link] = ":/" + stored
            else
                waiting.push({requestId: ++attachRequestId, link: image.link, url: image.url})
        }
        importRequest = {notebookId: notebookId, title: title, body: body, links: links, waiting: waiting, total: images?.length ?? 0}
        if (!waiting.length)
            saveImport()
        for (const entry of waiting)
            win.viewLibrary.attachFile(entry.url, entry.requestId, notebookId)
    }
    // A stored image belongs to its notebook's share, so a retry in another notebook stores it again.
    function importImageKey(notebookId, url) {
        return notebookId + "\n" + String(url)
    }
    // Records a stored or failed image of the running import and saves the note after the last
    // one. Returns false when `requestId` is not an image of the import.
    function finishImportImage(requestId, resource) {
        const entry = importRequest?.waiting.find(item => item.requestId === requestId)
        if (!entry)
            return false
        importRequest.waiting = importRequest.waiting.filter(item => item !== entry)
        if (resource) {
            importedImages[importImageKey(importRequest.notebookId, entry.url)] = resource.id
            importRequest.links[entry.link] = ":/" + resource.id
        }
        if (!importRequest.waiting.length)
            saveImport()
        return true
    }
    // An image the library could not store loses its link, as the wizard's skipped images do.
    function saveImport() {
        const request = importRequest
        const body = request.total ? importer.wordFile.linkImages(request.body, request.links) : request.body
        submitSave(request.notebookId, {}, {title: request.title, body: body})
    }
    function finishImport(n) {
        const skipped = importRequest ? importRequest.total - Object.keys(importRequest.links).length : 0
        // The saved note links these images, so closing the wizard keeps them.
        const linked = Object.values(importRequest?.links ?? {}).map(link => link.slice(2))
        for (const url of Object.keys(importedImages)) {
            if (linked.includes(importedImages[url]))
                delete importedImages[url]
        }
        importRequest = null
        importing = false
        pending = false
        // Library has already put the imported note in the note rows and the search index.
        importer.close()
        showBook(bookById(n.parent_id) ?? null)
        readNote(n)
        confirm(skipped ? qsTr("Imported “%1” without %n image(s)", "", skipped).arg(n.title) : qsTr("Imported “%1”").arg(n.title))
    }
    function failImport(reason) {
        importRequest = null
        importing = false
        pending = false
        importer.problem = reason
    }
    function discardDraft(){
        if(creating)win.viewLibrary.discardCreateDraft()
        // These notices are about the draft.
        if(saveConflicted||draftNoteRemoved)problem=""
        editing=false;creating=false;clearReload()
        // The editor hides; focus the open note as the Save path does.
        restoreFocus("reader")
    }
    function cancelEdit(){
        if(pending)return
        if(draftChanged)discard.open()
        else discardDraft()
    }
    property bool quitting: false
    property bool disconnecting: false
    function disconnectLibrary() {
        if (!serviceLibrary || pending)
            return
        if (editing && draftChanged) {
            disconnecting = true
            discard.open()
            return
        }
        if (editing)
            discardDraft()
        library.disconnectService()
        closeSearch()
        searchNotebookRequests = new Map()
        searchState = "complete"
        openingNote = null
        lastReadId = ""
        resumeKey = ""
        problem = ""
        // Disconnect returns to the configured sync folder, read again from disk (JOPL-0111).
        // With no folder, or one that no longer opens, the first-run state shows (JOPL-0104).
        const folder = String(connectionPrefs.value("syncFolder", ""))
        if (folder) {
            // home() clears the problem, so it runs before a refused folder sets its reason.
            home()
            openSyncFolder(folder)
            return
        }
        // Library emptied its rows when the service closed.
        librarySource = win.viewLibrary.sourceKind
        home()
    }
    // Move to Trash (issue #18). The open library moves notes and notebooks to Joplin's Trash
    // through Library's desktop trash wrapper: a writable sync folder or the Joplin service, never
    // the fixture, the Scratchpad or a read-only sync folder.
    readonly property bool canTrash: !inScratchpad && library.canTrash
    // Rename… in the notebook actions. Library renames notebooks where it can trash them.
    readonly property bool canRenameNotebooks: canTrash
    // Why the notebook row `notebook` cannot be renamed, or "". Both backends refuse an encrypted,
    // locked or shared notebook, as for notes moving into it (notebookAcceptsNotes).
    function notebookRenameReason(notebook) {
        if (!notebook?.id || notebookAcceptsNotes(notebook))
            return ""
        return qsTr("Faristol cannot rename an encrypted, locked or shared notebook.")
    }
    // The note that the discard dialog moves to the Trash after Discard, or null.
    property var trashingNote: null
    // Trash and restore requests that have not finished, by retry key. Each is an operation
    // record: {notebook, id, title, retryKey, restore, etag, revision, count, prefsKey, retried,
    // resumed, origin}. `etag` is the trash result's etag, which a restore sends; `revision` is
    // the item's revision that the first trash attempt read, which a retry sends again; `count`
    // is the number of items inside a notebook, from the confirmation dialog; `origin` is where
    // the window was before the call (see trashOrigin), or null for a resumed request.
    property var trashRequests: ({})
    // The successful trash that the Undo message restores, or null.
    property var trashOperation: null
    // The Undo message: {text, spoken, undoable}, or null. `spoken` is what screen readers hear.
    property var trashNotice: null
    // Why the last trash or restore failed, shown by the trashError message.
    property string trashProblem: ""
    // A retry key for one trash or restore: 32 hex digits, as Library makes them. QML makes it so
    // that the pending entry is stored before the call.
    function newTrashKey() {
        let key = ""
        for (let part = 0; part < 4; ++part)
            key += Math.floor(Math.random() * 0x100000000).toString(16).padStart(8, "0")
        return key
    }
    // Where the window is before a trash, so that the navigation after it (afterTrash) knows what
    // was open: the open note, its position among the notes of the open notebook and its
    // neighbours there, the open notebook and its ancestors (top first), the Resume note and its
    // notebook, and the list row that had the focus. A notebook trash also records the notebook
    // and the notebooks inside it as the window knows them, because they leave the rows before the
    // result arrives.
    function trashOrigin(fields) {
        const noteId = current?.id ?? ""
        const index = noteId ? contents.indexOf(noteId) : -1
        return {
            noteId: noteId,
            bookId: book?.id ?? "",
            bookTrail: lineage(book).map(entry => entry.id),
            noteIndex: index,
            nextNoteId: index >= 0 && index + 1 < contents.count ? contents.at(index + 1).id : "",
            previousNoteId: index > 0 ? contents.at(index - 1).id : "",
            searchActive: searchActive,
            lastReadId: lastReadId,
            lastReadBookId: lastReadId ? notes.get(lastReadId)?.parent_id ?? "" : "",
            trashedBookIds: fields.notebook ? bookSubtree(fields.id) : [],
            focus: focusedListRow()
        }
    }
    // The notebook `id` and every notebook inside it that the rows hold.
    function bookSubtree(id) {
        const found = [id], seen = new Set(found)
        for (let next = 0; next < found.length; ++next) {
            for (const child of win.viewLibrary.notebookRows.childrenOf(found[next])) {
                if (!seen.has(child.id)) {
                    seen.add(child.id)
                    found.push(child.id)
                }
            }
        }
        return found
    }
    // The list whose row had the keyboard focus last: "sidebar", "shelf" or "tree", or "" for any
    // other control. A menu or dialog keeps the value, so a trash started from a row's menu knows
    // the row, and so does the window when the focused row leaves the list. The shelf has no
    // current row, so focusedShelfPosition keeps the position of its focused cover or note.
    property string focusedList: ""
    property int focusedShelfPosition: -1
    function trackFocusedList(item) {
        if (!item?.parent || item === contentItem || within(item, C.Overlay.overlay))
            return
        focusedList = within(item, toc) ? "sidebar" : within(item, shelfList) ? "shelf"
            : within(item, notebookNavigation) ? "tree" : ""
        if (focusedList === "shelf" && item.shelfEntry)
            focusedShelfPosition = item.position
    }
    // The list and index of the row that had the focus last, see focusedList.
    function focusedListRow() {
        if (focusedList === "sidebar")
            return {list: "sidebar", index: toc.currentIndex}
        if (focusedList === "shelf")
            return {list: "shelf", index: focusedShelfPosition}
        if (focusedList === "tree")
            return {list: "tree", index: notebookNavigation.cursorIndex}
        return {list: "", index: -1}
    }
    // The trash and restore requests that have not ended in the library `key`, stored as JSON so
    // that an interrupted request resumes with its retry key after a restart. Only IDs, keys and
    // revisions are stored, never titles or content. Entries that do not match are ignored.
    function pendingTrash(key) {
        let entries
        try {
            entries = JSON.parse(String(pendingTrashPrefs.value(key, "")) || "[]")
        } catch (error) {
            return []
        }
        const hex = /^[0-9a-f]{32}$/, revision = /^[\x21-\x7e]{0,256}$/
        return Array.isArray(entries) ? entries.filter(entry => entry && typeof entry.notebook === "boolean" && typeof entry.restore === "boolean"
            && hex.test(entry.id) && hex.test(entry.retryKey) && revision.test(entry.revision ?? "") && revision.test(entry.etag ?? "")
            && (!entry.restore || !!entry.etag)) : []
    }
    function setPendingTrash(key, entries) {
        pendingTrashPrefs.setValue(key, entries.length ? JSON.stringify(entries) : "")
    }
    function storePendingTrash(operation) {
        if (!operation.prefsKey)
            return
        const entry = {notebook: operation.notebook, id: operation.id, retryKey: operation.retryKey, restore: operation.restore,
                       revision: operation.revision ?? "", etag: operation.etag ?? ""}
        const entries = pendingTrash(operation.prefsKey).filter(other => other.retryKey !== operation.retryKey)
        setPendingTrash(operation.prefsKey, entries.concat([entry]))
    }
    function forgetPendingTrash(operation) {
        if (operation.prefsKey)
            setPendingTrash(operation.prefsKey, pendingTrash(operation.prefsKey).filter(other => other.retryKey !== operation.retryKey))
    }
    // Moves `note` to the Trash with no dialog. An unsaved draft asks first through the discard
    // dialog; a draft with no changes closes first.
    function trashNote(note) {
        if (!canTrash || pending || !note?.id)
            return
        if (editing && draftChanged) {
            trashingNote = note
            discard.open()
            return
        }
        if (editing)
            discardDraft()
        startTrash({notebook: false, id: note.id, title: note.title || qsTr("Untitled note"), count: 0})
    }
    // Asks before it moves the notebook `book` and its contents to the Trash.
    function trashNotebook(notebook) {
        if (!canTrash || pending || editing || !notebook?.id)
            return
        trashNotebookDialog.choose(notebook)
    }
    // Why Faristol cannot write the note row `note`: "conflict", "locked", "shared", "trash" or
    // "format", or "" when it can. The rules are those of FaristolTrashTree::writable and of the
    // backends' editable checks, which refuse these notes before anything is written. A trash and a
    // move both use them.
    function noteWriteBlock(note) {
        if (!note)
            return ""
        if (Number(note.is_conflict))
            return "conflict"
        if (Number(note.encryption_applied) || Number(note.is_locked) || note.read_only_reason === "encrypted")
            return "locked"
        if (Number(note.is_shared) || (!canEditShared && !!note.share_id) || note.read_only_reason === "shared")
            return "shared"
        if (Number(note.deleted_time) || note.read_only_reason === "trash")
            return "trash"
        if (Number(note.markup_language ?? 1) !== 1 || note.read_only_reason === "html" || note.read_only_reason === "format")
            return "format"
        return ""
    }
    // A short status for a note that Faristol cannot edit, for its list rows: {icon, text}, or
    // null for a note that it can edit. The reader says more under the note's title.
    function noteRowStatus(note) {
        switch (noteWriteBlock(note)) {
        case "conflict":
            return {icon: "emblem-warning", text: qsTr("Conflict copy")}
        case "locked":
            return {icon: "lock", text: qsTr("Encrypted or locked")}
        case "shared":
            return {icon: "emblem-shared", text: qsTr("Shared")}
        case "trash":
            return {icon: "user-trash", text: qsTr("In the Trash")}
        case "format":
            return {icon: "edit-none", text: qsTr("Not Markdown")}
        }
        return null
    }
    // The second line of a note row: the updated date while notes sort by it, so the date
    // explains the order. Other orders show one line.
    function noteRowDate(note) {
        const date = noteRowShortDate(note)
        return date ? qsTr("Updated %1").arg(date) : ""
    }
    // The date of noteRowDate without its label, for a row too narrow for the whole text.
    function noteRowShortDate(note) {
        const time = Number(note?.updated_time ?? 0)
        return noteOrder.startsWith("updated") && time > 0 ? Qt.formatDate(new Date(time), "d MMM yyyy") : ""
    }
    // The accessible description of a sidebar or shelf row: "Notebook" without a note, else the
    // kind, the status of a note that Faristol cannot edit, and a date the row does not show.
    function noteRowDescription(note, hiddenDate) {
        if (!note)
            return qsTr("Notebook")
        const status = noteRowStatus(note)
        const kind = status ? qsTr("Note, %1").arg(status.text) : qsTr("Note")
        return hiddenDate ? qsTr("%1, %2").arg(kind).arg(hiddenDate) : kind
    }
    // Why the note row `note` cannot move to the Trash, or "" when it can.
    function noteTrashReason(note) {
        switch (noteWriteBlock(note)) {
        case "conflict":
            return qsTr("This note is a conflict copy. Resolve or delete it in Joplin.")
        case "locked":
            return qsTr("This note is encrypted or locked, so Faristol cannot move it to the Trash.")
        case "shared":
            return qsTr("This note is shared, so Faristol cannot move it to the Trash.")
        case "trash":
            return qsTr("This note is already in the Trash.")
        case "format":
            return qsTr("Faristol moves only Markdown notes to the Trash. Move this note in Joplin.")
        }
        return ""
    }
    // Why no notebook can move to the Trash in the open library, or "" when one can. A source
    // that declares no notebook trash, such as the Web Clipper service, refuses it by contract
    // (see Library::notebookTrashRefusal).
    readonly property string notebookTrashReason: library.canTrash && !library.canTrashNotebooks ? library.notebookTrashRefusal() : ""
    // Whether a list's Delete key may move a note or notebook to the Trash now. The key is inert
    // while a draft is open.
    readonly property bool trashKeyEnabled: canTrash && !pending && !editing
    // The Delete key, as KDE's Move to Trash. StandardKey.Delete can also be an Emacs-style
    // Ctrl+D on some platform themes, which must not trash anything.
    function isTrashKey(event) {
        return event.key === Qt.Key_Delete && event.matches(StandardKey.Delete)
    }
    // The Menu key or Shift+F10, which open a row's context menu as a right click does.
    function isMenuKey(event) {
        return event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && !!(event.modifiers & Qt.ShiftModifier))
    }
    // Delete on a focused note row moves the note to the Trash. Returns whether the key was used.
    function trashNoteFromKey(note) {
        if (!trashKeyEnabled || !note?.id || noteTrashReason(note))
            return false
        trashNote(note)
        return true
    }
    // Delete on a focused notebook moves it to the Trash after the confirmation dialog.
    function trashNotebookFromKey(notebook) {
        if (!trashKeyEnabled || !notebook?.id || notebookTrashReason)
            return false
        trashNotebook(notebook)
        return true
    }
    // Sends a new trash or restore. Its pending entry is stored before the call.
    function startTrash(fields) {
        const operation = Object.assign({restore: false, etag: "", revision: "", retried: false, resumed: false,
                                         origin: fields.restore ? null : trashOrigin(fields)}, fields)
        operation.retryKey = newTrashKey()
        operation.prefsKey = resumeKey
        hideTrashMessages()
        storePendingTrash(operation)
        sendTrash(operation)
    }
    function sendTrash(operation) {
        const requests = Object.assign({}, trashRequests)
        requests[operation.retryKey] = operation
        trashRequests = requests
        pending = true
        if (operation.restore)
            library.restoreFromTrash(operation.notebook, operation.id, operation.etag, operation.retryKey)
        else
            library.moveToTrash(operation.notebook, operation.id, operation.retryKey, operation.revision)
    }
    // The resumePrefs key of the library that the Undo and error messages belong to.
    property string trashLibraryKey: ""
    // The messages of another library no longer apply. Requests that are still running keep the
    // window pending, and requests that an earlier session left unfinished continue.
    function libraryReadyForTrash() {
        if (trashLibraryKey !== resumeKey || !resumeKey) {
            trashOperation = null
            hideTrashMessages()
            trashLibraryKey = resumeKey
        }
        if (Object.keys(trashRequests).length)
            pending = true
        if (resumeKey)
            resumePendingTrash()
    }
    // A request that the last session left unfinished in this library continues with its stored
    // key, so the trash journal finishes or rolls back the batch, and its outcome shows.
    function resumePendingTrash() {
        const key = resumeKey
        for (const entry of pendingTrash(key)) {
            if (entry.retryKey in trashRequests)
                continue
            const row = (entry.notebook ? library.notebooks : library.notes).get(entry.id)
            sendTrash({notebook: entry.notebook, id: entry.id, title: row?.title ?? "", retryKey: entry.retryKey, restore: entry.restore,
                       etag: entry.etag, revision: entry.revision, count: 0, prefsKey: key, retried: false, resumed: true, origin: null})
        }
    }
    // The journal ties the retry key to the revision that the first attempt read, so a retry after
    // a restart sends that revision again.
    function recordTrashRevision(requestId, revision) {
        const operation = trashRequests[requestId]
        if (!operation || operation.restore)
            return
        operation.revision = revision
        storePendingTrash(operation)
    }
    // Statuses after which the change may still be partly made; the pending entry stays, so the
    // request resumes when the library is ready again.
    readonly property var unsettledTrashStatuses: ["WriteUnconfirmed", "OperationInProgress", "LibraryChanged", "BackendUnavailable"]
    // Whether a trash, restore or move has not finished.
    function changesRunning() {
        return Object.keys(trashRequests).length > 0 || Object.keys(moveRequests).length > 0
    }
    function finishTrash(requestId, result) {
        const operation = trashRequests[requestId]
        if (!operation)
            return
        // An unconfirmed write is sent once more with the same key before it counts as failed.
        if (result.unconfirmed && !operation.retried) {
            operation.retried = true
            sendTrash(operation)
            return
        }
        const requests = Object.assign({}, trashRequests)
        delete requests[requestId]
        trashRequests = requests
        if (!changesRunning())
            pending = false
        if (result.ok || !unsettledTrashStatuses.includes(result.status))
            forgetPendingTrash(operation)
        const title = result.title || operation.title || (operation.notebook ? qsTr("Untitled notebook") : qsTr("Untitled note"))
        if (!result.ok) {
            const reason = result.reason || qsTr("Faristol could not change the Trash.")
            showTrashProblem(operation.restore ? qsTr("Faristol could not restore “%1”. %2").arg(title).arg(reason)
                             : qsTr("Faristol could not move “%1” to the Trash. %2").arg(title).arg(reason))
            return
        }
        if (operation.restore) {
            showTrashNotice({text: qsTr("Restored “%1”").arg(title), spoken: qsTr("Restored “%1”").arg(title), undoable: false})
            return
        }
        const done = Object.assign({}, operation, {title: title, etag: result.etag})
        // changedCount counts the notebook itself.
        const items = result.changedCount !== undefined ? Math.max(0, result.changedCount - 1) : operation.count
        afterTrash(done, result)
        trashOperation = done
        showTrashNotice({
            text: qsTr("Moved “%1” to Trash").arg(title),
            spoken: !operation.notebook || !items ? qsTr("Moved “%1” to Trash").arg(title)
                    : items === 1 ? qsTr("Moved “%1” and 1 item to Trash").arg(title)
                    : qsTr("Moved “%1” and %n items to Trash", "", items).arg(title),
            undoable: true
        })
    }
    // Navigation and cleanup after a successful trash, not after Undo or a restore. `operation`
    // is the operation record (see trashRequests) with the trash result's title and etag; its
    // `origin` says where the window was before the call, and is null for a request resumed after
    // a restart. The window never stays on a trashed note or notebook, Resume and search forget
    // the trashed items, and the focus goes back to the row the person acted from.
    function afterTrash(operation, result) {
        forgetTrashedResume(operation)
        dropTrashedSearchResults(operation)
        const origin = operation.origin
        if (!origin)
            return
        leaveTrashedView(operation, origin)
        Qt.callLater(focusAfterTrash, origin.focus)
    }
    // Whether the successful trash `operation` moved the notebook `id`: the notebook itself or one
    // inside it, as the window knew them before the call. A resumed request knows only the rows.
    function trashMovedBook(operation, id) {
        if (!operation.notebook || !id)
            return false
        const moved = operation.origin?.trashedBookIds
        return moved ? moved.includes(id) : !hasBook(id)
    }
    // Whether the successful trash `operation` moved the note `id`, whose notebook is `parentId`.
    function trashMovedNote(operation, id, parentId) {
        if (!id)
            return false
        if (!operation.notebook)
            return id === operation.id
        return operation.origin ? trashMovedBook(operation, parentId) : !notes.has(id)
    }
    // Whether a trash that this window started, and that has no result yet, moves the note `note`.
    function trashingNoteFromWindow(note) {
        return Object.values(trashRequests).some(operation => !operation.restore && !!operation.origin
                                                 && trashMovedNote(operation, note.id, note.parent_id))
    }
    // Resume no longer offers a trashed note, in this session or after a restart.
    function forgetTrashedResume(operation) {
        const origin = operation.origin
        const parentOf = id => origin && id === origin.lastReadId ? origin.lastReadBookId : notes.get(id)?.parent_id ?? ""
        if (operation.prefsKey === resumeKey && trashMovedNote(operation, lastReadId, parentOf(lastReadId)))
            lastReadId = ""
        const stored = operation.prefsKey ? String(resumePrefs.value(operation.prefsKey, "")) : ""
        if (trashMovedNote(operation, stored, parentOf(stored)))
            resumePrefs.setValue(operation.prefsKey, "")
    }
    // The search results lose the trashed notes and notebooks at once, and the search runs again.
    function dropTrashedSearchResults(operation) {
        const kept = entry => entry.kind === "note" ? !trashMovedNote(operation, entry.id, entry.notebookId)
                                                    : !trashMovedBook(operation, entry.id)
        const notesKept = searchResults.notes.filter(kept)
        const removed = searchResults.notes.length - notesKept.length
        const notebooksKept = searchResults.notebooks.filter(kept)
        if (removed || notebooksKept.length !== searchResults.notebooks.length) {
            searchNoteTotal = Math.max(notesKept.length, searchNoteTotal - removed)
            searchNotebooks = searchNotebooks.filter(kept)
            searchResults = {notes: notesKept, notebooks: notebooksKept}
        }
        if (typedQuery)
            searchRefresh.restart()
    }
    // Moves away from a trashed note or notebook. A trashed notebook, or one of its ancestors,
    // shows the nearest live ancestor or the shelf. A trashed note opens the next note of its
    // notebook, else the previous one, else the notebook's overview.
    function leaveTrashedView(operation, origin) {
        if (editing)
            return
        if (origin.bookId && book?.id === origin.bookId && trashMovedBook(operation, origin.bookId)) {
            const ancestor = origin.bookTrail.slice().reverse().find(id => !trashMovedBook(operation, id) && hasBook(id))
            if (ancestor)
                openBook(bookById(ancestor))
            else
                home()
            return
        }
        if (!current || current.id !== origin.noteId || !trashMovedNote(operation, current.id, current.parent_id))
            return
        const neighbour = [origin.nextNoteId, origin.previousNoteId].map(id => id ? notes.get(id) : null)
            .find(note => !!note && !trashMovedNote(operation, note.id, note.parent_id))
        if (neighbour && book && neighbour.parent_id === book.id)
            openNote(neighbour)
        else if (book)
            showBook(book)
        else
            home()
    }
    // Focuses the row at the index the person acted from in the list `focus.list`, or the last row
    // when the list is now shorter. A trash started from another control keeps its focus, and
    // focus that the trash lost goes to the view. A closing notebook dialog gives the window its
    // focus when it has closed, so the focus moves after that.
    function focusAfterTrash(focus) {
        if (trashNotebookDialog.visible) {
            const later = () => {
                trashNotebookDialog.closed.disconnect(later)
                Qt.callLater(focusAfterTrash, focus)
            }
            trashNotebookDialog.closed.connect(later)
            return
        }
        if (editing || searchActive || discard.visible || connection.visible)
            return
        let focused = false
        if (focus.list === "sidebar")
            focused = focusSidebarRowNear(focus.index)
        else if (focus.list === "shelf")
            focused = focusShelfEntry(Math.min(Math.max(focus.index, 0), shelfRows.count + contents.count - 1))
        else if (focus.list === "tree")
            focused = shown(notebookNavigation) && notebookNavigation.focusRow(focus.index)
        else
            focused = !!activeFocusItem?.parent && activeFocusItem !== contentItem
        if (!focused)
            focusTarget("view")
    }
    // Focuses the sidebar row at `index`, clamped to the rows; a heading gives the focus to the
    // next row, else the row before it.
    function focusSidebarRowNear(index) {
        const last = sidebarRows.count - 1
        if (last < 0)
            return false
        let row = Math.min(Math.max(index, 0), last)
        if (sidebarRows.isHeading(row)) {
            const after = sidebarRows.step(row, 1)
            row = after >= 0 ? after : sidebarRows.step(row, -1)
        }
        return focusSidebarRow(row)
    }
    // Undo restores exactly what the shown trash moved: the same kind and ID, with its etag.
    function undoTrash() {
        const operation = trashOperation
        if (!operation || !canTrash || pending)
            return
        trashOperation = null
        // The Undo button hides with the result, so its focus goes back to the view. Undo leaves
        // the view as it is; the restored items come back through the rows.
        if (contains(trashUndo, activeFocusItem))
            restoreFocus("reader")
        startTrash({notebook: operation.notebook, id: operation.id, title: operation.title, restore: true, etag: operation.etag, count: operation.count})
    }
    // Shows the Undo message without taking the focus, so the focus stays on the row the person
    // acted from and Delete can trash the next row. Undo is Ctrl+Z (undoTrashShortcut), and Tab
    // reaches the button.
    function showTrashNotice(notice) {
        trashNotice = notice
        trashUndo.visible = true
        if (!trashUndoHeld)
            trashUndoTimer.restart()
    }
    // The Undo message stays while the pointer is over it or it has the focus, and its timeout
    // starts again when both leave.
    readonly property bool trashUndoHeld: trashUndo.visible && (trashUndoHover.hovered || contains(trashUndo, activeFocusItem))
    onTrashUndoHeldChanged: {
        if (trashUndoHeld)
            trashUndoTimer.stop()
        else if (trashUndo.visible)
            trashUndoTimer.restart()
    }
    function showTrashProblem(reason) {
        trashProblem = reason
        trashError.visible = true
    }
    function hideTrashMessages() {
        trashUndo.visible = false
        trashError.visible = false
    }
    // Move a note (issue #19) or a notebook (issue #100) to another notebook. Faristol moves them
    // where it can trash notes (canTrash). The Move dialogs and the notebook tree call moveNote and
    // moveNotebook. Requests that have not finished, by retry key: {notebook, id, title, notebookId,
    // retryKey, retried, focus}. `notebook` says that the request moves a notebook. `notebookId` is
    // the destination, or "" for the top level. `focus` is the list row that had the focus before
    // the move (see focusedListRow).
    property var moveRequests: ({})
    // Why the note row `note` cannot move to another notebook now, or "" when it can. The note
    // rules are those of noteWriteBlock. A move never starts while a draft is open, because the
    // open note would then report a false save conflict (onApiNoteChanged).
    function noteMoveReason(note) {
        if (!note)
            return ""
        switch (noteWriteBlock(note)) {
        case "conflict":
            return qsTr("This note is a conflict copy. Resolve or delete it in Joplin.")
        case "locked":
            return qsTr("This note is encrypted or locked, so Faristol cannot move it.")
        case "shared":
            return qsTr("This note is shared, so Faristol cannot move it.")
        case "trash":
            return qsTr("This note is in the Trash.")
        case "format":
            return qsTr("Faristol moves only Markdown notes. Move this note in Joplin.")
        }
        if (editing)
            return qsTr("Save or cancel the draft before you move a note.")
        if (pending)
            return qsTr("Wait until Faristol finishes the current change.")
        return ""
    }
    // Whether notes can move into the notebook row `notebook`. Both backends refuse a notebook in
    // the Trash, an encrypted or locked one and a shared one (writableNotebook, verifyNotebook). A
    // notebook in a share takes notes where the source enforces shares (canEditShared).
    function notebookAcceptsNotes(notebook) {
        return !!notebook && !Number(notebook.deleted_time) && !Number(notebook.encryption_applied)
            && !Number(notebook.is_locked) && !Number(notebook.is_shared) && (canEditShared || !notebook.share_id)
    }
    // Whether the note `note` can move into the notebook `notebookId` now. The note's notebook comes
    // from the rows when they have it, because a menu or a drag can hold an older copy.
    function canMoveNoteTo(note, notebookId) {
        if (!canTrash || !note?.id || !notebookId || noteMoveReason(note))
            return false
        const row = noteRevision >= 0 ? notes.get(note.id) : null
        return (row?.parent_id ?? note.parent_id) !== notebookId && notebookAcceptsNotes(bookById(notebookId))
    }
    // Opens the Move dialog for `note`.
    function chooseNoteMove(note) {
        if (!canTrash || !note?.id || noteMoveReason(note))
            return
        moveNoteDialog.choose(note)
    }
    // Moves `note` into the notebook `notebookId`. Returns whether the move started. The window
    // follows an open note to its new notebook through onApiNoteChanged.
    function moveNote(note, notebookId) {
        if (!canMoveNoteTo(note, notebookId))
            return false
        hideTrashMessages()
        sendMove({notebook: false, id: note.id, title: note.title || qsTr("Untitled note"), notebookId: notebookId, retryKey: newTrashKey(),
                  retried: false, focus: focusedListRow()})
        return true
    }
    // The live parent of the notebook row `notebook`, or "" at the top level, as in notebookTree.
    function notebookParent(notebook) {
        return hasBook(notebook?.parent_id) ? notebook.parent_id : ""
    }
    // Why the notebook row `notebook` cannot move now, or "" when it can. Library::moveNotebook
    // also checks what is inside the notebook.
    function notebookMoveReason(notebook) {
        if (!notebook?.id)
            return ""
        if (!hasBook(notebook.id))
            return qsTr("The notebook is no longer in this library.")
        if (!notebookAcceptsNotes(bookById(notebook.id)))
            return qsTr("Faristol cannot move an encrypted, locked or shared notebook.")
        if (editing)
            return qsTr("Save or cancel the draft before you move a notebook.")
        if (pending)
            return qsTr("Wait until Faristol finishes the current change.")
        return ""
    }
    // Why the notebook row `notebook` cannot move into the notebook `parentId`, or into the top
    // level for "". Empty when it can. The rules are those of NotebookMove, on the live rows.
    function notebookTargetReason(notebook, parentId) {
        const source = bookById(notebook?.id), target = bookById(parentId)
        if (!source)
            return ""
        if (parentId === source.id)
            return qsTr("A notebook cannot move into itself.")
        if (parentId === notebookParent(source))
            return parentId ? qsTr("The notebook is already in this notebook.") : qsTr("The notebook is already at the top level.")
        if (parentId && !notebookAcceptsNotes(target))
            return qsTr("Faristol cannot move notebooks into a shared, encrypted or locked notebook.")
        if (lineage(target).some(part => part.id === source.id))
            return qsTr("A notebook cannot move into a notebook inside it.")
        if (canEditShared && (source.share_id ?? "") !== (target?.share_id ?? ""))
            return qsTr("Faristol cannot move notebooks between shared and unshared notebooks, or between different shares.")
        return ""
    }
    // Whether the notebook row `notebook` can move into the notebook `parentId` now. "" is the top
    // level, and undefined is no choice.
    function canMoveNotebookTo(notebook, parentId) {
        return canTrash && !!notebook?.id && typeof parentId === "string"
            && !notebookMoveReason(notebook) && !notebookTargetReason(notebook, parentId)
    }
    // Opens the Move dialog for `notebook`. `returnFocus` takes the focus when the dialog closes.
    function chooseNotebookMove(notebook, returnFocus) {
        if (!canTrash || !notebook?.id || notebookMoveReason(notebook))
            return
        moveNotebookDialog.choose(notebook, returnFocus)
    }
    // Moves `notebook`, with everything inside it, into the notebook `parentId`, or to the top level
    // for "". Returns whether the move started.
    function moveNotebook(notebook, parentId) {
        if (!canMoveNotebookTo(notebook, parentId))
            return false
        hideTrashMessages()
        sendMove({notebook: true, id: notebook.id, title: bookById(notebook.id).title || qsTr("Untitled notebook"), notebookId: parentId,
                  retryKey: newTrashKey(), retried: false, focus: focusedListRow()})
        return true
    }
    function sendMove(operation) {
        const requests = Object.assign({}, moveRequests)
        requests[operation.retryKey] = operation
        moveRequests = requests
        pending = true
        if (operation.notebook)
            library.moveNotebook(operation.id, operation.notebookId, operation.retryKey)
        else
            library.moveNote(operation.id, operation.notebookId, operation.retryKey)
    }
    function finishMove(requestId, result) {
        const operation = moveRequests[requestId]
        if (!operation)
            return
        // An unconfirmed write, or an item in an unfinished trash batch, is sent once more with the
        // same key before it counts as failed.
        if (result.unconfirmed && !operation.retried) {
            operation.retried = true
            sendMove(operation)
            return
        }
        const requests = Object.assign({}, moveRequests)
        delete requests[requestId]
        moveRequests = requests
        if (!changesRunning())
            pending = false
        const title = result.title || operation.title
        const destination = bookById(operation.notebookId)
        if (!result.ok) {
            const reason = result.reason || (operation.notebook ? qsTr("The notebook stays where it is.") : qsTr("The note stays in its notebook."))
            showTrashProblem(qsTr("Faristol could not move “%1”. %2").arg(title).arg(reason))
            return
        }
        // The Undo message also shows other results without Undo, and its Announcer speaks them.
        const text = destination ? qsTr("Moved “%1” to “%2”").arg(title).arg(label(destination))
            : operation.notebook && !operation.notebookId ? qsTr("Moved “%1” to the top level").arg(title) : qsTr("Moved “%1”").arg(title)
        // The open notebook is a copy of its row, so the breadcrumbs follow it once it is read again.
        // showBook would close the open note.
        if (operation.notebook && book?.id === operation.id && hasBook(operation.id))
            book = bookById(operation.id)
        showTrashNotice({text: text, spoken: text, undoable: false})
        Qt.callLater(focusAfterMove, operation)
    }
    // Focus after a successful move. A moved open note stays open in its new notebook, so its
    // sidebar row takes the focus there; any other row that left a list is replaced as after a
    // trash (focusAfterTrash). A moved notebook takes the focus on its row when the tree shows. A
    // closing Move dialog gives the focus back first.
    function focusAfterMove(operation) {
        const dialog = operation.notebook ? moveNotebookDialog : moveNoteDialog
        if (dialog.visible) {
            const later = () => {
                dialog.closed.disconnect(later)
                Qt.callLater(focusAfterMove, operation)
            }
            dialog.closed.connect(later)
            return
        }
        if (operation.notebook && !editing && !searchActive && !discard.visible && !connection.visible
                && shown(notebookNavigation) && notebookNavigation.revealNotebook(operation.id))
            return
        if (operation.focus.list === "sidebar" && current?.id === operation.id && !editing && !searchActive
                && focusSidebarRow(sidebarIndex(operation.id)))
            return
        focusAfterTrash(operation.focus)
    }
    // Show in File Manager and Export as Markdown… (issue #45). They change nothing, so they show
    // in every library, read-only ones included. They hide while a draft is open, so an export
    // holds the saved note. The note menu and the toolbar menu share these functions.
    // Why the note row `note` has no file to show, or "" when it has one. The library that shows
    // the note answers: for a Scratchpad note, the Scratchpad library.
    function noteFileReason(note) {
        if (!note?.id || win.viewLibrary.noteHasFile(note.id))
            return ""
        return serviceLibrary ? qsTr("Joplin keeps the notes of its Web Clipper service in its database, not in files.")
            : qsTr("This note has no file on this computer.")
    }
    // Copies the ID of `item`, a note or a notebook, for the automation API and its agents (issue
    // #93). The ID goes on the clipboard bare, without a link or a prefix. The status message says
    // which item it was, and its Announcer speaks it.
    function copyItemId(item, isNotebook) {
        if (!item?.id)
            return
        const title = isNotebook ? label(item) : item.title || qsTr("Untitled note")
        if (!Clipboard.copyText(item.id)) {
            showTrashProblem(qsTr("Faristol could not copy the ID of “%1”.").arg(title))
            return
        }
        const text = isNotebook ? qsTr("Copied the notebook ID of “%1”").arg(title)
            : qsTr("Copied the note ID of “%1”").arg(title)
        showTrashNotice({text: text, spoken: text, undoable: false})
    }
    // The menus do not learn that a note file went away, so the file is checked again here and a
    // missing one is reported.
    function showNoteInFileManager(note) {
        if (!note?.id)
            return
        const title = note.title || qsTr("Untitled note")
        const reason = noteFileReason(note)
        if (reason)
            showTrashProblem(qsTr("Faristol could not show “%1” in a file manager. %2").arg(title).arg(reason))
        else if (!win.viewLibrary.showInFileManager(note.id))
            showTrashProblem(qsTr("Faristol could not show “%1” in a file manager.").arg(title))
    }
    // Why the note row `note` cannot be exported as Markdown, or "" when it can. A row has no body;
    // the note that it loads may still have none (finishExportLoad).
    function noteExportReason(note) {
        if (!note)
            return ""
        if (note.read_only_reason === "encrypted" || Number(note.encryption_applied) || Number(note.is_locked))
            return readOnlyMessage("encrypted")
        if (Number(note.markup_language ?? 1) !== 1 || note.read_only_reason === "format" || note.read_only_reason === "html")
            return qsTr("Faristol exports only Markdown notes.")
        return ""
    }
    // The request ID of the note that Export as Markdown… loads, or 0, and that note's title.
    // onNoteReady gives this ID to finishExportLoad, never to the reader.
    property int exportRequestId: 0
    property string exportRequestTitle: ""
    // Export as Markdown… for the note row `note`. A note with its body, as the reader's note, opens
    // the save dialog now. A list row has no body, so its note loads first. A new export drops the
    // load of an earlier one, so a late load never replaces the note in an open dialog.
    function exportNote(note) {
        if (!note?.id || editing || noteExportReason(note))
            return
        exportRequestId = 0
        if (typeof note.body === "string") {
            exportMarkdownDialog.choose(note)
            return
        }
        exportRequestTitle = note.title || qsTr("Untitled note")
        // The reader's counter, so this ID is never that of an open or a reload.
        exportRequestId = ++noteOpenRequestId
        win.viewLibrary.loadNote(note.id, exportRequestId)
    }
    function finishExportLoad(note) {
        exportRequestId = 0
        const reason = noteExportReason(note) || (typeof note.body === "string" ? "" : qsTr("Faristol exports only Markdown notes."))
        if (reason)
            showExportProblem(note.title || exportRequestTitle, reason)
        else
            exportMarkdownDialog.choose(note)
    }
    function failExportLoad(reason) {
        exportRequestId = 0
        showExportProblem(exportRequestTitle, reason)
    }
    function showExportProblem(title, reason) {
        showTrashProblem(qsTr("Faristol could not export “%1”. %2").arg(title).arg(reason))
    }
    // Writes `body`, the note titled `title`, to the local file URL `file` that the save dialog
    // returned. The Undo message, without Undo, says that it worked; an alert says why it did not.
    function writeExport(body, title, file) {
        const error = win.viewLibrary.exportNoteMarkdown(body, file)
        if (error) {
            showExportProblem(title, error)
            return
        }
        const text = qsTr("Exported “%1” as Markdown").arg(title)
        showTrashNotice({text: text, spoken: text, undoable: false})
    }
    // The guards refuse the close and call close() again when they finish: the discard dialog and
    // finishClosing. Only the final pass hides the window or quits (issue #40).
    onClosing: event=>{
        // A refused close also ends a full quit (the status icon's Quit, Cmd+Q), so the next close
        // can hide the window again.
        if(pending){event.accepted=false;faristolShell?.cancelQuit();return}
        if(editing&&draftChanged){event.accepted=false;quitting=true;discard.open();return}
        // Quitting runs the import wizard's cleanup, and the window waits for the deletes up to
        // closeDeadline (JOPL-0196). A delete that has not answered by then stays pending.
        if(Object.keys(importedImages).length)cleanUpImport()
        if(Object.keys(deleteRequests).length&&!closingAfterDeletes){
            event.accepted=false
            closingAfterDeletes=true
            closeDeadline.start()
            return
        }
        // A resize that the window state timer has not stored yet is lost once the window hides or
        // Faristol quits, so store it now.
        if(windowStateTimer.running){windowStateTimer.stop();storeWindowState()}
        // In background mode the window hides, and the library and the API server keep running.
        // A full quit clears hideOnClose, so its close goes through and quits (issue #40).
        if(faristolShell?.hideOnClose){
            event.accepted=false
            hide()
            closingAfterDeletes=false;quitting=false
            return
        }
        faristolShell?.closeAccepted()
    }
    Connections {
        // Only listen here while the scratchpad is open. The viewLibrary connection
        // handles the main library otherwise, and QML converts the row payload once.
        target: win.inScratchpad ? library : null
        function onLibraryReady() {
            win.librarySearchStateBeforeScratchpad = "loading"
        }
        function onSearchLoadFinished(complete) {
            win.librarySearchStateBeforeScratchpad = complete ? "complete" : "failed"
        }
    }
    Connections {
        target: library
        // The sign-in dialog shows why and retries when the server wants the password, while no
        // library shows, and while the dialog is open. An open library shows the reason instead.
        function onServerConnectionFailed(status, reason, passwordRequired) {
            win.pending = false
            serverSignIn.reauthenticating = false
            if (passwordRequired || win.firstRun || serverSignIn.visible) {
                win.problem = ""
                serverSignIn.ask(reason)
            } else {
                win.problem = reason
            }
        }
        // After a new sign-in to the open account, the library, the open note and a draft stay.
        function onServerSignedIn() {
            if (serverSignIn.reauthenticating) {
                serverSignIn.reauthenticating = false
                win.problem = ""
            } else if (!win.serverAttempt) {
                return
            }
            win.storeServerAccount()
            serverSignIn.close()
        }
        function onSyncFinished(reason) {
            win.finishSync(reason)
        }
        // The library closed, changed or was listed. No syncFinished follows for a sync that ran.
        function onCanSyncChanged() {
            win.syncRequested = false
        }
        function onServerSignOutFailed(reason) {
            win.problem = reason
        }
        function onResourceDeleted(id, deleted) {
            win.finishDelete(id, deleted)
        }
        function onTrashRevisionRead(requestId, revision) {
            win.recordTrashRevision(requestId, revision)
        }
        function onTrashFinished(requestId, result) {
            win.finishTrash(requestId, result)
        }
        function onTrashInspected(requestId, result) {
            trashNotebookDialog.finishInspection(requestId, result)
        }
        function onNoteMoveFinished(requestId, result) {
            win.finishMove(requestId, result)
        }
        function onNotebookMoveFinished(requestId, result) {
            win.finishMove(requestId, result)
        }
        function onNotebookRenameFinished(requestId, result) {
            notebookRename.finish(requestId, result)
        }
    }
    Connections {
        target: win.viewLibrary
        function onLibraryReady(){
            const connected = win.viewLibrary.sourceKind === LibrarySource.Service
            win.closeSearch()
            win.searchNotebookRequests=new Map()
            win.searchState="loading"
            win.openingNote=null
            win.librarySource=win.viewLibrary.sourceKind;win.problem=""
            if(connected){
                win.connectedPort=library.servicePort()
                if(win.validPort(win.connectedPort))connectionPrefs.setValue("port",win.connectedPort)
            }
            // Every source uses the chosen sort orders (JOPL-0135) through the row views.
            win.restoreLastRead()
            // Deletes that failed earlier get one retry when their library loads (JOPL-0196).
            if(win.resumeKey)win.deleteStoredResources(win.pendingDeletes(win.resumeKey).filter(entry => !(entry.id in win.deleteRequests)), true)
            if(win.editing) {
                win.book=win.bookById(win.book.id)
            } else {
                win.book=null;win.current=null
            }
            win.pendingSaveId = 0
            win.pending=false
            // A trash or restore that this library left unfinished continues with its stored key
            // (issue #18). A library that arrives in parts is ready more than once.
            win.libraryReadyForTrash()
            if(connected)connection.close()
            // Rows also show from the offline cache, so only onServerSignedIn stores the account.
            if(win.viewLibrary.sourceKind === LibrarySource.Server && win.serverAttempt)serverSignIn.close()
        }
        // A library that arrives in parts may list the last read note only after it shows
        // (JOPL-0211, JOPL-0213).
        function onLoadingChanged() {
            if (!win.viewLibrary.loading && !win.lastReadId && win.librarySource === win.viewLibrary.sourceKind && win.librarySource !== LibrarySource.None)
                win.restoreLastRead()
        }
        function onSearchNotesReconciled(updated) {
            win.reconcileSearchNotes(updated)
        }
        function onSearchLoadFinished(complete){win.searchState=complete ? "complete" : "failed"}
        function onNotePreviewReady(requestId, note) {
            if (!win.searchActive || requestId !== win.searchPreviewRequest || note.id !== win.searchSelection?.id)
                return
            win.showSearchPreviewNote(note)
        }
        function onNotePreviewFailed(requestId, reason) {
            if (!win.searchActive || requestId !== win.searchPreviewRequest)
                return
            win.searchPreviewLoading = false
            win.searchPreviewError = reason
        }
        function onNoteReady(requestId, note) {
            // A note that Export as Markdown… loaded goes to the save dialog, not to the reader.
            if (requestId === win.exportRequestId && win.exportRequestId) {
                win.finishExportLoad(note)
                return
            }
            if (requestId === win.reloadRequestId && win.reloadRequestId) {
                win.finishReload(note)
                return
            }
            if (requestId === win.outsideRequestId && win.outsideRequestId) {
                win.finishOutsideRead(note)
                return
            }
            if (!win.isOpeningNote(requestId))
                return
            if (win.hasBook(note.parent_id)) {
                win.finishNoteOpen(note, "")
            } else {
                win.openingNote = Object.assign({}, win.openingNote, {details: note})
                win.viewLibrary.loadNotebook(note.parent_id, requestId)
            }
        }
        function onNotebookResolved(requestId, notebook, reason) {
            if (win.searchNotebookRequests.has(requestId)) {
                const requests = new Map(win.searchNotebookRequests)
                requests.delete(requestId)
                win.searchNotebookRequests = requests
                // An unresolved notebook leaves the row in place; opening the note looks it up again.
                if (!reason) {
                    win.addNotebook(notebook)
                    // The service's results get the notebook's path when they run again.
                    if (win.viewLibrary.searchIndex.remote && win.typedQuery)
                        searchRefresh.restart()
                }
                return
            }
            if (!win.isOpeningNote(requestId))
                return
            if (!reason)
                win.addNotebook(notebook)
            win.finishNoteOpen(win.openingNote.details, reason)
        }
        function onNoteOpenFailed(requestId, reason) {
            if (requestId === win.exportRequestId && win.exportRequestId) {
                win.failExportLoad(reason)
                return
            }
            if (requestId === win.reloadRequestId && win.reloadRequestId) {
                // Keep the conflict, so Reload stays offered.
                win.reloadRequestId = 0
                win.pending = false
                win.problem = reason
                return
            }
            // The ID stays in outsideIds, so the note is read again after the next sync.
            if (requestId === win.outsideRequestId) {
                win.outsideRequestId = 0
                if (!win.editing)
                    win.syncProblem = win.problem = reason
                return
            }
            if (!win.isOpeningNote(requestId))
                return
            const request = win.openingNote
            win.showNote(request.summary)
            win.problem = reason
            win.openingNote = Object.assign({}, request, {failed: true})
            win.pending = false
            retryOpen.forceActiveFocus(Qt.TabFocusReason)
        }
        function onDesktopSaveFinished(requestId, note, reason, conflict) {
            if (!requestId || requestId !== win.pendingSaveId)
                return
            win.pendingSaveId = 0
            win.pending = false
            if (win.importing) {
                if (reason)
                    win.failImport(reason)
                else
                    win.finishImport(note)
            } else if (reason) {
                if (conflict)
                    win.saveConflicted = win.editing && !win.creating
                win.problem = reason
            } else {
                win.applySave(note)
            }
        }
        function onApiNoteChanged(note) {
            if (win.searchActive && win.searchSelection?.kind === "note" && win.searchSelection.id === note.id) {
                ++win.searchPreviewRequest
                win.showSearchPreviewNote(note)
            }
            if (win.current?.id !== note.id)
                return
            // A trash that this window started moves away from the note after its result
            // (afterTrash), so the window does not show the trashed row meanwhile.
            if (note.deleted_time && win.trashingNoteFromWindow(note))
                return
            win.takeNoteVersion(note)
            // A read that runs could answer with the version before this one.
            win.outsideRequestId = 0
            Qt.callLater(win.followOutsideChanges)
        }
        function onItemsChangedElsewhere(changed, removed) {
            win.noteOutsideChanges(changed, removed)
        }
        function onResourceCreated(requestId, resource) {
            if (!win.finishImportImage(requestId, resource))
                win.finishAttach(requestId, resource, "")
        }
        function onResourceCreateFailed(requestId, reason) {
            if (!win.finishImportImage(requestId, null))
                win.finishAttach(requestId, null, reason)
        }
        function onNotebookCreateFinished(id, reason, unconfirmed) {
            notebookCreate.finish(id, reason, unconfirmed)
        }
        function onFailed(reason){
            if (win.pendingSaveId)
                return
            if(win.importing){win.failImport(reason);return}
            win.pending=false
            if(connection.visible)connection.problem=reason
            else if(serverSignIn.visible){serverSignIn.problem=reason;serverSignIn.reauthenticating=false}
            else win.problem=reason
        }
    }
    Shortcut {id:searchShortcut;objectName:"searchShortcut";sequence:"Ctrl+K";enabled:!win.firstRun&&!win.editing&&!win.pending&&!connection.visible&&!serverSignIn.visible&&!deleteScratch.visible&&!trashNotebookDialog.visible&&!moveNoteDialog.visible&&!moveNotebookDialog.visible;onActivated:win.startSearch()}
    Shortcut {id:parentShortcut;objectName:"parentShortcut";sequence:"Alt+Up";enabled:!!win.book&&!win.editing&&!win.pending&&!win.searchActive&&!deleteScratch.visible&&!trashNotebookDialog.visible&&!moveNoteDialog.visible&&!moveNotebookDialog.visible;onActivated:win.up()}
    Shortcut {id:saveShortcut;objectName:"saveShortcut";sequence:StandardKey.Save;enabled:win.editing;onActivated:win.save()}
    Shortcut {id:newShortcut;objectName:"newShortcut";sequence:StandardKey.New;enabled:!!win.book&&!win.editing&&!win.searchActive&&!deleteScratch.visible&&!trashNotebookDialog.visible&&!moveNoteDialog.visible&&!moveNotebookDialog.visible;onActivated:win.edit(true)}
    // KDE's standard Configure shortcut (KStandardShortcut::Preferences). Not every platform theme maps StandardKey.Preferences.
    Shortcut {id:configureShortcut;objectName:"configureShortcut";sequence:"Ctrl+Shift+,";enabled:!win.editing&&!win.pending&&!connection.visible&&!serverSignIn.visible&&!discard.visible&&!deleteScratch.visible&&!trashNotebookDialog.visible&&!moveNoteDialog.visible&&!moveNotebookDialog.visible;onActivated:configure.open()}
    // Ctrl+R and F5 on every platform. nativeText names the first one.
    Shortcut {
        id:syncShortcut
        objectName:"syncShortcut"
        sequences:["Ctrl+R", "F5"]
        enabled:win.syncShown && win.syncReady
            && !discard.visible && !deleteScratch.visible && !trashNotebookDialog.visible && !moveNoteDialog.visible && !moveNotebookDialog.visible && !connection.visible
            && !importer.visible && !configure.visible && !notebookCreate.visible && !notebookRename.visible && !coverPicker.visible
            && !apiSettings.visible && !aboutDialog.visible && !mcpConsent.visible
        onActivated:win.startSync()
    }
    Shortcut {id:importShortcut;objectName:"importShortcut";sequence:"Ctrl+I";enabled:win.canImport&&!connection.visible&&!importer.visible;onActivated:win.startImport()}
    // F9 shows and hides the sidebar, as for the panels in Dolphin (JOPL-0202).
    Shortcut {id:sidebarShortcut;objectName:"sidebarShortcut";sequence:"F9";enabled:win.noteView&&!win.searchActive&&!discard.visible&&!connection.visible&&!importer.visible&&!configure.visible&&!deleteScratch.visible&&!trashNotebookDialog.visible&&!moveNoteDialog.visible&&!moveNotebookDialog.visible;onActivated:win.toggleSidebar()}
    Shortcut {id:editShortcut;objectName:"editShortcut";sequence:"F2";enabled:win.canEdit&&!win.editing&&!win.pending&&!win.searchActive&&!deleteScratch.visible&&!trashNotebookDialog.visible&&!moveNoteDialog.visible&&!moveNotebookDialog.visible;onActivated:win.edit(false)}
    // Ctrl+F finds in the note text from anywhere in the draft; the editor handles it while it has the focus (JOPL-0048).
    // Ctrl+Z undoes the last trash while its Undo message shows, as in Dolphin. It is off while a
    // draft is open, so the editor keeps its own Undo, and while a dialog or menu is open. A text
    // field takes Ctrl+Z before a window shortcut.
    Shortcut {
        id:undoTrashShortcut
        objectName:"undoTrashShortcut"
        sequences:[StandardKey.Undo]
        enabled:trashUndo.visible && trashUndoAction.visible && trashUndoAction.enabled && !win.editing
            && !discard.visible && !deleteScratch.visible && !trashNotebookDialog.visible && !moveNoteDialog.visible && !moveNotebookDialog.visible && !connection.visible
            && !importer.visible && !configure.visible && !notebookCreate.visible && !notebookRename.visible && !coverMenu.visible && !coverPicker.visible
            && !noteMenu.visible && !toolbarMenu.visible
            && !apiSettings.visible && !aboutDialog.visible && !mcpConsent.visible
        onActivated:trashUndoAction.trigger()
    }
    // Find in Note while reading (Ctrl+F), and the next and previous match while its bar is open.
    Shortcut {
        id:readerFindShortcut
        objectName:"readerFindShortcut"
        sequences:[StandardKey.Find]
        enabled:!win.editing && !win.searchActive && !win.onShelf && !!win.current && !win.pending
            && !discard.visible && !connection.visible && !importer.visible && !configure.visible
        onActivated:readerFind.open(win.searchOpened ? win.query : "")
    }
    Shortcut {
        id:readerFindNextShortcut
        sequences:[StandardKey.FindNext]
        enabled:readerFind.visible
        onActivated:readerMatches.next()
    }
    Shortcut {
        id:readerFindPreviousShortcut
        sequences:[StandardKey.FindPrevious]
        enabled:readerFind.visible
        onActivated:readerMatches.previous()
    }
    Shortcut {id:findInDraftShortcut;objectName:"findInDraftShortcut";sequences:[StandardKey.Find];enabled:win.editing&&!win.pending&&!bodyInput.activeFocus&&!discard.visible&&!connection.visible&&!formatBar.popupOpen;onActivated:bodyInput.openFind()}
    Shortcut {
        sequence:"Escape"
        enabled:!discard.visible&&!deleteScratch.visible&&!trashNotebookDialog.visible&&!moveNoteDialog.visible&&!moveNotebookDialog.visible&&!connection.visible&&!importer.visible&&!win.pending&&!formatBar.popupOpen
        onActivated: {
            if (win.sidebarOverlayOpen)
                win.closeSidebarOverlay()
            else if (win.editing && bodyInput.findOpen)
                bodyInput.closeFind()
            else if (win.editing)
                win.cancelEdit()
            else if (readerFind.visible)
                readerFind.close()
            else if (win.searchActive)
                win.closeSearch()
            else
                win.home()
        }
    }
    component Rule: K.Separator {Layout.fillWidth:true}
    // A read-only value in the MCP consent prompt. It takes keyboard focus, so keyboard and screen
    // reader users can read it; `label` names the value for assistive technology.
    component ConsentDetail: C.Label {
        id:consentDetail
        property string label
        Layout.fillWidth:true
        textFormat:Text.PlainText
        wrapMode:Text.WrapAtWordBoundaryOrAnywhere
        activeFocusOnTab:true
        Accessible.role:Accessible.StaticText
        Accessible.name:text
        Accessible.description:label
        Accessible.focusable:true
        Rectangle {
            anchors.fill:parent
            anchors.margins:-K.Units.smallSpacing
            visible:consentDetail.activeFocus
            color:"transparent"
            radius:K.Units.cornerRadius
            border.width:1
            border.color:K.Theme.focusColor
        }
    }
    component Txt: C.Label {
        color:enabled ? K.Theme.textColor : K.Theme.disabledTextColor
        textFormat:Text.PlainText
    }
    // Secondary text, such as paths, that scales with the window font. QML gives the size of a
    // pixel-sized font in points as well, so this also works for a pixel-sized window font (issue #71).
    // Information, not a disabled control, so the color reaches the small-text contrast.
    component Caption: Txt {
        font.pointSize:win.font.pointSize*.85
        color:ReadableColor.secondary(K.Theme.textColor, K.Theme.backgroundColor)
    }
    component ReadOnlyText: TextEdit {
        id:readOnlyText
        // Marks search matches behind the shown text: a function from that text to {start, length} ranges, or null.
        property var highlighter:null
        // The marked areas, one per match and line. The arguments make the binding follow text changes and line wrapping.
        readonly property var matchAreas:highlighter && length ? markAreas(textRevision, width, contentHeight) : []
        property int textRevision:0
        // The fence language that colours a code block, such as "css". Empty text gets no highlighter.
        property string syntaxLanguage:""
        readOnly:true;selectByMouse:true;wrapMode:TextEdit.Wrap
        onTextChanged:++textRevision
        color:K.Theme.textColor
        selectionColor:K.Theme.highlightColor
        selectedTextColor:K.Theme.highlightedTextColor

        function markAreas() {
            const areas = []
            for (const range of highlighter(getText(0, length))) {
                let area = null
                for (let position = range.start; position < range.start + range.length; ++position) {
                    const box = positionToRectangle(position)
                    const next = positionToRectangle(position + 1)
                    const right = next.y === box.y && next.x > box.x ? next.x : box.x + box.height / 2
                    if (area && area.y === box.y) {
                        area.width = right - area.x
                    } else {
                        area = {x: box.x, y: box.y, width: right - box.x, height: box.height}
                        areas.push(area)
                    }
                }
            }
            return areas
        }

        Loader {
            active:readOnlyText.syntaxLanguage !== ""
            sourceComponent:CodeBlockHighlighter {
                objectName:"codeHighlighter"
                document:readOnlyText.textDocument
                language:readOnlyText.syntaxLanguage
            }
        }
        Repeater {
            model:readOnlyText.matchAreas
            Rectangle {
                required property var modelData
                // The match that a MatchNavigator shows, drawn stronger than the others.
                property bool current:false
                objectName:"searchMatch"
                // Behind the text, so the marked characters keep their color and stay selectable.
                z:-1
                x:modelData.x;y:modelData.y;width:modelData.width;height:modelData.height
                radius:K.Units.cornerRadius / 2
                color:Qt.alpha(K.Theme.highlightColor, current ? win.currentMatchAlpha : win.matchAlpha)
                border.width:current ? Math.max(1, K.Units.smallSpacing/2) : 0
                border.color:K.Theme.highlightColor
            }
        }
    }
    // Steps through the marked matches of a NoteSections, in reading order, and scrolls each one
    // into view (the search preview and Find in Note). The sections mark matches with their
    // highlighter. A long body lays out only the parts near the view, so for one the count comes
    // from the Markdown of each part, and a step first scrolls to the part that holds the match.
    // Marks in `leading` items, such as a marked title above the body, come first in the count.
    component MatchNavigator: QtObject {
        id:navigator
        property NoteSections sections:null
        // Items above the sections whose marks count as matches, in reading order.
        property list<Item> leading
        property Flickable view:null
        // Content above the matches that a step keeps in view when it can, such as a title.
        property real topMargin:0
        property int count:0
        // The index of the shown match, or -1.
        property int current:-1
        property var marked:null
        property int pending:-1
        property int retries:0
        readonly property string status:!count ? qsTr("No matches")
            : current >= 0 ? qsTr("%1 of %2").arg(current + 1).arg(count)
            : count === 1 ? qsTr("1 match") : qsTr("%1 matches").arg(count)
        readonly property Timer retry:Timer {
            interval:50
            onTriggered:navigator.show(navigator.pending)
        }

        // The match marks under root, for the sections that are laid out.
        function marksIn(root) {
            const found = []
            const walk = item => {
                if (!item || !item.visible)
                    return
                if (item.objectName === "searchMatch")
                    found.push(item)
                for (const child of item.children)
                    walk(child)
            }
            walk(root)
            const target = view.contentItem
            return found.map(mark => ({mark: mark, at: mark.mapToItem(target, 0, 0)}))
                .sort((a, b) => a.at.y - b.at.y || a.at.x - b.at.x)
        }
        // The laid-out item of part `index`, or null. Parts are children of the column of parts.
        function partItem(index) {
            for (const column of sections.children) {
                for (const item of column.children) {
                    if (item.objectName === "noteSectionPart" && item.partIndex === index)
                        return item
                }
            }
            return null
        }
        function leadingMarks() {
            const found = []
            for (let i = 0; i < leading.length; ++i)
                found.push(...marksIn(leading[i]))
            return found
        }
        function partCounts() {
            const highlighter = sections.highlighter
            return sections.partSources.map(text => highlighter ? highlighter(text).length : 0)
        }
        function refresh() {
            if (!sections || !view || !sections.highlighter) {
                reset()
                return
            }
            count = leadingMarks().length
                + (sections.inParts ? partCounts().reduce((total, n) => total + n, 0) : marksIn(sections).length)
            if (current >= count)
                current = -1
        }
        function reset() {
            setMarked(null)
            count = 0
            current = -1
            pending = -1
            retry.stop()
        }
        function setMarked(mark) {
            if (marked && marked !== mark)
                marked.current = false
            marked = mark
            if (mark)
                mark.current = true
        }
        function reveal(entry) {
            setMarked(entry.mark)
            const top = Math.max(0, view.contentHeight - view.height)
            const above = Math.min(topMargin, view.height / 3)
            if (entry.at.y < view.contentY + above || entry.at.y + entry.mark.height > view.contentY + view.height)
                view.contentY = Math.max(0, Math.min(entry.at.y - above, top))
        }
        // Shows match `index`, counted over the whole body. Returns false when there is none.
        function show(index) {
            refresh()
            if (index < 0 || index >= count)
                return false
            current = index
            const lead = leadingMarks()
            if (index < lead.length) {
                pending = -1
                reveal(lead[index])
                return true
            }
            const body = index - lead.length
            if (!sections.inParts) {
                const entries = marksIn(sections)
                reveal(entries[Math.min(body, entries.length - 1)])
                return true
            }
            let part = 0
            let local = body
            const counts = partCounts()
            while (part < counts.length - 1 && local >= counts[part]) {
                local -= counts[part]
                ++part
            }
            const shown = partItem(part)
            const entries = shown?.laidOut ? marksIn(shown) : []
            if (entries.length) {
                pending = -1
                reveal(entries[Math.min(local, entries.length - 1)])
                return true
            }
            // Scroll to the part, then wait for it to lay out its sections.
            sections.revealPart(part)
            pending = index
            if (++retries <= 40)
                retry.restart()
            return true
        }
        function next() {
            retries = 0
            return show(count ? (current + 1) % count : -1)
        }
        function previous() {
            retries = 0
            return show(count ? (current - 1 + count) % count : -1)
        }
        function first() {
            retries = 0
            return show(0)
        }
    }
    // The label of a note row in the sidebar or on the shelf: the title, the updated date after it
    // (see noteRowDate) and an icon for a note that Faristol cannot edit (see noteRowStatus). The
    // date shares the title's line, so every row keeps one height: the lists make rows near their
    // view only and place the others by that height (JOPL-0210).
    component NoteRowLabel: RowLayout {
        id:noteLabel
        property var note:null
        property string text
        property string iconName
        property real iconSize:K.Units.iconSizes.sizeForLabels
        property bool iconSelected:false
        property font font
        property color textColor:K.Theme.textColor
        property color secondaryColor:textColor
        readonly property alias truncated:noteTitle.truncated
        readonly property var status:win.noteRowStatus(note)
        readonly property string date:win.noteRowDate(note)
        readonly property string shortDate:win.noteRowShortDate(note)
        // The title has priority: the date shows only in the space that the whole title leaves,
        // in its short form ("28 May 2024") when the long one does not fit.
        readonly property real titleSpace:width - (noteIcon.visible ? noteIcon.Layout.preferredWidth + spacing : 0)
            - (statusIcon.visible ? statusIcon.Layout.preferredWidth + spacing : 0)
        readonly property real dateSpace:titleSpace - noteTitle.implicitWidth - spacing
        readonly property string shownDate:!date ? ""
            : Math.ceil(dateMetrics.advanceWidth(date)) <= dateSpace ? date
            : Math.ceil(dateMetrics.advanceWidth(shortDate)) <= dateSpace ? shortDate : ""
        // The date that the row does not show, for its tooltip and accessible description.
        readonly property string hiddenDate:date && !shownDate ? date : ""
        FontMetrics {id:dateMetrics;font:win.smallFont}
        K.Icon {
            id:noteIcon
            Layout.preferredWidth:noteLabel.iconSize
            Layout.preferredHeight:noteLabel.iconSize
            visible:!!noteLabel.iconName
            selected:noteLabel.iconSelected
            source:noteLabel.iconName
        }
        Text {
            id:noteTitle
            objectName:"noteRowTitle"
            Layout.fillWidth:true
            // A row with a date keeps the date's line height when the date gives way, so rows
            // keep one height where the small font is taller than the title's, as on macOS.
            Layout.minimumHeight:noteLabel.date ? dateText.implicitHeight : 0
            font:noteLabel.font
            text:noteLabel.text
            textFormat:Text.PlainText
            horizontalAlignment:Text.AlignLeft
            elide:Text.ElideRight
            color:noteLabel.textColor
        }
        // The date gives way to the title in a narrow row.
        Text {
            id:dateText
            objectName:"noteRowDate"
            visible:!!text
            font:win.smallFont
            text:noteLabel.shownDate
            textFormat:Text.PlainText
            elide:Text.ElideRight
            color:noteLabel.secondaryColor
        }
        K.Icon {
            id:statusIcon
            objectName:"noteRowStatus"
            Layout.preferredWidth:noteLabel.iconSize
            Layout.preferredHeight:noteLabel.iconSize
            visible:!!noteLabel.status
            selected:noteLabel.iconSelected
            source:noteLabel.status ? win.themedIcon(noteLabel.status.icon) : ""
            HoverHandler {id:statusHover}
            C.ToolTip.visible:statusHover.hovered && !!noteLabel.status
            C.ToolTip.text:noteLabel.status?.text ?? ""
        }
    }
    // A selectable title that can mark search matches, styled as BigTitle.
    component MarkedTitle: ReadOnlyText {
        font.family:"serif";font.pixelSize:Math.round(win.textHeight*3.4);font.weight:Font.Normal
        Accessible.role:Accessible.Heading;Accessible.name:text
    }
    component NoteText: ReadOnlyText {
        id:noteText
        property string sourceText
        // The note style shared with the editor (JOPL-0165).
        required property MarkdownStyle noteStyle
        readonly property color linkColor:noteStyle.linkColor
        // The reader lets keyboard users reach its links. Search-preview links stay inert.
        property bool keyboardLinks:false
        // Link ranges in document order: {start, end, href}.
        property var links:[]
        signal linkFocused(rect area)

        // TextEdit enables its native link cursor when something listens to linkHovered.
        Connections {
            target:noteText.keyboardLinks ? noteText : null
            function onLinkHovered() {}
        }

        // Read the link ranges from the text's formats in one pass, not by hit-testing each character,
        // which stalled long notes (JOPL-0212). A link that wraps stays whole (JOPL-0146).
        function findLinks() {
            links = keyboardLinks && textFormat !== TextEdit.PlainText ? markdownText.links() : []
        }

        // The area of a link, from its first to its last line. Reading the width makes
        // bindings that call this follow line wrapping.
        function linkArea(range) {
            const right = width
            const first = positionToRectangle(range.start)
            const last = positionToRectangle(range.end - 1)
            const end = positionToRectangle(range.end)
            if (first.y === last.y)
                return Qt.rect(first.x, first.y, Math.min(right, end.y === last.y ? end.x : last.x + last.width) - first.x, first.height)
            return Qt.rect(0, first.y, right, last.y + last.height - first.y)
        }

        // One focus stop per link, in document order, so Tab and Shift+Tab move between them.
        Repeater {
            model:noteText.links
            Item {
                id:link
                required property var modelData
                objectName:"readerLink"
                readonly property string href:modelData.href
                readonly property rect area:noteText.linkArea(modelData)
                readonly property real margin:K.Units.smallSpacing / 2
                x:area.x - margin;y:area.y - margin
                width:area.width + 2 * margin;height:area.height + 2 * margin
                activeFocusOnTab:true
                Accessible.role:Accessible.Link
                Accessible.name:MarkdownSections.linkedTag(href) ? qsTr("Search for tag %1").arg(noteText.getText(modelData.start, modelData.end))
                                                                  : noteText.getText(modelData.start, modelData.end)
                Accessible.onPressAction:noteText.linkActivated(href)
                onActiveFocusChanged:if (activeFocus) noteText.linkFocused(Qt.rect(x, y, width, height))
                // Return follows the link through the same handler as a mouse click.
                Keys.onReturnPressed:noteText.linkActivated(href)
                Keys.onEnterPressed:noteText.linkActivated(href)
                Rectangle {
                    objectName:"linkFocus"
                    anchors.fill:parent
                    visible:link.activeFocus
                    color:"transparent"
                    radius:K.Units.cornerRadius
                    border.width:Math.max(1, link.margin)
                    border.color:K.Theme.focusColor
                }
            }
        }

        // Markdown loads with the editor's import features, so underscores are emphasis (JOPL-0159).
        MarkdownText {
            id:markdownText
            textDocument:noteText.textDocument
            style:noteText.noteStyle
        }
        // Table outlines, header fills, stripes and row rules, as in the editor.
        NoteTableFrames {
            area:noteText
            noteStyle:noteText.noteStyle
        }

        // Resource images inside prose and in HTML notes load through the library's session cache,
        // like NoteImage (JOPL-0160, JOPL-0161). The text draws again when one of them settles.
        readonly property string imageKind:textFormat === TextEdit.RichText ? "html" : textFormat === TextEdit.MarkdownText ? "markdown" : ""
        readonly property var imageIds:imageKind ? MarkdownSections.resourceImageIds(sourceText, imageKind) : []
        Connections {
            target:noteText.imageIds.length ? win.viewLibrary : null
            function onResourceChanged(id) {
                if (noteText.imageIds.includes(id))
                    Qt.callLater(noteText.updateLinkColors)
            }
        }

        function render() {
            const source = imageIds.length ? MarkdownSections.resolveResourceImages(sourceText, imageKind, id => win.viewLibrary.resource(id)) : sourceText
            if (textFormat === TextEdit.RichText)
                text = "<style>a:link { color: " + linkColor + "; }</style>" + source
            else if (textFormat === TextEdit.MarkdownText)
                markdownText.load(source)
            else
                text = source
            if (imageIds.length)
                fitImages()
        }

        // Images are never wider than the text.
        function fitImages() {
            markdownText.fitImages(width)
        }

        function updateLinkColors() {
            if (!sourceText || textFormat === TextEdit.PlainText)
                return
            const start = selectionStart
            const end = selectionEnd
            render()
            select(start, end)
        }

        Component.onCompleted: render()
        onSourceTextChanged: render()
        onTextChanged: Qt.callLater(findLinks)
        // The note style restyles Markdown itself; HTML takes the link color in its style sheet.
        onLinkColorChanged: if (textFormat === TextEdit.RichText) Qt.callLater(updateLinkColors)
        onWidthChanged: if (imageIds.length) Qt.callLater(fitImages)
    }
    // The sections of a note body, drawn and spaced the same way in the reader and the search preview.
    // A long Markdown body lays out in parts, and only the parts near the view (JOPL-0212).
    component NoteSections: ColumnLayout {
        id:noteSections
        // A note with a body and a markup_language, or null.
        property var note:null
        // Let keyboard users reach links. Off for the search preview, whose links stay inert.
        property bool keyboardLinks:false
        // Show a Copy action on each code block.
        property bool copyable:true
        // The objectName of each prose text, so tests and callers can find it.
        property string bodyName:"noteBody"
        // Marks search matches in prose and code; see ReadOnlyText.highlighter. The reader marks none.
        property var highlighter:null
        // The Flickable that shows the sections. A long body lays out only the parts near its view,
        // and all of them without one.
        property Flickable view:null
        // The note style that the editor also uses (JOPL-0165).
        readonly property alias noteStyle:noteStyle
        signal linkActivated(string link)
        signal linkFocused(Item text, rect area)

        readonly property string body:typeof note?.body === "string" ? note.body : ""
        readonly property int markup:note?.markup_language ?? 1
        // A Markdown or HTML body of at least this many characters lays out in parts of about partSize.
        readonly property int longBody:64 * 1024
        readonly property int partSize:3 * 1024
        readonly property bool inParts:laysOutInParts(note)
        // Each binding that chooses between the whole body and its parts reads the note itself, so
        // none of them sees the new body with the old choice when the note changes.
        function laysOutInParts(shown: var): bool {
            return typeof shown?.body === "string" && shown.body.length >= longBody
        }
        // The view's top and bottom in the column of parts, and how far beyond them parts stay laid out.
        property real viewTop:0
        property real viewBottom:Number.MAX_VALUE
        readonly property real viewMargin:view ? view.height : 0
        // The part that holds the focus, such as a focused link, stays laid out; -1 for none.
        property int heldPart:-1
        // The window tells each focus change, so the part with the focus is held before the view
        // moves away from it.
        Connections {
            target:noteSections.inParts ? win : null
            function onActiveFocusItemChanged() { noteSections.holdFocusedPart() }
        }
        function holdFocusedPart() {
            let held = -1
            for (let node = win.activeFocusItem; node; node = node.parent) {
                if (node instanceof NoteSectionPart && node.owner === noteSections) {
                    held = node.partIndex
                    break
                }
            }
            heldPart = held
        }
        function updateViewport() {
            if (!view) {
                viewTop = 0
                viewBottom = Number.MAX_VALUE
            } else {
                viewTop = partColumn.mapFromItem(view.contentItem, 0, view.contentY).y
                viewBottom = viewTop + view.height
            }
            showNearParts()
        }
        // NoteChunks places the parts, and the reader has items only for the parts near the view
        // and the part that holds the focus (JOPL-0217).
        function showNearParts() {
            if (!inParts || !chunks.count) {
                chunks.showParts(0, -1, -1)
                return
            }
            const bottom = viewBottom === Number.MAX_VALUE ? chunks.contentHeight : viewBottom + viewMargin
            chunks.showParts(chunks.partAt(viewTop - viewMargin), chunks.partAt(bottom), heldPart)
        }
        Connections {
            target:noteSections.inParts ? noteSections.view : null
            function onContentYChanged() {
                noteSections.updateViewport()
                if (!noteSections.anchoring)
                    noteSections.scrollAnchor = noteSections.viewAnchor(false)
            }
            function onHeightChanged() { noteSections.updateViewport() }
        }
        // Scroll anchoring: the part at the top of the view and how far into it the view starts.
        // Parts lay out over several frames and change height, and parts that are not shown take
        // estimates again at a new width, so whenever the parts move the view moves with the anchor
        // part, and the text in view stays. A view that starts above the parts, such as at the
        // title, has no anchor.
        property var scrollAnchor:null
        property bool anchoring:false
        function keepScrollAnchor() {
            if (!scrollAnchor || !view || scrollAnchor.part >= chunks.count)
                return
            const target = view.contentItem.mapFromItem(partColumn, 0, chunks.partY(scrollAnchor.part) + scrollAnchor.offset).y
            if (Math.abs(target - view.contentY) < .5)
                return
            anchoring = true
            view.contentY = target
            anchoring = false
            updateViewport()
        }
        // Where the view is in the note: the part at its top and how far down that part, as a fraction.
        // A fraction of the whole scroll range moves when parts below the view change height, so a
        // change of the column width keeps this instead (JOPL-0202).
        // With `fraction`, the offset of a laid-out part is a fraction of its height, which suits a
        // part that lays out again at another width, and `fraction` is set; else it is in pixels.
        function viewAnchor(fraction = true) {
            if (viewTop < 0 || !chunks.count)
                return null
            const part = chunks.partAt(viewTop)
            const offset = viewTop - chunks.partY(part)
            const height = chunks.partHeight(part)
            // An estimate says nothing about where the text in the part is, so a part that is not
            // laid out yet keeps the offset in pixels.
            const proportional = fraction && chunks.partMeasured(part) && height > 0
            return {part: part, offset: proportional ? offset / height : offset, fraction: proportional}
        }
        function showAnchor(anchor) {
            if (!anchor || !view || anchor.part >= chunks.count)
                return
            const offset = anchor.fraction ? anchor.offset * chunks.partHeight(anchor.part) : anchor.offset
            view.contentY = view.contentItem.mapFromItem(partColumn, 0, chunks.partY(anchor.part) + offset).y
            updateViewport()
            scrollAnchor = viewAnchor(false)
        }
        // For MatchNavigator: the Markdown of each part of a long body, and a scroll to a part.
        readonly property var partSources:inParts ? chunks.parts : []
        function revealPart(index) {
            if (!view || index < 0 || index >= chunks.count)
                return
            view.contentY = view.contentItem.mapFromItem(partColumn, 0, chunks.partY(index)).y
            updateViewport()
        }
        onYChanged:if (inParts) updateViewport()
        onInPartsChanged:updateViewport()
        onViewChanged:updateViewport()

        visible:inParts ? chunks.count > 0 : whole.sections.length > 0
        Layout.fillWidth:true
        spacing:noteStyle.sectionSpacing
        NoteStyle {id:noteStyle;textScale:win.textScale}
        FontMetrics {id:bodyMetrics;font:win.font}
        NoteChunks {
            id:chunks
            body:noteSections.laysOutInParts(noteSections.note) ? noteSections.note.body : ""
            markup:noteSections.note?.markup_language ?? 1
            size:noteSections.partSize
            columnWidth:partColumn.width
            lineHeight:bodyMetrics.lineSpacing
            characterWidth:bodyMetrics.averageCharacterWidth
            paragraphSpacing:noteSections.noteStyle.paragraphSpacing
            spacing:noteSections.noteStyle.sectionSpacing
            onPartsChanged: {
                noteSections.heldPart = -1
                noteSections.scrollAnchor = null
                noteSections.updateViewport()
            }
            onLayoutChanged: {
                noteSections.keepScrollAnchor()
                Qt.callLater(noteSections.updateViewport)
            }
        }
        NoteSectionList {
            id:whole
            visible:!noteSections.inParts
            body:!noteSections.laysOutInParts(noteSections.note) && typeof noteSections.note?.body === "string" ? noteSections.note.body : ""
            markup:noteSections.note?.markup_language ?? 1
            noteStyle:noteSections.noteStyle
            keyboardLinks:noteSections.keyboardLinks
            copyable:noteSections.copyable
            bodyName:noteSections.bodyName
            highlighter:noteSections.highlighter
            onLinkActivated: link => noteSections.linkActivated(link)
            onLinkFocused: (text, area) => noteSections.linkFocused(text, area)
        }
        // The column of parts. Only the shown parts have items, each at the place NoteChunks gives it.
        Item {
            id:partColumn
            visible:noteSections.inParts
            Layout.fillWidth:true
            implicitHeight:noteSections.inParts ? chunks.contentHeight : 0
            Repeater {
                model:chunks.window
                NoteSectionPart {
                    owner:noteSections
                    chunks:chunks
                    width:partColumn.width
                }
            }
        }
    }
    // One part of a long note body (NoteChunks), laid out because it is near the view or holds the
    // focus. Its sections build over several frames, and it reports its height to NoteChunks when
    // they are all laid out, so the parts after it move (JOPL-0212, JOPL-0217).
    component NoteSectionPart: Item {
        id:part
        required property int partIndex
        required property string partText
        required property NoteSections owner
        required property NoteChunks chunks
        // Reading layoutChanged's count makes the place follow the parts above.
        property int layoutRevision:0
        Connections {
            target:part.chunks
            function onLayoutChanged() { ++part.layoutRevision }
        }
        objectName:"noteSectionPart"
        // All its sections are built, and NoteChunks has the height they take.
        readonly property bool laidOut:!!loader.item?.complete && layoutRevision >= 0 && chunks.partMeasured(partIndex)
            && Math.abs(chunks.partHeight(partIndex) - loader.item.implicitHeight) < .5
        y:layoutRevision >= 0 ? chunks.partY(partIndex) : 0
        height:layoutRevision >= 0 ? chunks.partHeight(partIndex) : 0
        // A part with sections reports its height once they are built and laid out.
        function reportHeight() {
            const list = loader.item
            if (list?.complete && (list.implicitHeight > 0 || !list.sections.length))
                chunks.setPartHeight(partIndex, list.implicitHeight)
        }
        Loader {
            id:loader
            width:part.width
            // Its sections build over several frames, so scrolling keeps drawing.
            asynchronous:true
            sourceComponent:NoteSectionList {
                body:part.partText
                markup:part.owner.markup
                incremental:true
                noteStyle:part.owner.noteStyle
                keyboardLinks:part.owner.keyboardLinks
                copyable:part.owner.copyable
                bodyName:part.owner.bodyName
                highlighter:part.owner.highlighter
                onImplicitHeightChanged:part.reportHeight()
                onCompleteChanged:part.reportHeight()
                onLinkActivated: link => part.owner.linkActivated(link)
                onLinkFocused: (text, area) => part.owner.linkFocused(text, area)
            }
        }
    }
    // The sections of a Markdown or HTML text: a whole note body, or a part of a long one.
    component NoteSectionList: ColumnLayout {
        id:sectionList
        property string body
        property int markup:1
        // Build the sections one at a time over several frames, as a part of a long note does
        // (JOPL-0217). `complete` is set when all of them are built.
        property bool incremental:false
        property int builtSections:0
        readonly property bool complete:!incremental || builtSections >= sections.length
        property bool keyboardLinks:false
        property bool copyable:true
        property string bodyName:"noteBody"
        property var highlighter:null
        required property NoteStyle noteStyle
        signal linkActivated(string link)
        signal linkFocused(Item text, rect area)
        // JOPL-0129: links alone on a line that may name attachments. Links to known notes stay
        // links; the library loads the others, and each loaded one becomes a card or a player.
        readonly property var linkIds:body
            ? MarkdownSections.attachmentLinkIds(body, markup).filter(id => !win.notes.has(id)) : []
        // The linkIds whose loads ended ready. Library.resource() starts a load, and a source that
        // answers at once emits resourceChanged before it returns, so the loads start here and not
        // in the sections binding, which would then depend on itself (JOPL-0186).
        property var readyLinkIds:[]
        function settleLinks() {
            const ready = linkIds.filter(id => win.viewLibrary.resource(id).state === "ready")
            if (ready.join() !== readyLinkIds.join())
                readyLinkIds = ready
        }
        onLinkIdsChanged:settleLinks()
        Component.onCompleted:settleLinks()
        readonly property var sections:{
            if (!body)
                return []
            const ready = readyLinkIds
            return MarkdownSections.displaySections(body, markup, id => ready.includes(id))
        }
        Connections {
            target:sectionList.linkIds.length ? win.viewLibrary : null
            function onResourceChanged(id) {
                if (sectionList.linkIds.includes(id))
                    Qt.callLater(sectionList.settleLinks)
            }
        }

        Layout.fillWidth:true
        spacing:noteStyle.sectionSpacing
        onSectionsChanged:builtSections = 0
        Repeater {
            model:sectionList.incremental ? [] : sectionList.sections
            NoteSection {
                noteStyle:sectionList.noteStyle
                keyboardLinks:sectionList.keyboardLinks
                copyable:sectionList.copyable
                bodyName:sectionList.bodyName
                highlighter:sectionList.highlighter
                onLinkActivated: link => sectionList.linkActivated(link)
                onLinkFocused: (text, area) => sectionList.linkFocused(text, area)
            }
        }
        // Each section incubates in its own frames, so a part with many sections does not stall
        // the window. A section takes no space until it is built.
        Repeater {
            model:sectionList.incremental ? sectionList.sections : []
            Loader {
                id:sectionLoader
                required property var modelData
                Layout.fillWidth:true
                asynchronous:true
                onLoaded:++sectionList.builtSections
                sourceComponent:NoteSection {
                    modelData:sectionLoader.modelData
                    noteStyle:sectionList.noteStyle
                    keyboardLinks:sectionList.keyboardLinks
                    copyable:sectionList.copyable
                    bodyName:sectionList.bodyName
                    highlighter:sectionList.highlighter
                    onLinkActivated: link => sectionList.linkActivated(link)
                    onLinkFocused: (text, area) => sectionList.linkFocused(text, area)
                }
            }
        }
    }
    // One section from MarkdownSections.displaySections(): prose, HTML, a fenced code block, or a
    // resource: an image or video embed, or an attachment link on its own line (JOPL-0129).
    component NoteSection: ColumnLayout {
        id:section
        // {kind, text, lang} or, for a resource, {kind, id, alt, text}
        required property var modelData
        property bool keyboardLinks:false
        property bool copyable:true
        property string bodyName:"noteBody"
        property var highlighter:null
        required property NoteStyle noteStyle
        signal linkActivated(string link)
        signal linkFocused(Item text, rect area)

        readonly property string kind:modelData.kind
        readonly property bool embed:kind==="image"||kind==="video"
        readonly property string resourceId:embed||kind==="attachment" ? modelData.id : ""
        // The section's Library.resource() entry.
        property var resource:({state: "loading"})
        readonly property string resourceKind:resource.state==="ready" ? resource.kind ?? "image" : ""
        // A ready video plays inline. An attachment link to an image shows the image, and a card
        // when Faristol cannot decode it (JOPL-0190). Any other ready file is a card.
        readonly property bool showsVideo:resourceKind==="video"
        readonly property bool linkedImage:kind==="attachment"&&resourceKind==="image"
        readonly property bool showsCard:resourceKind==="file"||(linkedImage&&!!sectionImage.item?.undecodable)
        readonly property bool showsText:kind==="markdown"||kind==="html"
        function refreshResource() {
            resource = resourceId ? win.viewLibrary.resource(resourceId) : {state: "loading"}
        }
        onResourceIdChanged:refreshResource()
        Component.onCompleted:refreshResource()
        Connections {
            target:section.resourceId ? win.viewLibrary : null
            function onResourceChanged(id) {
                if (id === section.resourceId)
                    section.refreshResource()
            }
        }

        objectName:"noteSection"
        Layout.fillWidth:true;spacing:0
        NoteText {
            id:bodyText
            objectName:section.bodyName
            noteStyle:section.noteStyle
            visible:section.showsText;Layout.fillWidth:true
            font:win.font
            textFormat:section.kind==="html" ? TextEdit.RichText : TextEdit.MarkdownText
            sourceText:section.kind==="markdown" ? MarkdownSections.linkTags(section.modelData.text)
                : section.kind==="html" ? section.modelData.text : ""
            keyboardLinks:section.keyboardLinks
            highlighter:section.kind==="code" ? null : section.highlighter
            onLinkActivated: link=>section.linkActivated(link)
            onLinkFocused: area=>section.linkFocused(bodyText, area)
        }
        // The image, code frame, player and card exist only in the sections that show them, so a
        // long note's prose sections build quickly (JOPL-0217).
        Loader {
            id:sectionImage
            Layout.fillWidth:true
            active:section.embed||section.kind==="attachment"
            visible:active&&(section.embed||section.linkedImage)&&!section.showsVideo&&!section.showsCard
            sourceComponent:NoteImage {
                resourceId:section.embed||section.linkedImage ? section.resourceId : ""
                resource:section.resource
                alt:section.modelData.alt ?? ""
                video:section.kind==="video"
                // The reader only: the search preview is a quick look, as for its links.
                openable:section.keyboardLinks
                onOpenRequested:win.openAttachment(section.resourceId)
            }
        }
        Loader {
            Layout.fillWidth:true
            active:section.showsVideo
            visible:active
            sourceComponent:NoteVideo {
                noteStyle:section.noteStyle
                resource:section.resource
                refreshingIcons:win.refreshingIcons
            }
        }
        Loader {
            Layout.fillWidth:true
            active:section.showsCard
            visible:active
            sourceComponent:NoteAttachment {
                noteStyle:section.noteStyle
                resource:section.resource
                openIcon:win.themedIcon("document-open")
                onOpenRequested:win.openAttachment(section.resourceId)
            }
        }
        Loader {
            Layout.fillWidth:true
            active:section.kind==="code"
            visible:active
            sourceComponent:NoteCodeFrame {
                noteStyle:section.noteStyle
                language:section.modelData.lang ?? ""
                copyable:section.copyable
                copyIcon:win.themedIcon("edit-copy")
                onCopyRequested: {
                    codeText.copyAll()
                    win.confirm(qsTr("Copied"))
                }
                ReadOnlyText {
                    id:codeText;Layout.fillWidth:true
                    textFormat:TextEdit.PlainText;font:section.noteStyle.fixedFont;text:section.modelData.text
                    highlighter:section.highlighter
                    syntaxLanguage:section.modelData.lang ?? ""
                    function copyAll(){selectAll();copy();deselect()}
                }
            }
        }
    }
    // An image from a Joplin resource link, loaded through the library by its NoteSection. It is
    // never wider than the reading column. A missing or unreadable resource shows a placeholder
    // with its name. A video embed shows the same loading text and placeholder until it plays.
    component NoteImage: ColumnLayout {
        id:noteImage
        property string resourceId
        property string alt
        // The <video> element of an HTML note, so the texts name a video.
        property bool video:false
        // See Library.resource().
        property var resource:({state: "loading"})
        // The reader opens a shown picture in the default application, as an attachment card does.
        property bool openable:false
        signal openRequested()
        readonly property string name:resource.title || alt || resourceId
        readonly property bool failed:resource.state === "failed" || undecodable
        // The resource loaded, but its picture is not one Faristol can show, such as a HEIC photo.
        readonly property bool undecodable:picture.status === Image.Error

        objectName:"noteImage"
        Layout.fillWidth:true;spacing:K.Units.smallSpacing
        Image {
            id:picture
            objectName:"noteImagePicture"
            visible:noteImage.resource.state === "ready" && status === Image.Ready
            source:MarkdownSections.readyImage(noteImage.resource) ? noteImage.resource.source : ""
            asynchronous:true
            fillMode:Image.PreserveAspectFit
            // Scale a wide image down to the column, keeping its aspect ratio; never scale up.
            Layout.preferredWidth:Math.min(implicitWidth, noteImage.width)
            Layout.preferredHeight:implicitWidth > 0 ? Layout.preferredWidth * implicitHeight / implicitWidth : 0
            readonly property bool openable:noteImage.openable && !noteImage.video
            activeFocusOnTab:openable
            Accessible.role:openable ? Accessible.Button : Accessible.Graphic
            Accessible.name:noteImage.alt || noteImage.name
            Accessible.description:openable ? qsTr("Opens in the default application") : ""
            Accessible.onPressAction:if (openable) noteImage.openRequested()
            Keys.onReturnPressed:if (openable) noteImage.openRequested()
            Keys.onEnterPressed:if (openable) noteImage.openRequested()
            Keys.onSpacePressed:if (openable) noteImage.openRequested()
            TapHandler {
                enabled:picture.openable
                onTapped:noteImage.openRequested()
            }
            HoverHandler {
                id:pictureHover
                enabled:picture.openable
                cursorShape:Qt.PointingHandCursor
            }
            C.ToolTip.text:qsTr("Open “%1” in the default application").arg(noteImage.name)
            C.ToolTip.visible:picture.openable && (pictureHover.hovered || picture.activeFocus)
            C.ToolTip.delay:K.Units.toolTipDelay
            Rectangle {
                objectName:"noteImageFocus"
                anchors.fill:parent;anchors.margins:-K.Units.smallSpacing/2
                visible:picture.activeFocus
                color:"transparent"
                radius:K.Units.cornerRadius
                border.width:Math.max(1, K.Units.smallSpacing/2)
                border.color:K.Theme.focusColor
            }
        }
        Caption {
            objectName:"noteImageLoading"
            visible:!noteImage.failed && !picture.visible
            text:noteImage.video ? qsTr("Loading video “%1”…").arg(noteImage.name) : qsTr("Loading image “%1”…").arg(noteImage.name)
        }
        Rectangle {
            objectName:"noteImagePlaceholder"
            visible:noteImage.failed
            Layout.fillWidth:true
            implicitHeight:placeholderText.implicitHeight + 2 * K.Units.largeSpacing
            color:K.Theme.alternateBackgroundColor
            border.width:1
            border.color:K.Theme.disabledTextColor
            radius:K.Units.cornerRadius
            Accessible.role:Accessible.StaticText
            Accessible.name:placeholderText.text
            ColumnLayout {
                id:placeholderText
                readonly property string text:noteImage.video ? qsTr("Video not available: %1").arg(noteImage.name)
                                                              : qsTr("Image not available: %1").arg(noteImage.name)
                x:K.Units.largeSpacing;y:K.Units.largeSpacing
                width:parent.width - 2 * K.Units.largeSpacing
                spacing:K.Units.smallSpacing
                RowLayout {
                    Layout.fillWidth:true
                    K.Icon {
                        source:win.themedIcon("image-missing")
                        implicitWidth:K.Units.iconSizes.small;implicitHeight:K.Units.iconSizes.small
                    }
                    Txt {objectName:"noteImagePlaceholderName";Layout.fillWidth:true;wrapMode:Text.Wrap;text:placeholderText.text}
                }
                Caption {
                    Layout.fillWidth:true;wrapMode:Text.Wrap
                    visible:!!text
                    text:noteImage.resource.state === "failed" ? noteImage.resource.reason
                        : picture.status === Image.Error ? qsTr("Faristol cannot read this image file.") : ""
                }
            }
        }
    }
    // A scrolling reading area that keyboard users can focus and scroll.
    component ReadingScroll: C.ScrollView {
        id:reading
        readonly property real lineStep:3*win.textHeight
        // A ring for keyboard focus on the area itself, not for a click or a focused link inside it.
        readonly property bool ownFocus:Window.activeFocusItem === reading && focusReason !== Qt.MouseFocusReason
        focusPolicy:Qt.StrongFocus
        contentWidth:availableWidth;C.ScrollBar.horizontal.policy:C.ScrollBar.AlwaysOff
        background:Rectangle {
            objectName:"readingFocus"
            color:"transparent"
            border.width:reading.ownFocus ? Math.max(1, K.Units.smallSpacing/2) : 0
            border.color:K.Theme.focusColor
        }

        function scrollTo(y) {
            const view = contentItem
            view.contentY = Math.max(view.originY, Math.min(y, view.originY + view.contentHeight - view.height))
        }

        // Keys follow the existing key handlers; a focused link or button passes them on.
        Keys.onPressed: event => {
            const view = contentItem
            const page = Math.max(lineStep, view.height - lineStep)
            if (event.modifiers & ~Qt.KeypadModifier)
                return
            if (event.key === Qt.Key_Up)
                scrollTo(view.contentY - lineStep)
            else if (event.key === Qt.Key_Down)
                scrollTo(view.contentY + lineStep)
            else if (event.key === Qt.Key_PageUp)
                scrollTo(view.contentY - page)
            else if (event.key === Qt.Key_PageDown)
                scrollTo(view.contentY + page)
            else if (event.key === Qt.Key_Home)
                scrollTo(view.originY)
            else if (event.key === Qt.Key_End)
                scrollTo(view.originY + view.contentHeight)
            else
                return
            event.accepted = true
        }
    }
    // Opens the API Server settings. When the dialog closes, `opener` gets the focus back, or
    // Configure Faristol's API Server button when no opener is given.
    // Opens the API Server settings. From Configure Faristol they take its place, with a Back
    // action, so one settings dialog shows at a time. When they close, `opener` gets the focus back.
    function openApiServerSettings(opener: Item) {
        if (!faristolApiHost)
            return
        openSettingsSubpage(apiSettings, opener)
    }
    // Opens About Faristol, from Configure Faristol in its place, as openApiServerSettings does.
    function openAbout(opener: Item) {
        openSettingsSubpage(aboutDialog, opener)
    }
    function openSettingsSubpage(dialog: C.Dialog, opener: Item) {
        dialog.fromConfigure = configure.visible
        dialog.returnFocus = opener
        if (configure.visible)
            configure.close()
        dialog.open()
    }
    // The label with the shortcut's native text, so a changed sequence changes the tooltip.
    function withShortcut(label: string, shortcut: Shortcut): string {
        return shortcut?.nativeText ? qsTr("%1 (%2)").arg(label).arg(shortcut.nativeText) : label
    }
    component Action: C.ToolButton {
        // The shortcut that triggers this action, shown in its tooltip.
        property Shortcut shortcut:null
        // A toolbar action that shows its icon only when the toolbar is short of space. Its text
        // stays its accessible name and becomes its tooltip.
        property bool shrinks:false
        display:shrinks && win.compactToolbar ? C.AbstractButton.IconOnly : C.AbstractButton.TextBesideIcon
        focusPolicy:Qt.StrongFocus
        icon.width:K.Units.iconSizes.sizeForLabels
        icon.height:K.Units.iconSizes.sizeForLabels
        Accessible.name:text
        C.ToolTip.text:win.withShortcut(text, shortcut)
        C.ToolTip.visible:(!!shortcut || display === C.AbstractButton.IconOnly) && (hovered || visualFocus)
    }
    // A menu that runs an action after it has closed and given the focus back, so that a dialog
    // the action opens, or the focus move after a trash, is not undone by the menu.
    component DeferredMenu: C.Menu {
        property var queued:null
        function afterClose(action) {
            if (visible)
                queued = action
            else
                Qt.callLater(action)
        }
        onClosed: {
            if (queued)
                Qt.callLater(queued)
            queued = null
        }
    }
    // A menu item for an action that cannot run now for a reason, such as a note that Faristol
    // cannot move to the Trash. It stays shown but disabled, the pointer gets the reason as a
    // tooltip and assistive technology as the item's description.
    component ReasonMenuItem: C.MenuItem {
        id:reasonItem
        property string reason
        HoverHandler {id:reasonHover}
        C.ToolTip.text:reason
        C.ToolTip.visible:!!reason && (reasonHover.hovered || reasonItem.highlighted)
        Accessible.name:text
        Accessible.description:reason
    }
    component Button: C.Button {
        property Shortcut shortcut:null
        // As for Action.
        property bool shrinks:false
        display:shrinks && win.compactToolbar ? C.AbstractButton.IconOnly : C.AbstractButton.TextBesideIcon
        icon.width:K.Units.iconSizes.sizeForLabels
        icon.height:K.Units.iconSizes.sizeForLabels
        Accessible.name:text
        C.ToolTip.text:win.withShortcut(text, shortcut)
        C.ToolTip.visible:(!!shortcut || display === C.AbstractButton.IconOnly) && (hovered || visualFocus)
    }
    component ScratchpadButton: Action {
        text:qsTr("Scratchpad")
        icon.name:win.themedIcon("document-new")
        enabled:!win.pending && !win.editing
        Accessible.name:text
        Accessible.description:qsTr("Local drafts")
        C.ToolTip.text:Accessible.description
        C.ToolTip.visible:hovered || visualFocus
        Keys.onReturnPressed:clicked()
        Keys.onEnterPressed:clicked()
        onClicked:win.openScratchpad()
    }
    // A status bar indicator for a server that Faristol hosts. The accessible name states the
    // state, the tooltip shows the address while the server is on, and a click opens the API
    // Server settings.
    component ServerIndicator: Action {
        id:indicator
        property bool serverOn:false
        property string onName
        property string offName
        property string address
        visible:!!win.faristolApiHost
        font:win.smallFont
        // As tall as its content, so the status bar keeps the height of its text.
        topPadding:0;bottomPadding:0;topInset:0;bottomInset:0
        implicitHeight:implicitContentHeight
        icon.name:win.themedIcon(serverOn ? "network-connect" : "network-disconnect")
        Accessible.name:serverOn ? onName : offName
        Accessible.description:address
        C.ToolTip.text:address ? qsTr("%1: %2").arg(onName).arg(address) : Accessible.name
        C.ToolTip.visible:hovered || visualFocus
        onClicked:win.openApiServerSettings(indicator)
    }
    // Assistive technology hears a status or alert when its text changes, without a focus move.
    component StatusText: Txt {Accessible.role:Accessible.StatusBar;Accessible.name:text}
    component Alert: K.InlineMessage {id:alert;type:K.MessageType.Error;Accessible.role:Accessible.AlertMessage;Accessible.name:text
        Announcer {target:alert}}
    // Page titles and section labels, reachable with screen-reader heading navigation.
    component Heading: Txt {Accessible.role:Accessible.Heading;Accessible.name:text}
    component BigTitle: Heading {font.family:"serif";font.pixelSize:Math.round(win.textHeight*3.4);font.weight:Font.Normal}
    // A static paper grain over the tinted frame. Its flecks are at most 6/255 opaque.
    component ChromeGrain: Image {
        anchors.fill:parent
        source:"textures/paper-grain.png"
        fillMode:Image.Tile
        smooth:false
        Accessible.ignored:true
    }
    // The toolbar's background, from the window's top edge to the rule under the toolbar.
    Rectangle {
        objectName:"toolbarSurface"
        width:parent.width;height:toolbarRule.y
        color:win.chromeColor
        ChromeGrain {}
    }
    ColumnLayout {
        anchors.fill:parent;spacing:0
        GridLayout {
            id:toolbar
            // When the actions with their text do not fit beside the navigation, the actions
            // that shrink show their icons only. If that is still too wide, they go below.
            readonly property bool compact:width < navigation.implicitWidth + actions.wideWidth + columnSpacing
            readonly property bool stacked:width < navigation.implicitWidth + actions.naturalWidth + columnSpacing
            columns:stacked ? 1 : 2
            Layout.fillWidth:true
            Layout.leftMargin:K.Units.gridUnit;Layout.rightMargin:K.Units.gridUnit
            Layout.topMargin:K.Units.largeSpacing+K.Units.smallSpacing/2;Layout.bottomMargin:Layout.topMargin
            columnSpacing:K.Units.largeSpacing
            rowSpacing:K.Units.smallSpacing
            RowLayout {
                id:navigation
                Layout.fillWidth:true
                spacing:K.Units.largeSpacing
                Action {id:libraryAction;objectName:"libraryAction";visible:!win.searchActive;text:qsTr("Library");icon.name:win.themedIcon("folder-home");font.bold:true;enabled:!win.pending&&!win.editing;onClicked:win.home();Accessible.name:qsTr("Faristol notebook library")}
                K.Separator {visible:!!win.book&&!win.searchActive;Layout.preferredHeight:win.textHeight}
                Breadcrumbs {
                    visible:!win.searchActive
                    Layout.fillWidth:true;Layout.minimumWidth:0
                    enabled:!win.pending&&!win.editing
                    trail:win.lineage(win.book)
                    onNavigate: b=>win.openBook(win.bookById(b.id))
                }
                K.SearchField {
                    id:findBox
                    objectName:"searchField"
                    autoAccept:false
                    // Hidden on the first-run page: there is no library to search yet.
                    visible:win.searchActive || (!win.searchOpened&&!win.book&&!win.readerNote&&!win.firstRun)
                    enabled:!win.pending&&!win.editing
                    Layout.fillWidth:win.searchActive
                    // The search workspace bounds the field, as in the Search design.
                    Layout.maximumWidth:win.searchActive ? 32*win.u : Number.POSITIVE_INFINITY
                    // Leave room for the whole prompt, as in the Library design, without crowding the actions.
                    Layout.preferredWidth:Math.min(Math.max(findBox.implicitWidth,
                        Math.ceil(findMetrics.advanceWidth(placeholderText))+leftPadding+rightPadding+3*win.u),win.width*.4)
                    Layout.minimumWidth:Math.min(Layout.preferredWidth,8*win.u)
                    placeholderText:qsTr("Find a notebook or note…")
                    FontMetrics {id:findMetrics;font:findBox.font}
                    onTextChanged: {
                        if (text.length && visible && !win.searchActive)
                            win.startSearch()
                    }
                    onAccepted: win.acceptSearch()
                    Keys.onUpPressed:win.moveSearchSelection(-1)
                    Keys.onDownPressed:win.moveSearchSelection(1)
                    Accessible.description:win.searchActive ? win.searchSelectionText : ""
                }
                Item {visible:win.searchActive;Layout.fillWidth:true}
                Action {
                    id:showSearchPreviewAction
                    objectName:"showSearchPreview"
                    visible:win.searchActive && win.narrow && !searchPanes.previewOnly && !!win.selectedSearchResult
                    text:qsTr("Preview")
                    icon.name:win.themedIcon("document-preview")
                    onClicked:win.showSearchPreview(visualFocus ? focusReason : Qt.OtherFocusReason)
                }
                Action {objectName:"closeSearch";visible:win.searchActive;text:qsTr("Close search");icon.name:win.themedIcon("dialog-close");onClicked:win.closeSearch()}
            }
            Flow {
                id:actions
                visible:!win.searchActive
                readonly property real naturalWidth:visibleChildren.reduce(
                    (total, child) => total + Math.ceil(child.implicitWidth) + spacing, -spacing)
                // The width with every action's text shown. It does not read the shown widths,
                // which change with the toolbar's compact state.
                readonly property real wideWidth:visibleChildren.reduce(
                    (total, child) => total + Math.ceil(child.shrinks
                        ? child.leftPadding + child.rightPadding + child.icon.width + child.spacing
                          + actionMetrics.advanceWidth(child.text)
                        : child.implicitWidth) + spacing, -spacing)
                FontMetrics {id:actionMetrics;font:win.font}
                spacing:K.Units.mediumSpacing
                Layout.fillWidth:toolbar.stacked
                Layout.preferredWidth:Math.max(0,naturalWidth)
                // Hide navigation while a draft is open, so Save and Cancel keep the action space.
                Action {
                    objectName:"backToSearchResults"
                    shrinks:true
                    visible:win.searchOpened&&!win.editing
                    enabled:!win.pending
                    text:qsTr("Back to results")
                    icon.name:win.themedIcon("go-previous")
                    onClicked:win.returnToSearch()
                }
                // Inside a notebook the Scratchpad sits with the toolbar actions. The root shelf
                // has its own button beside Resume.
                ScratchpadButton {
                    objectName:"toolbarScratchpad"
                    shrinks:true
                    visible:!!win.book && !win.inScratchpad && !win.editing
                    C.ToolTip.text:qsTr("Scratchpad · Local drafts")
                }
                Action {
                    id:searchAction
                    objectName:"searchAction"
                    shrinks:true
                    shortcut:searchShortcut
                    visible:!win.searchOpened && !win.editing && (!!win.book || !!win.readerNote)
                    enabled:!win.pending
                    text:qsTr("Search")
                    icon.name:win.themedIcon("search")
                    onClicked:win.startSearch()
                }
                // Shows any sync that runs, by its icon, so that the button keeps its width. It stays
                // enabled then: the user's request joins that sync (see syncRequested).
                Action {
                    objectName:"syncAction"
                    shrinks:true
                    shortcut:syncShortcut
                    visible:win.syncShown && !win.editing
                    enabled:win.syncReady
                    text:qsTr("Sync")
                    icon.name:win.themedIcon(library.syncing ? "process-working-symbolic" : "view-refresh")
                    Accessible.description:library.syncing ? qsTr("Syncing…") : ""
                    onClicked:win.startSync()
                }
                // The library shelf keeps the connection action, as in the Library design. Inside a
                // notebook it is in the application menu. The first-run page has its own action.
                Action {objectName:"connectionAction";shrinks:true;visible:!win.book&&!win.editing&&!win.firstRun;enabled:!win.pending;text:win.connectionText;icon.name:win.themedIcon(win.serviceLibrary?"network-connect":"network-server");onClicked:connection.open()}
                Action {objectName:"newNoteAction";shrinks:true;shortcut:newShortcut;visible:!!win.book&&!win.editing&&win.canSaveNotes;enabled:!win.pending;text:qsTr("New note");icon.name:win.themedIcon("list-add");onClicked:win.edit(true)}
                Action {
                    id:newNotebookAction
                    objectName:"newNotebookAction"
                    shrinks:true
                    // Inside a notebook it makes a child; at the shelf root, a top-level notebook.
                    // An open note keeps the toolbar for note actions: the tree menu has New notebook.
                    visible:!win.editing && !win.current && win.canCreateNotebooks
                    enabled:!win.pending
                    text:qsTr("New notebook")
                    icon.name:win.themedIcon("folder-new")
                    onClicked:notebookCreate.choose(win.book ? win.book.id : "", newNotebookAction)
                }
                Button {objectName:"editNoteAction";shrinks:true;shortcut:editShortcut;visible:!!win.current&&!win.editing;enabled:win.canEdit&&!win.pending;text:qsTr("Edit note");icon.name:win.themedIcon("document-edit");onClicked:win.edit(false)
                    // A disabled button gets no hover, but its handler does, so the reason still shows.
                    HoverHandler {id:editHover}
                    C.ToolTip.text:win.readOnlyText || win.withShortcut(text, shortcut)
                    C.ToolTip.visible:win.readOnlyText ? editHover.hovered : !!shortcut && (hovered || visualFocus)
                    Accessible.description:win.readOnlyText}
                Action {
                    objectName:"deleteScratchNote"
                    shrinks:true
                    visible:win.inScratchpad && !!win.current && !win.editing
                    enabled:!win.pending
                    text:qsTr("Delete note…")
                    icon.name:win.themedIcon("edit-delete")
                    onClicked:deleteScratch.open()
                }
                Caption {
                    objectName:"draftState"
                    visible:win.editing
                    height:saveAction.implicitHeight;verticalAlignment:Text.AlignVCenter
                    rightPadding:K.Units.smallSpacing
                    text:win.draftState
                }
                Action {objectName:"cancelDraft";shrinks:true;visible:win.editing;enabled:!win.pending;text:qsTr("Cancel");icon.name:win.themedIcon("dialog-cancel");onClicked:win.cancelEdit()}
                Button {id:saveAction;objectName:"saveDraft";shrinks:true;shortcut:saveShortcut;visible:win.editing;enabled:win.canSave;text:qsTr("Save");icon.name:win.themedIcon("document-save");onClicked:win.save()}
                // More actions for the open note (issues #18 and #45). Every library shows it for
                // Show in File Manager and Export as Markdown…; Move… and Move to Trash show only
                // where notes can move to the Trash.
                Action {
                    id:toolbarOverflow
                    objectName:"toolbarOverflow"
                    visible:!!win.current && !win.editing
                    display:C.AbstractButton.IconOnly
                    text:qsTr("More")
                    icon.name:win.themedIcon("overflow-menu")
                    Accessible.name:qsTr("More actions")
                    Accessible.role:Accessible.ButtonMenu
                    C.ToolTip.text:Accessible.name
                    C.ToolTip.visible:hovered || visualFocus
                    down:pressed || toolbarMenu.visible
                    onClicked:toolbarMenu.popup(toolbarOverflow, 0, toolbarOverflow.height)
                    DeferredMenu {
                        id:toolbarMenu
                        objectName:"toolbarOverflowMenu"
                        C.MenuItem {
                            objectName:"noteHandoff"
                            visible:win.canOpenInJoplin && !win.editing
                            text:qsTr("Open in Joplin")
                            icon.name:win.themedIcon("document-open")
                            onTriggered: {
                                const target = win.current
                                toolbarMenu.afterClose(() => win.openInJoplin(target.id))
                            }
                        }
                        ReasonMenuItem {
                            objectName:"toolbarShowInFileManager"
                            text:qsTr("Show in File Manager")
                            icon.name:win.themedIcon("system-file-manager")
                            visible:!win.editing
                            reason:win.noteFileReason(win.current)
                            enabled:!reason
                            onTriggered: {
                                const target = win.current
                                toolbarMenu.afterClose(() => win.showNoteInFileManager(target))
                            }
                        }
                        ReasonMenuItem {
                            objectName:"toolbarExportMarkdown"
                            text:qsTr("Export as Markdown…")
                            icon.name:win.themedIcon("document-export")
                            visible:!win.editing
                            reason:win.noteExportReason(win.current)
                            enabled:!reason
                            onTriggered: {
                                const target = win.current
                                toolbarMenu.afterClose(() => win.exportNote(target))
                            }
                        }
                        C.MenuItem {
                            objectName:"toolbarCopyNoteId"
                            text:qsTr("Copy Note ID")
                            icon.name:win.themedIcon("edit-copy")
                            visible:!win.editing
                            enabled:!!win.current?.id
                            onTriggered:win.copyItemId(win.current, false)
                        }
                        C.MenuSeparator {visible:!win.editing && win.canTrash}
                        ReasonMenuItem {
                            objectName:"toolbarMoveNote"
                            text:qsTr("Move…")
                            icon.name:win.themedIcon("edit-move")
                            visible:win.canTrash
                            reason:win.noteMoveReason(win.current)
                            enabled:!win.pending && !reason
                            onTriggered: {
                                const target = win.current
                                toolbarMenu.afterClose(() => win.chooseNoteMove(target))
                            }
                        }
                        ReasonMenuItem {
                            objectName:"toolbarTrashNote"
                            text:qsTr("Move to Trash")
                            icon.name:win.themedIcon("user-trash")
                            visible:win.canTrash
                            reason:win.noteTrashReason(win.current)
                            enabled:!win.pending && !reason
                            onTriggered: {
                                const target = win.current
                                toolbarMenu.afterClose(() => win.trashNote(target))
                            }
                        }
                    }
                }
                // The application menu: actions for the library and the app, on every view, so the
                // toolbar keeps one row for the current task. Their shortcuts work from anywhere.
                Action {
                    id:appMenuButton
                    objectName:"appMenuButton"
                    // After a menu action leaves the first-run page, the closed menu gives the focus
                    // back to this button, possibly more than once while the popup finishes. For
                    // a moment the button passes that focus on to the page's first action.
                    function passFocusToFirstRun() {
                        firstRunFocusWindow.restart()
                        win.restoreFocus("view")
                    }
                    Timer {id:firstRunFocusWindow;interval:K.Units.humanMoment}
                    onActiveFocusChanged: {
                        if (activeFocus && firstRunFocusWindow.running && win.firstRun)
                            win.restoreFocus("view")
                    }
                    display:C.AbstractButton.IconOnly
                    text:qsTr("Application menu")
                    icon.name:win.themedIcon("application-menu")
                    Accessible.name:text
                    Accessible.role:Accessible.ButtonMenu
                    // A ButtonMenu offers no Press action to assistive technology by itself.
                    Accessible.onPressAction:clicked()
                    C.ToolTip.text:text
                    C.ToolTip.visible:hovered || visualFocus
                    down:pressed || appMenu.visible
                    onClicked:appMenu.popup(appMenuButton, 0, appMenuButton.height)
                    DeferredMenu {
                        id:appMenu
                        objectName:"appMenu"
                        C.MenuItem {
                            objectName:"appMenuConnection"
                            // The shelf toolbar shows this action itself. Elsewhere the service's
                            // connection settings stay one menu away.
                            visible:win.serviceLibrary && (!!win.book || win.editing)
                            enabled:!win.pending
                            text:win.connectionText
                            icon.name:win.themedIcon(win.serviceLibrary?"network-connect":"network-server")
                            onTriggered:appMenu.afterClose(() => connection.open())
                        }
                        C.MenuItem {
                            objectName:"disconnectAction"
                            visible:win.serviceLibrary
                            enabled:!win.pending
                            text:qsTr("Disconnect")
                            icon.name:win.themedIcon("network-disconnect")
                            // When Disconnect leaves no library open, the first-run page takes the
                            // focus (see appMenuButton.focusFirstRun).
                            onTriggered:appMenu.afterClose(() => {
                                win.disconnectLibrary()
                                if (win.firstRun)
                                    appMenuButton.passFocusToFirstRun()
                            })
                        }
                        C.MenuSeparator {visible:win.serviceLibrary}
                        C.MenuItem {
                            objectName:"appMenuSync"
                            visible:win.syncShown
                            enabled:win.syncReady
                            text:win.withShortcut(qsTr("Sync"), syncShortcut)
                            icon.name:win.themedIcon("view-refresh")
                            onTriggered:appMenu.afterClose(() => win.startSync())
                        }
                        C.MenuSeparator {visible:win.syncShown}
                        C.MenuItem {
                            objectName:"importAction"
                            visible:!win.inScratchpad&&win.canSaveNotes&&win.books.count>0&&!win.editing
                            enabled:win.canImport
                            text:win.withShortcut(qsTr("Import…"), importShortcut)
                            icon.name:win.themedIcon("document-import")
                            onTriggered:appMenu.afterClose(() => win.startImport())
                        }
                        C.MenuItem {
                            objectName:"configureAction"
                            enabled:!win.pending&&!win.editing
                            text:win.withShortcut(qsTr("Configure Faristol…"), configureShortcut)
                            icon.name:win.themedIcon("configure")
                            onTriggered:appMenu.afterClose(() => configure.open())
                        }
                        C.MenuItem {
                            objectName:"aboutAction"
                            text:qsTr("About Faristol")
                            icon.name:win.themedIcon("help-about")
                            onTriggered:appMenu.afterClose(() => win.openAbout(appMenuButton))
                        }
                    }
                }
            }
        }
        Rule {id:toolbarRule}
        Alert {objectName:"problemBanner";visible:!!win.problem&&!win.noteOpenFailed&&!connection.visible&&(!win.searchActive||win.problem===win.syncProblem)&&!win.firstRun;text:win.problem;Layout.fillWidth:true
            actions: [
                K.Action {
                    objectName:"reloadNote"
                    text:qsTr("Reload")
                    icon.name:win.themedIcon("view-refresh")
                    visible:win.saveConflicted
                    enabled:!win.pending
                    onTriggered:win.reloadNote()
                }
            ]
        }
        // Why a trash or restore failed (issue #18). It stays until the person closes it or
        // another trash starts, so the close button hides it without a binding.
        Alert {
            id:trashError
            objectName:"trashError"
            visible:false
            showCloseButton:true
            text:win.trashProblem
            Layout.fillWidth:true
            onVisibleChanged:if (!visible) win.trashProblem = ""
        }
        C.ProgressBar {id:pendingProgress;objectName:"pendingProgress";visible:win.pending;indeterminate:true;Layout.fillWidth:true
            Accessible.role:Accessible.StatusBar;Accessible.name:qsTr("Working…")
            Announcer {target:pendingProgress}}
        // A large sync folder takes a while to read (JOPL-0155). Screen readers hear the status once;
        // the count changes only the shown text.
        StatusText {
            id:libraryLoadingStatus
            objectName:"libraryLoading"
            visible:win.viewLibrary.loading
            Layout.fillWidth:true
            Layout.margins:K.Units.largeSpacing
            wrapMode:Text.Wrap
            // The service sends its notes a page at a time with no total (JOPL-0213).
            text:win.viewLibrary.sourceKind === LibrarySource.Service
                ? (win.viewLibrary.loadedItems > 0 ? qsTr("Loading notes from Joplin… %1 notes").arg(Number(win.viewLibrary.loadedItems).toLocaleString(Qt.locale(), "f", 0))
                                           : qsTr("Loading notes from Joplin…"))
                : win.viewLibrary.itemCount > 0
                ? qsTr("Loading the sync folder… %1 of %2 items").arg(Number(win.viewLibrary.loadedItems).toLocaleString(Qt.locale(), "f", 0))
                                                                 .arg(Number(win.viewLibrary.itemCount).toLocaleString(Qt.locale(), "f", 0))
                : qsTr("Loading the sync folder…")
            Accessible.name:win.viewLibrary.sourceKind === LibrarySource.Service ? qsTr("Loading notes from Joplin…") : qsTr("Loading the sync folder…")
            Announcer {target:libraryLoadingStatus}
        }
        FirstRunPage {
            id:firstRunPage
            objectName:"firstRun"
            visible:win.firstRun&&!win.searchActive
            Layout.fillHeight:true;Layout.fillWidth:true
            problem:win.problem
            busy:win.pending
            onChooseFolder:win.showSyncFolderDialog()
            onStartLibrary:win.showNewLibraryDialog()
            onConnectService:connection.open()
            onConnectServer:serverSignIn.open()
            onOpenScratchpad:win.openScratchpad()
        }
        RowLayout {
            visible:!win.searchActive&&!win.firstRun
            Layout.fillHeight:true;Layout.fillWidth:true;spacing:0
            // In a narrow window the slot reserves space for the rail and the sidebar opens over the note.
            Item {
                id:sidebarSlot
                readonly property real slotWidth:win.sidebarOverlay ? sidebar.railWidth : sidebar.width
                visible:!!win.book
                z:1
                Layout.preferredWidth:slotWidth;Layout.minimumWidth:slotWidth;Layout.maximumWidth:slotWidth
                Layout.fillHeight:true
                // A press on the note beside the open overlay closes it.
                MouseArea {
                    objectName:"sidebarScrim"
                    visible:win.sidebarOverlay && win.sidebarShown
                    x:sidebar.width;width:sidebarSlot.parent.width-x;height:parent.height
                    onPressed:win.setSidebarShown(false)
                }
                Rectangle {
                    id:sidebar
                    objectName:"notebookSidebar"
                    readonly property var artwork:win.book ? win.artworkFor(win.book) : null
                    readonly property color entryTextColor:K.Theme.textColor
                    readonly property color entryDisabledColor:K.Theme.disabledTextColor
                    readonly property color entrySelectedColor:K.Theme.highlightedTextColor
                    readonly property color entryFocusColor:K.Theme.focusColor
                    readonly property int forwardSize:K.Units.iconSizes.sizeForLabels
                    // Match the list rows' text inset for the parent action, title and section headings.
                    readonly property real inset:K.Units.largeSpacing+K.Units.mediumSpacing
                    readonly property real railWidth:Math.ceil(sidebarAction.implicitWidth)+2*K.Units.smallSpacing
                    readonly property real defaultWidth:Math.round(Math.min(win.width*.29,20*win.u))
                    readonly property real minimumWidth:Math.min(defaultWidth,12*win.u)
                    readonly property real maximumWidth:win.width*.5
                    function boundWidth(requested) {
                        return Math.round(Math.max(minimumWidth, Math.min(requested, maximumWidth)))
                    }
                    readonly property real expandedWidth:boundWidth(win.sidebarWidthPreference || defaultWidth)
                    width:win.sidebarShown ? expandedWidth : railWidth
                    height:parent.height
                    K.Theme.colorSet:K.Theme.Window
                    K.Theme.inherit:false
                    color:win.chromeColor
                    // First, so the sections, rows, focus rings and dividers paint over it.
                    ChromeGrain {}
                    C.SplitView {
                        id:sidebarSections
                        objectName:"notebookSidebarSections"
                        orientation:Qt.Vertical
                        visible:win.sidebarShown
                        anchors.top:parent.top;anchors.left:parent.left;anchors.right:parent.right
                        anchors.bottom:sidebarAction.visible ? sidebarAction.top : parent.bottom
                        anchors.bottomMargin:sidebarAction.visible ? K.Units.smallSpacing : 0
                        handle:Item {
                            id:treeDivider
                            objectName:"notebookTreeDivider"
                            implicitHeight:K.Units.smallSpacing
                            activeFocusOnTab:true
                            Accessible.role:Accessible.Splitter
                            Accessible.name:qsTr("Resize notebook tree")
                            Accessible.description:qsTr("Use the Up and Down Arrow keys to resize the notebook tree.")
                            Keys.onUpPressed:treePane.resizeBy(-win.u)
                            Keys.onDownPressed:treePane.resizeBy(win.u)
                            // A drag sets the tree's height; Faristol keeps its share of the sidebar.
                            C.SplitHandle.onPressedChanged: {
                                if (!C.SplitHandle.pressed)
                                    Qt.callLater(treePane.storeShare)
                            }
                            K.Separator {anchors.verticalCenter:parent.verticalCenter;width:parent.width}
                            Rectangle {
                                anchors.verticalCenter:parent.verticalCenter
                                height:Math.max(1, K.Units.smallSpacing/2)
                                width:parent.width
                                visible:treeDivider.activeFocus || C.SplitHandle.hovered || C.SplitHandle.pressed
                                color:treeDivider.activeFocus || C.SplitHandle.pressed ? K.Theme.focusColor : K.Theme.hoverColor
                            }
                        }
                        // The notebook tree.
                        ColumnLayout {
                            id:treePane
                            objectName:"notebookTreePane"
                            spacing:0
                            // Without a stored share, the tree is as tall as its rows when that
                            // leaves the notebook contents at least 45% of
                            // the sidebar, so a small library shows without scrolling. A tree
                            // that scrolls anyway keeps 36%, and the contents keep the rest.
                            readonly property real fitHeight:notebookNavigation.contentHeight
                                + notebookNavigation.topPadding + notebookNavigation.bottomPadding
                            readonly property real defaultHeight:fitHeight <= sidebarSections.height*.55
                                ? Math.max(sidebarSections.height*.36, fitHeight) : sidebarSections.height*.36
                            C.SplitView.preferredHeight:Math.round(win.treeSharePreference
                                ? sidebarSections.height*win.treeSharePreference : defaultHeight)
                            C.SplitView.minimumHeight:4*win.u
                            function resizeBy(delta) {
                                C.SplitView.preferredHeight = Math.max(C.SplitView.minimumHeight,
                                    Math.min(height + delta, sidebarSections.height - notebookContents.C.SplitView.minimumHeight - K.Units.smallSpacing))
                                Qt.callLater(storeShare)
                            }
                            function storeShare() {
                                if (sidebarSections.height <= 0 || C.SplitView.preferredHeight <= 0)
                                    return
                                // The split view gives the pane its preferred height, after a drag too.
                                win.treeSharePreference = win.validTreeShare(C.SplitView.preferredHeight / sidebarSections.height)
                                layoutPrefs.setValue("treeShare", win.treeSharePreference)
                            }
                        NotebookTree {
                            id:notebookNavigation
                            objectName:"notebookTree"
                            Layout.fillWidth:true;Layout.fillHeight:true
                            notebooks:visible && win.books.revision >= 0 ? win.notebookTree() : []
                            currentPath:win.lineage(win.book).map(part => part.id)
                            libraryKey:win.librarySource + ":" + win.resumeKey
                            canNavigate:!win.editing && !win.pending
                            // The open note owns the full highlight unless the tree has the focus.
                            quietSelection:!!win.current && !win.creating
                            canCreateNote:win.canSaveNotes
                            canCreateNotebook:win.canCreateNotebooks
                            canTrash:win.canTrash
                            trashReason:win.notebookTrashReason
                            canRename:win.canRenameNotebooks
                            renameReason:notebookId => win.notebookRenameReason(win.bookById(notebookId))
                            canMove:win.canTrash
                            moveReason:notebookId => win.notebookMoveReason(win.bookById(notebookId))
                            canCopyId:true
                            refreshingIcons:win.refreshingIcons
                            // A sidebar note dropped on a notebook row moves there, by the Move dialog's rules.
                            canDropNote:(noteId, notebookId) => win.canMoveNoteTo(win.notes.get(noteId), notebookId)
                            onNoteMoveRequested: (noteId, notebookId) => win.moveNote(win.notes.get(noteId), notebookId)
                            // A notebook row dropped on another row moves into it, by the same rules as its Move dialog.
                            canDropNotebook:(notebookId, parentId) => win.canMoveNotebookTo(win.bookById(notebookId), parentId)
                            onNotebookDropped: (notebookId, parentId) => win.moveNotebook(win.bookById(notebookId), parentId)
                            onNotebookActivated: notebookId => win.pickFromSidebar(() => win.openBook(win.bookById(notebookId)))
                            onNewNotebookRequested: notebookId => notebookCreate.choose(notebookId, notebookNavigation.contentItem)
                            onNewNoteRequested: notebookId => win.startNoteInNotebook(notebookId)
                            onTrashNotebookRequested: notebookId => win.trashNotebook(win.bookById(notebookId))
                            onRenameNotebookRequested: notebookId => notebookRename.choose(win.bookById(notebookId), notebookNavigation.contentItem)
                            onMoveNotebookRequested: notebookId => win.chooseNotebookMove(win.bookById(notebookId), notebookNavigation.contentItem)
                            onCopyIdRequested: notebookId => win.copyItemId(win.bookById(notebookId), true)
                        }
                        }
                        ColumnLayout {
                            id:notebookContents
                            C.SplitView.fillHeight:true
                            C.SplitView.minimumHeight:Math.min(12*win.u, sidebarSections.height*.6)
                            spacing:0
                            Jacket {
                                objectName:"sidebarJacket"
                                Layout.fillWidth:true
                                // A banner strip in the Sidebar mockup's proportions, not a cover.
                                Layout.preferredHeight:Math.round(Math.min(sidebar.width*.23,notebookContents.height*.24))
                                visible:!!sidebar.artwork
                                paper:sidebar.artwork?.paper ?? "transparent"
                                ink:sidebar.artwork?.ink ?? "transparent"
                                spot:sidebar.artwork?.spot ?? "transparent"
                                motif:sidebar.artwork?.motif ?? 0
                                imageSource:sidebar.artwork?.imageSource ?? ""
                            }
                            Item {
                                Layout.fillWidth:true;Layout.leftMargin:sidebar.inset;Layout.rightMargin:sidebar.inset
                                Layout.topMargin:sidebar.inset;Layout.bottomMargin:K.Units.smallSpacing
                                implicitHeight:Math.max(sidebarTitle.implicitHeight,notebookSettings.implicitHeight)
                                Txt {
                                    id:sidebarTitle
                                    readonly property string fullText:win.book ? win.label(win.book) : ""
                                    objectName:"sidebarTitle"
                                    anchors.top:parent.top;anchors.left:parent.left;anchors.right:notebookSettings.left
                                    anchors.rightMargin:K.Units.smallSpacing
                                    // The title wraps only between words; a word wider than the line is elided (JOPL-0206).
                                    text:win.fitWords(fullText,titleMetrics,width-leftPadding-rightPadding)
                                    Accessible.name:fullText
                                    maximumLineCount:2;elide:Text.ElideRight
                                    font.family:"serif";font.bold:true;font.pixelSize:Math.round(win.textHeight*1.65);wrapMode:Text.WordWrap
                                    FontMetrics {id:titleMetrics;font:sidebarTitle.font}
                                }
                                Action {
                                    id:notebookSettings
                                    objectName:"configureNotebook"
                                    anchors.top:parent.top;anchors.right:parent.right
                                    display:C.AbstractButton.IconOnly
                                    // The notebook's actions: cover, Rename and Trash. The overflow icon
                                    // keeps the configure icon for Configure Faristol.
                                    text:qsTr("Notebook actions")
                                    Accessible.name:text
                                    Accessible.role:Accessible.ButtonMenu
                                    icon.name:win.themedIcon("overflow-menu")
                                    C.ToolTip.visible:hovered || visualFocus
                                    enabled:!!win.book && !win.pending && !win.editing
                                    visible:!win.inScratchpad
                                    onClicked:coverMenu.show(win.book, notebookSettings, 0, notebookSettings.height)
                                    Keys.onTabPressed: event => {
                                        event.accepted = win.focusSidebarRow(win.stepSidebarRow(-1, 1))
                                    }
                                }
                            }
                            ReuseListView {
                                id:toc
                                objectName:"sidebarList"
                                Layout.fillHeight:true;Layout.fillWidth:true;clip:true
                                bottomMargin:sidebar.inset
                                // Library's sidebar rows: the list makes and reuses rows near the view only, so a
                                // notebook with many notes opens and scrolls without a delegate for each (JOPL-0210).
                                rows:win.notebookSidebarDeferred ? null : win.sidebarRows
                                // New rows reset the list, which keeps its row number and scrolls to it. So the current
                                // row goes back to its note or notebook at once, and the view to its rows after the last reset.
                                property string currentId
                                property var heldView:null
                                function rowId(index) {
                                    const entry = win.sidebarRows.entry(index)
                                    return entry.note?.id ?? entry.folder?.id ?? ""
                                }
                                function holdView() {
                                    if (!count)
                                        return
                                    currentId = rowId(currentIndex)
                                    if (heldView)
                                        return
                                    const rows = []
                                    for (let index = Math.max(0, indexAt(0, contentY)); index < count && itemAtIndex(index)?.y < contentY + height; ++index)
                                        rows.push({id: rowId(index), y: itemAtIndex(index).y - contentY})
                                    heldView = {notebookId: win.sidebarRows.parentId, currentId: currentId, currentIndex: currentIndex, atStart: atYBeginning, rows: rows}
                                    Qt.callLater(restoreView)
                                }
                                function restoreCurrent() {
                                    const index = win.sidebarIndex(currentId)
                                    currentId = ""
                                    if (index >= 0)
                                        currentIndex = index
                                }
                                function restoreView() {
                                    const held = heldView
                                    heldView = null
                                    const current = win.sidebarIndex(held.currentId)
                                    // Another notebook shows, or the window went to another row.
                                    if (win.sidebarRows.parentId !== held.notebookId || (current >= 0 && current !== currentIndex))
                                        return
                                    // The open note can move because it changed, so the view follows another row.
                                    const stays = held.rows.filter(row => win.sidebarIndex(row.id) >= 0)
                                    const anchor = stays.find(row => row.id !== held.currentId) ?? stays[0]
                                    if (held.atStart || !anchor) {
                                        positionViewAtBeginning()
                                    } else {
                                        const index = win.sidebarIndex(anchor.id)
                                        positionViewAtIndex(index, ListView.Beginning)
                                        forceLayout()
                                        // A list without a size makes no rows.
                                        contentY = (itemAtIndex(index)?.y ?? 0) - anchor.y
                                        returnToBounds()
                                    }
                                    // A focused row that went gives the focus to the row in its place.
                                    if (current < 0 && activeFocus)
                                        win.focusSidebarRowNear(held.currentIndex)
                                    else
                                        win.containSidebarRow(currentIndex)
                                }
                                Connections {
                                    target:win.sidebarRows
                                    function onModelAboutToBeReset() { toc.holdView() }
                                    // This comes after the list has taken the reset.
                                    function onRevisionChanged() { toc.restoreCurrent() }
                                }
                                // A mouse drag on a row drags the note (JOPL-0189); the wheel and the scroll bar scroll.
                                acceptedButtons:Qt.NoButton
                                C.ScrollBar.vertical:C.ScrollBar {id:tocBar;objectName:"sidebarScrollBar"}
                                // The KDE style draws the scroll bar over the list, so the rows stop
                                // before it and their highlights, rules and forward cues stay clear.
                                readonly property real scrollGutter:tocBar.visible ? tocBar.width : 0
                                delegate:FocusScope {
                                    // {heading}, {folder} or {note}; see SidebarRows.
                                    required property var entry
                                    required property int index
                                    id:sidebarRow
                                    // The row's notebook or note control, or null for a heading.
                                    readonly property var item:entry.heading ? null : rowEntry
                                    width:ListView.view.width-toc.scrollGutter
                                    // A row waiting for reuse is only culled, so it is hidden from focus and
                                    // assistive technology until the list shows it again.
                                    ListView.onPooled:visible = false
                                    ListView.onReused:visible = true
                                    // A reused row takes its new height after the list placed it, and the list
                                    // places the rows after it again, so the focused row scrolls into view again.
                                    onYChanged:keepInView()
                                    onHeightChanged:keepInView()
                                    function keepInView() {
                                        if (ListView.isCurrentItem && rowEntry.activeFocus)
                                            Qt.callLater(win.containSidebarRow, index)
                                    }
                                    implicitHeight:entry.heading ? headingRow.implicitHeight : rowEntry.implicitHeight
                                    // Drag a note row into the editor to link the note (JOPL-0189), also while
                                    // the row is disabled because a draft is open. It sits under the row, so
                                    // the row takes presses and clicks first.
                                    NoteDragSource {
                                        objectName:"sidebarNoteDrag"
                                        anchors.fill:parent;z:-1
                                        noteId:sidebarRow.entry.note?.id ?? ""
                                        noteTitle:sidebarRow.entry.note?.title ?? ""
                                    }
                                    Loader {
                                        id:headingRow
                                        active:!!sidebarRow.entry.heading
                                        visible:active
                                        width:parent.width
                                        sourceComponent:RowLayout {
                                            spacing:K.Units.largeSpacing
                                            Heading {
                                                objectName:"sidebarHeading"
                                                Layout.leftMargin:sidebar.inset;Layout.topMargin:2*K.Units.largeSpacing
                                                Layout.bottomMargin:K.Units.smallSpacing
                                                text:sidebarRow.entry.heading ?? "";font.bold:true
                                            }
                                            Rule {
                                                Layout.rightMargin:sidebar.inset
                                                Layout.topMargin:2*K.Units.largeSpacing;Layout.bottomMargin:K.Units.smallSpacing
                                            }
                                        }
                                    }
                                    C.ItemDelegate {
                                        id:rowEntry
                                        readonly property var row:sidebarRow.entry
                                        visible:!row.heading
                                        width:parent.width
                                        text:row.folder ? win.label(row.folder) : row.note?.title ?? ""
                                        icon.name:win.themedIcon(row.folder ? "folder" : "document-open")
                                        // The icon shows the kind, so assistive technology gets it as text,
                                        // with the status of a note that Faristol cannot edit.
                                        Accessible.description:win.noteRowDescription(row.folder ? null : row.note, rowLabel.hiddenDate)
                                        // A date that gives way to the title shows on hover.
                                        C.ToolTip.text:qsTr("%1 · %2").arg(text).arg(rowLabel.hiddenDate)
                                        C.ToolTip.visible:hovered && !!rowLabel.hiddenDate
                                        // The note being edited keeps its selection, so the writer sees which note changes.
                                        readonly property bool selected:!!row.note && win.current?.id===row.note.id && !win.creating
                                        // While the tree has the focus, the open note gets the quiet
                                        // style, so only one row in the sidebar shows the full highlight.
                                        readonly property bool quiet:selected && notebookNavigation.navigationFocus
                                        enabled:selected || (!win.editing&&!win.pending)
                                        highlighted:selected && !quiet
                                        Accessible.selected:selected
                                        font.bold:quiet
                                        focusPolicy:Qt.StrongFocus
                                        // The list gives focus to its current row through the row's focus scope.
                                        focus:true
                                        // Leave room for the child notebook's forward cue.
                                        rightPadding:row.folder ? sidebar.forwardSize+2*K.Units.largeSpacing : leftPadding
                                        // The plain label and focus ring share the sidebar's theme.
                                        contentItem:NoteRowLabel {
                                            id:rowLabel
                                            LayoutMirroring.enabled:rowEntry.mirrored
                                            spacing:rowEntry.spacing
                                            note:rowEntry.row.note ?? null
                                            text:rowEntry.text
                                            iconName:rowEntry.icon.name
                                            iconSize:rowEntry.icon.width
                                            iconSelected:rowEntry.highlighted || rowEntry.down
                                            font:rowEntry.font
                                            textColor:rowEntry.highlighted || rowEntry.down ? sidebar.entrySelectedColor
                                                : rowEntry.enabled ? sidebar.entryTextColor : sidebar.entryDisabledColor
                                            secondaryColor:rowEntry.highlighted || rowEntry.down ? sidebar.entrySelectedColor
                                                : ReadableColor.secondary(K.Theme.textColor, K.Theme.backgroundColor)
                                        }
                                        function activate() {
                                            win.pickFromSidebar(() => {
                                                if (row.folder)
                                                    win.openBook(row.folder)
                                                else
                                                    win.openNote(row.note)
                                            })
                                        }
                                        onClicked:activate()
                                        // The focused row is the list's current row, scrolled fully into view.
                                        onActiveFocusChanged: {
                                            if (!activeFocus)
                                                return
                                            toc.currentIndex = sidebarRow.index
                                            toc.positionViewAtIndex(sidebarRow.index, ListView.Contain)
                                        }
                                        Keys.onUpPressed:win.focusSidebarRow(win.stepSidebarRow(sidebarRow.index, -1))
                                        Keys.onDownPressed:win.focusSidebarRow(win.stepSidebarRow(sidebarRow.index, 1))
                                        // The list creates only the rows near its view, so Tab and Shift+Tab
                                        // step through rows here and leave the list after the first or last row.
                                        Keys.onTabPressed: event => {
                                            event.accepted = win.focusSidebarRow(win.stepSidebarRow(sidebarRow.index, 1))
                                                || win.leaveSidebar(rowEntry, true)
                                        }
                                        Keys.onBacktabPressed: event => {
                                            event.accepted = win.focusSidebarRow(win.stepSidebarRow(sidebarRow.index, -1),
                                                                                 Qt.BacktabFocusReason)
                                                || win.leaveSidebar(rowEntry, false)
                                        }
                                        Keys.onReturnPressed:activate()
                                        Keys.onEnterPressed:activate()
                                        // A note row opens the note's actions with the Menu key or Shift+F10, as a
                                        // right click does, and Delete moves the note to the Trash.
                                        Keys.onPressed: event => {
                                            if (!row.note)
                                                return
                                            if (win.isMenuKey(event))
                                                event.accepted = noteMenu.show(row.note, rowEntry, rowEntry.width/2, rowEntry.height/2)
                                            else if (win.isTrashKey(event))
                                                event.accepted = win.trashNoteFromKey(row.note)
                                        }
                                        TapHandler {
                                            acceptedButtons:Qt.RightButton
                                            enabled:!!rowEntry.row.note
                                            onTapped: point => {
                                                rowEntry.forceActiveFocus(Qt.MouseFocusReason)
                                                noteMenu.show(rowEntry.row.note, rowEntry, point.position.x, point.position.y)
                                            }
                                        }
                                        // The quiet selection: a low tint on the style's background shape.
                                        Rectangle {
                                            objectName:"sidebarQuietSelection"
                                            x:rowEntry.leftInset;y:rowEntry.topInset;z:-1
                                            width:rowEntry.width-rowEntry.leftInset-rowEntry.rightInset
                                            height:rowEntry.height-rowEntry.topInset-rowEntry.bottomInset
                                            visible:rowEntry.quiet
                                            color:Qt.alpha(K.Theme.highlightColor, 0.2)
                                            radius:K.Units.cornerRadius
                                        }
                                        // The style draws a selected row in the highlight color, which hides its
                                        // own focus tint, so keyboard focus gets a ring in the focus color.
                                        // The ring follows the style's background, which the style insets
                                        // from the row, so no gap shows between the ring and the highlight.
                                        Rectangle {
                                            objectName:"sidebarFocus"
                                            x:rowEntry.leftInset;y:rowEntry.topInset
                                            width:rowEntry.width-rowEntry.leftInset-rowEntry.rightInset
                                            height:rowEntry.height-rowEntry.topInset-rowEntry.bottomInset
                                            visible:rowEntry.visualFocus || (rowEntry.activeFocus && rowEntry.focusReason === Qt.OtherFocusReason)
                                            color:"transparent"
                                            radius:K.Units.cornerRadius
                                            border.width:Math.max(1, K.Units.smallSpacing/2)
                                            border.color:sidebar.entryFocusColor
                                        }
                                        Loader {
                                            active:!!rowEntry.row.folder
                                            visible:active
                                            anchors.right:parent.right;anchors.rightMargin:K.Units.largeSpacing
                                            anchors.verticalCenter:rowEntry.contentItem.verticalCenter
                                            width:sidebar.forwardSize;height:width
                                            sourceComponent:K.Icon {
                                                objectName:"sidebarForward"
                                                source:win.themedIcon("go-next")
                                                isMask:true
                                                color:sidebar.entryDisabledColor
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    Action {
                        id:sidebarAction
                        objectName:"sidebarAction"
                        anchors.left:parent.left;anchors.bottom:parent.bottom
                        anchors.leftMargin:K.Units.smallSpacing;anchors.bottomMargin:K.Units.smallSpacing
                        shortcut:sidebarShortcut
                        visible:win.noteView
                        enabled:sidebarShortcut.enabled
                        checkable:true
                        checked:win.sidebarShown
                        Accessible.checkable:true
                        Accessible.checked:checked
                        Accessible.name:text
                        display:C.AbstractButton.IconOnly
                        text:win.sidebarShown ? qsTr("Collapse sidebar") : qsTr("Expand sidebar")
                        icon.name:win.themedIcon(win.sidebarShown ? "sidebar-collapse-left-symbolic" : "sidebar-expand-left-symbolic")
                        onToggled: {
                            win.setSidebarShown(checked)
                            checked = Qt.binding(() => win.sidebarShown)
                        }
                    }
                    MouseArea {
                        id:sidebarDivider
                        objectName:"sidebarDivider"
                        property real dragStartX
                        property real dragStartWidth
                        property real dragStartPreference
                        property var noteAnchor:null
                        x:sidebar.width-Math.floor(width/2)
                        width:K.Units.largeSpacing
                        height:sidebar.height
                        enabled:win.sidebarShown
                        hoverEnabled:enabled
                        cursorShape:enabled ? Qt.SplitHCursor : Qt.ArrowCursor
                        activeFocusOnTab:true
                        Accessible.role:Accessible.Splitter
                        Accessible.name:qsTr("Resize sidebar")
                        Accessible.description:qsTr("Use the Left and Right Arrow keys to resize the sidebar.")
                        Accessible.ignored:!enabled
                        function positionsBeforeResize() {
                            return win.noteView && !win.sidebarOverlay ? win.currentNotePositions() : null
                        }
                        function resizeBy(delta) {
                            win.resizeSidebar(sidebar.width + delta, positionsBeforeResize())
                            layoutPrefs.setValue("sidebarWidth", win.sidebarWidthPreference)
                        }
                        Keys.onLeftPressed:resizeBy(-win.u)
                        Keys.onRightPressed:resizeBy(win.u)
                        onPressed: mouse => {
                            dragStartX = mapToItem(sidebarSlot, mouse.x, mouse.y).x
                            dragStartWidth = sidebar.width
                            dragStartPreference = win.sidebarWidthPreference
                            noteAnchor = positionsBeforeResize()
                        }
                        onPositionChanged: mouse => {
                            if (pressed)
                                win.resizeSidebar(dragStartWidth + mapToItem(sidebarSlot, mouse.x, mouse.y).x - dragStartX, noteAnchor)
                        }
                        onReleased: {
                            if (win.sidebarWidthPreference !== dragStartPreference)
                                layoutPrefs.setValue("sidebarWidth", win.sidebarWidthPreference)
                            noteAnchor = null
                        }
                        onCanceled: {
                            win.sidebarWidthPreference = dragStartPreference
                            noteAnchor = null
                        }
                        K.Separator {anchors.horizontalCenter:parent.horizontalCenter;height:parent.height}
                        Rectangle {
                            anchors.horizontalCenter:parent.horizontalCenter
                            width:Math.max(1, K.Units.smallSpacing/2)
                            height:parent.height
                            visible:sidebarDivider.activeFocus || sidebarDivider.containsMouse || sidebarDivider.pressed
                            color:sidebarDivider.activeFocus || sidebarDivider.pressed ? K.Theme.focusColor : K.Theme.hoverColor
                        }
                    }
                }
            }
            C.ScrollView {
                id:shelfScroll;objectName:"shelf";visible:win.onShelf;Layout.fillWidth:true;Layout.fillHeight:true
                // The list's content height is no size request: the shelf fills the window's
                // height, and before the layout sizes it the list makes no lines it will not show.
                implicitHeight:0
                K.Theme.colorSet:K.Theme.Window
                K.Theme.inherit:false
                background:Rectangle {color:K.Theme.backgroundColor}
                C.ScrollBar.horizontal.policy:C.ScrollBar.AlwaysOff
                // Library's shelf lines: rows of covers, then the notes of a notebook with child
                // notebooks. The list makes and reuses lines near its view only, so a shelf with many
                // notebooks or notes opens without a delegate for each (JOPL-0214).
                ReuseListView {
                    id:shelfList
                    objectName:"shelfList"
                    clip:true
                    readonly property real margin:Math.min(shelfScroll.availableWidth*.12,3*win.u)
                    readonly property real gridWidth:Math.max(0,width-2*margin)
                    readonly property real gutter:K.Units.gridUnit+K.Units.smallSpacing
                    // Fit as many readable cards as possible, then share the remaining width.
                    readonly property real minimumCardWidth:Math.min(Math.max(gridWidth,1),win.cardDimension.width)
                    readonly property int cols:Math.max(1,Math.floor((gridWidth+gutter)/(minimumCardWidth+gutter)))
                    readonly property real cardHeight:win.cardDimension.height
                    readonly property real cardWidth:(gridWidth-(cols-1)*gutter)/cols
                    // The notebook or note whose cover or row has the focus. When the lines change,
                    // the focus follows it to the line that shows it now.
                    property string focusedId:""
                    bottomMargin:margin
                    // The hidden shelf has no covers or note rows to lay out.
                    rows:win.onShelf ? win.viewLibrary.shelfLines : null
                    Connections {
                        target:win.viewLibrary.shelfLines
                        function onRevisionChanged() {
                            if (shelfList.focusedId)
                                Qt.callLater(win.keepShelfFocus, shelfList.focusedId)
                        }
                    }
                    header:ColumnLayout {
                        width:shelfList.width
                        spacing:K.Units.largeSpacing
                        RowLayout {
                            Layout.fillWidth:true;Layout.topMargin:shelfList.margin
                            Layout.leftMargin:shelfList.margin;Layout.rightMargin:shelfList.margin
                            spacing:K.Units.largeSpacing
                            BigTitle {objectName:"shelfTitle";Layout.fillWidth:true;elide:Text.ElideRight;text:win.book?win.label(win.book):qsTr("Notebooks")}
                            Button {
                                id:resumeAction
                                visible:!win.book&&!!win.resumeNote
                                enabled:!win.pending
                                readonly property string resumeLabel:qsTr("Resume · %1").arg(win.resumeNote?.title||"")
                                text:resumeMetrics.elidedText(resumeLabel,Text.ElideRight,
                                                              Layout.maximumWidth-icon.width-2*K.Units.largeSpacing)
                                Layout.maximumWidth:win.width*.34
                                icon.name:win.themedIcon("media-playback-start")
                                Accessible.name:resumeLabel
                                C.ToolTip.text:resumeLabel
                                C.ToolTip.visible:hovered && text!==resumeLabel
                                FontMetrics {id:resumeMetrics;font:resumeAction.font}
                                onClicked:win.resumeReading()
                            }
                            // Beside Resume and as the same kind of button: the library's other
                            // place to pick up writing. The root shelf has no sidebar, so it is here.
                            Button {
                                objectName:"shelfScratchpad"
                                visible:!win.book
                                text:qsTr("Scratchpad")
                                icon.name:win.themedIcon("document-new")
                                enabled:!win.pending && !win.editing
                                Accessible.name:text
                                Accessible.description:qsTr("Local drafts")
                                C.ToolTip.text:Accessible.description
                                C.ToolTip.visible:hovered || visualFocus
                                Keys.onReturnPressed:clicked()
                                Keys.onEnterPressed:clicked()
                                onClicked:win.openScratchpad()
                            }
                        }
                        RowLayout {
                            Layout.fillWidth:true;Layout.bottomMargin:K.Units.largeSpacing
                            Layout.leftMargin:shelfList.margin;Layout.rightMargin:shelfList.margin
                            Heading {objectName:"notebooksHeading";text:win.shelfRows.count+" "+(win.shelfRows.count===1?qsTr("notebook"):qsTr("notebooks"));font.bold:true}
                            Rule {Layout.leftMargin:K.Units.smallSpacing}
                        }
                        // A shelf without notebooks has no lines, so the header says so.
                        Txt {
                            visible:!win.shelfRows.count
                            Layout.leftMargin:shelfList.margin;Layout.rightMargin:shelfList.margin
                            text:qsTr("This library has no notebooks.")
                        }
                        Button {
                            id:emptyNewNotebook
                            objectName:"emptyNewNotebook"
                            visible:!win.book && !win.shelfRows.count && !win.editing && win.canCreateNotebooks
                            enabled:!win.pending
                            Layout.leftMargin:shelfList.margin
                            text:qsTr("New notebook")
                            icon.name:win.themedIcon("folder-new")
                            onClicked:notebookCreate.choose("", emptyNewNotebook)
                        }
                    }
                    // Each line holds a row of covers, the notes heading and a note, and shows one of
                    // them, so a reused line changes its covers and text, never its other items.
                    delegate:FocusScope {
                        id:shelfLine
                        // "folders", "heading" or "note", and its entry; see ShelfRows.
                        required property string kind
                        required property var entry
                        required property int index
                        width:ListView.view.width
                        // A Row lays out its covers when it polishes, and every cover is at least a
                        // card high, so a new line is never empty: the list then makes the lines
                        // near its view only.
                        implicitHeight:kind === "folders" ? coverRow.y+Math.max(shelfList.cardHeight,coverRow.height)
                                      : kind === "heading" ? notesHeadingRow.y+notesHeadingRow.implicitHeight
                                      : shelfNote.y+shelfNote.implicitHeight
                        // A line waiting for reuse is only culled, so it is hidden from focus and
                        // assistive technology until the list shows it again.
                        ListView.onPooled:visible = false
                        ListView.onReused:visible = true
                        // The cover of the notebook at this shelf position, or null.
                        function coverAt(position) {
                            return kind === "folders" ? coverRepeater.itemAt(position - entry.first) : null
                        }
                        readonly property var note:kind === "note" ? shelfNote : null
                        Row {
                            id:coverRow
                            // The shelf layout that the covers share, as the cover grid had it.
                            readonly property int cols:shelfList.cols
                            readonly property real columnSpacing:spacing
                            readonly property real rowSpacing:shelfList.gutter
                            readonly property real minimumCardWidth:shelfList.minimumCardWidth
                            readonly property real cardHeight:shelfList.cardHeight
                            visible:shelfLine.kind === "folders"
                            x:shelfList.margin;y:shelfLine.index>0?rowSpacing:0
                            width:shelfList.gridWidth
                            spacing:shelfList.gutter
                            Repeater {
                                id:coverRepeater
                                // A count, so a line whose notebooks change keeps its covers.
                                model:shelfLine.kind === "folders" ? (shelfLine.entry?.folders?.length ?? 0) : 0
                                C.AbstractButton {
                                    id:cover
                                    required property int index
                                    readonly property var modelData:shelfLine.entry.folders?.[index] ?? null
                                    readonly property int position:(shelfLine.entry.first ?? 0)+index
                                    readonly property bool shelfEntry:true
                                    readonly property var artwork:modelData ? win.artworkFor(modelData) : NotebookArtwork.forMotif(0)
                                    width:shelfList.cardWidth
                                    height:Math.max(shelfList.cardHeight,
                                                    coverArt.height+coverDetails.implicitHeight+2*padding
                                                    +(win.showCardArtwork ? 3*K.Units.largeSpacing : 2*K.Units.mediumSpacing))
                                    padding:K.Units.smallSpacing
                                    focusPolicy:Qt.StrongFocus
                                    hoverEnabled:true;Accessible.name:modelData ? win.label(modelData) : ""
                                    Accessible.description:modelData ? win.bookCounts(modelData).join(", ") : ""
                                    onClicked:win.openBook(modelData)
                                    // Return and Enter open a cover, as Space does and as on sidebar rows.
                                    Keys.onReturnPressed:win.openBook(modelData)
                                    Keys.onEnterPressed:win.openBook(modelData)
                                    // The Menu key and Shift+F10 open the cover actions, as a right click does.
                                    // Delete moves the notebook to the Trash after the confirmation.
                                    Keys.onPressed: event => {
                                        if (win.isMenuKey(event)) {
                                            coverMenu.show(modelData, cover, cover.width/2, cover.height/2)
                                            event.accepted = true
                                        } else if (win.isTrashKey(event)) {
                                            event.accepted = win.trashNotebookFromKey(modelData)
                                        }
                                    }
                                    // The list creates only the lines near its view, so Tab and Shift+Tab
                                    // step through the covers and notes here and leave the shelf after them.
                                    Keys.onTabPressed: event => {
                                        event.accepted = win.focusShelfEntry(position+1) || win.leaveShelf(cover, true)
                                    }
                                    Keys.onBacktabPressed: event => {
                                        event.accepted = win.focusShelfEntry(position-1, Qt.BacktabFocusReason)
                                            || win.leaveShelf(cover, false)
                                    }
                                    // A right click focuses the cover first, so an action from its menu
                                    // knows where the focus goes back to.
                                    TapHandler {
                                        acceptedButtons:Qt.RightButton
                                        onTapped: point => {
                                            cover.forceActiveFocus(Qt.MouseFocusReason)
                                            coverMenu.show(cover.modelData, cover, point.position.x, point.position.y)
                                        }
                                    }
                                    onActiveFocusChanged: {
                                        if (!activeFocus || !modelData)
                                            return
                                        shelfList.focusedId = modelData.id
                                        win.reveal(shelfList, cover)
                                    }
                                    background: Rectangle {
                                        color:cover.artwork.paper
                                        border.width:cover.visualFocus||cover.hovered ? K.Units.smallSpacing/2 : 0
                                        border.color:cover.visualFocus ? K.Theme.focusColor : K.Theme.hoverColor
                                    }
                                    contentItem: Item {
                                        Loader {
                                            id:coverArt
                                            active:win.showCardArtwork
                                            x:K.Units.mediumSpacing
                                            width:parent.width-x
                                            height:active?Math.round(shelfList.cardHeight*.52):0
                                            sourceComponent:Jacket {
                                                paper:cover.artwork.paper
                                                ink:cover.artwork.ink
                                                spot:cover.artwork.spot
                                                motif:cover.artwork.motif
                                                imageSource:cover.artwork.imageSource ?? ""
                                            }
                                        }
                                        Rectangle {visible:win.showCardArtwork;x:K.Units.smallSpacing;width:1;height:parent.height;color:cover.artwork.ink;opacity:.24}
                                        // The cover's actions, shown while the pointer is over the card or it has
                                        // the keyboard focus, so they need no right click. The Menu key opens the
                                        // same menu from the keyboard.
                                        C.ToolButton {
                                            objectName:"coverActions"
                                            anchors.top:parent.top;anchors.right:parent.right
                                            anchors.margins:K.Units.smallSpacing
                                            visible:cover.hovered || cover.visualFocus || hovered || down
                                            focusPolicy:Qt.NoFocus
                                            display:C.AbstractButton.IconOnly
                                            text:qsTr("Notebook actions")
                                            icon.name:win.themedIcon("overflow-menu")
                                            icon.color:cover.artwork.ink
                                            Accessible.name:text
                                            Accessible.role:Accessible.ButtonMenu
                                            C.ToolTip.text:text
                                            C.ToolTip.visible:hovered
                                            // The cover takes the focus first, as for a right click.
                                            onClicked: {
                                                cover.forceActiveFocus(Qt.MouseFocusReason)
                                                const at = mapToItem(cover, 0, height)
                                                coverMenu.show(cover.modelData, cover, at.x, at.y)
                                            }
                                        }
                                        ColumnLayout {
                                            id:coverDetails
                                            // Keep the caption at the foot of the card, below the artwork.
                                            x:coverArt.x+K.Units.largeSpacing
                                            y:win.showCardArtwork ? parent.height-implicitHeight-K.Units.largeSpacing
                                                : (parent.height-implicitHeight)/2
                                            width:parent.width-x-K.Units.largeSpacing;spacing:K.Units.smallSpacing
                                            // Medium and large cards wrap the title to two lines, between words, then
                                            // elide; a word wider than the line is elided, as in the sidebar (JOPL-0206).
                                            Txt {
                                                id:coverTitle
                                                objectName:"coverTitle"
                                                readonly property string fullText:cover.modelData ? win.label(cover.modelData) : ""
                                                readonly property int lines:win.cardSize === "medium" || win.cardSize === "large" ? 2 : 1
                                                // The column's width, not the label's, so the text never sets its own line width.
                                                text:lines > 1 ? win.fitWords(fullText,coverTitleMetrics,coverDetails.width-leftPadding-rightPadding) : fullText
                                                color:cover.artwork.ink;font.family:"serif";font.bold:true;font.pixelSize:Math.round(win.textHeight*1.77)
                                                wrapMode:lines > 1 ? Text.WordWrap : Text.NoWrap
                                                maximumLineCount:lines
                                                elide:Text.ElideRight;Layout.fillWidth:true
                                                FontMetrics {id:coverTitleMetrics;font:coverTitle.font}
                                            }
                                            RowLayout {
                                                Layout.fillWidth:true
                                                Txt {objectName:"coverCounts";text:cover.modelData ? win.bookCounts(cover.modelData).join("   ·   ") : "";color:cover.artwork.ink;Layout.fillWidth:true;wrapMode:Text.Wrap}
                                                K.Icon {source:win.themedIcon("go-next");color:cover.artwork.ink;isMask:true;Layout.preferredWidth:K.Units.iconSizes.sizeForLabels;Layout.preferredHeight:Layout.preferredWidth}
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        RowLayout {
                            id:notesHeadingRow
                            visible:shelfLine.kind === "heading"
                            x:shelfList.margin;y:3*K.Units.largeSpacing
                            width:shelfList.gridWidth
                            Heading {objectName:"notesHeading";text:qsTr("Notes")+" · "+win.contents.count;font.bold:true}
                            Rule {}
                        }
                        C.ItemDelegate {
                            id:shelfNote
                            readonly property var record:shelfLine.entry.note ?? null
                            readonly property int position:win.shelfRows.count+(shelfLine.entry.position ?? 0)
                            readonly property bool shelfEntry:true
                            visible:shelfLine.kind === "note"
                            x:shelfList.margin;y:K.Units.largeSpacing
                            width:shelfList.gridWidth
                            text:record?.title ?? ""
                            icon.name:win.themedIcon("document-open")
                            Accessible.name:text
                            Accessible.description:win.noteRowDescription(record, shelfLabel.hiddenDate)
                            C.ToolTip.text:qsTr("%1 · %2").arg(text).arg(shelfLabel.hiddenDate)
                            C.ToolTip.visible:hovered && !!shelfLabel.hiddenDate
                            contentItem:NoteRowLabel {
                                id:shelfLabel
                                spacing:shelfNote.spacing
                                note:shelfNote.record
                                text:shelfNote.text
                                iconName:shelfNote.icon.name
                                iconSize:shelfNote.icon.width
                                iconSelected:shelfNote.highlighted || shelfNote.down
                                font:shelfNote.font
                                textColor:shelfNote.highlighted || shelfNote.down ? K.Theme.highlightedTextColor : K.Theme.textColor
                                secondaryColor:shelfNote.highlighted || shelfNote.down ? K.Theme.highlightedTextColor
                                    : ReadableColor.secondary(K.Theme.textColor, K.Theme.backgroundColor)
                            }
                            onClicked:win.openBook(win.bookById(record.parent_id),record)
                            // The note's actions open as on a sidebar row; Delete moves it to the Trash.
                            Keys.onPressed: event => {
                                if (win.isMenuKey(event))
                                    event.accepted = noteMenu.show(record, shelfNote, shelfNote.width/2, shelfNote.height/2)
                                else if (win.isTrashKey(event))
                                    event.accepted = win.trashNoteFromKey(record)
                            }
                            TapHandler {
                                acceptedButtons:Qt.RightButton
                                onTapped: point => {
                                    shelfNote.forceActiveFocus(Qt.MouseFocusReason)
                                    noteMenu.show(shelfNote.record, shelfNote, point.position.x, point.position.y)
                                }
                            }
                            Keys.onTabPressed: event => {
                                event.accepted = win.focusShelfEntry(position+1) || win.leaveShelf(shelfNote, true)
                            }
                            Keys.onBacktabPressed: event => {
                                event.accepted = win.focusShelfEntry(position-1, Qt.BacktabFocusReason)
                                    || win.leaveShelf(shelfNote, false)
                            }
                            onActiveFocusChanged: {
                                if (activeFocus && record)
                                    shelfList.focusedId = record.id
                            }
                        }
                    }
                }
            }
            Rectangle {
                id:page
                objectName:"readerPage"
                visible:!win.onShelf
                Layout.fillWidth:true;Layout.fillHeight:true
                K.Theme.colorSet:K.Theme.View
                K.Theme.inherit:false
                color:K.Theme.backgroundColor
                readonly property real margin:Math.min(width*.10,4*win.u)
                // A comfortable reading measure that follows the desktop font.
                readonly property real measure:48*win.textHeight
                // Find in Note (Ctrl+F): marks the term in the open note and steps through it.
                RowLayout {
                    id:readerFind
                    objectName:"readerFindBar"
                    property bool opened:false
                    // Marks the term in the note's prose and code, folded as search folds it.
                    readonly property var highlighter: {
                        const search = opened ? SearchText.searchMatcher(readerFindField.text) : null
                        return search ? text => SearchText.matchRanges(text, search.matcher) : null
                    }
                    visible:opened && !win.editing
                    anchors.top:parent.top;anchors.left:parent.left;anchors.right:parent.right
                    anchors.margins:K.Units.smallSpacing
                    anchors.leftMargin:K.Units.largeSpacing;anchors.rightMargin:K.Units.largeSpacing
                    spacing:K.Units.smallSpacing
                    Accessible.role:Accessible.ToolBar
                    Accessible.name:qsTr("Find in note")
                    // Opens the bar with the focus in its field. A note opened from search starts
                    // with the search term.
                    function open(seed) {
                        if (!opened && seed && !readerFindField.text)
                            readerFindField.text = seed
                        opened = true
                        readerFindField.forceActiveFocus(Qt.ShortcutFocusReason)
                        readerFindField.selectAll()
                        findAgain()
                    }
                    function close() {
                        if (!opened)
                            return
                        const focused = win.within(win.activeFocusItem, readerFind)
                        opened = false
                        readerMatches.reset()
                        if (focused)
                            readerScroll.forceActiveFocus(Qt.OtherFocusReason)
                    }
                    // The marks lay out with the text, so the first match shows once they exist.
                    function findAgain() {
                        readerMatches.reset()
                        readerFindStart.tries = 0
                        if (highlighter)
                            readerFindStart.restart()
                    }
                    Timer {
                        id:readerFindStart
                        property int tries:0
                        interval:50
                        onTriggered: {
                            readerMatches.refresh()
                            if (readerMatches.count)
                                readerMatches.first()
                            else if (++tries < 20)
                                restart()
                        }
                    }
                    Connections {
                        target:win
                        function onCurrentChanged() {
                            if (readerFind.opened)
                                readerFind.findAgain()
                        }
                    }
                    K.SearchField {
                        id:readerFindField
                        objectName:"readerFindField"
                        Layout.fillWidth:true
                        Layout.maximumWidth:24*win.u
                        autoAccept:false
                        placeholderText:qsTr("Find in note…")
                        Accessible.name:qsTr("Find in note")
                        Accessible.description:readerMatches.status
                        onTextChanged:readerFind.findAgain()
                        onAccepted:readerMatches.next()
                        Keys.onPressed: event => {
                            if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                                    && event.modifiers & Qt.ShiftModifier) {
                                readerMatches.previous()
                                event.accepted = true
                            }
                        }
                    }
                    Txt {
                        objectName:"readerFindStatus"
                        visible:!!readerFindField.text
                        font:win.smallFont
                        text:readerMatches.status
                    }
                    Item {Layout.fillWidth:true}
                    Action {
                        objectName:"readerFindPrevious"
                        display:C.AbstractButton.IconOnly
                        enabled:readerMatches.count > 0
                        text:qsTr("Previous match")
                        icon.name:win.themedIcon("go-up-search")
                        Accessible.name:text
                        C.ToolTip.text:win.withShortcut(text, readerFindPreviousShortcut)
                        C.ToolTip.visible:hovered || visualFocus
                        onClicked:readerMatches.previous()
                    }
                    Action {
                        objectName:"readerFindNext"
                        display:C.AbstractButton.IconOnly
                        enabled:readerMatches.count > 0
                        text:qsTr("Next match")
                        icon.name:win.themedIcon("go-down-search")
                        Accessible.name:text
                        C.ToolTip.text:win.withShortcut(text, readerFindNextShortcut)
                        C.ToolTip.visible:hovered || visualFocus
                        onClicked:readerMatches.next()
                    }
                    Action {
                        objectName:"readerFindClose"
                        display:C.AbstractButton.IconOnly
                        text:qsTr("Close find bar")
                        icon.name:win.themedIcon("dialog-close")
                        Accessible.name:text
                        C.ToolTip.text:text
                        C.ToolTip.visible:hovered || visualFocus
                        onClicked:readerFind.close()
                    }
                }
                MatchNavigator {
                    id:readerMatches
                    objectName:"readerMatches"
                    sections:readerSections
                    view:readerScroll.contentItem as Flickable
                    topMargin:3*win.textHeight
                }
                ReadingScroll {
                    id:readerScroll;objectName:"readerScroll"
                    anchors.left:parent.left;anchors.right:parent.right;anchors.bottom:parent.bottom
                    anchors.top:readerFind.visible ? readerFind.bottom : parent.top
                    anchors.topMargin:readerFind.visible ? K.Units.smallSpacing : 0
                    visible:!win.editing
                    Accessible.name:qsTr("Note")
                    ColumnLayout {
                        id:readerContent
                        width:readerScroll.availableWidth;spacing:0
                        // A right click on the note opens its actions. It takes only the right
                        // button, so a left drag still selects the note's text.
                        TapHandler {
                            objectName:"readerMenuHandler"
                            acceptedButtons:Qt.RightButton
                            enabled:!!win.current && !win.editing
                            onTapped: point => noteMenu.show(win.current, readerContent, point.position.x, point.position.y)
                        }
                        ColumnLayout {
                            objectName:"readerColumn"
                            Layout.fillWidth:true;Layout.maximumWidth:page.measure;Layout.margins:page.margin
                            // The column keeps the measure and sits in the middle of the note pane, beside
                            // the sidebar or without it, so F9 does not move the text sideways (JOPL-0202).
                            Layout.alignment:Qt.AlignHCenter
                            spacing:K.Units.gridUnit
                            Caption {
                                objectName:"noteDate"
                                font.pointSize:win.font.pointSize
                                text:win.readerNote?.updated_time>0
                                    ? qsTr("Updated %1").arg(Qt.formatDate(new Date(win.readerNote.updated_time),"d MMMM yyyy"))
                                    : win.sourceName
                            }
                            BigTitle {
                                Layout.fillWidth:true;wrapMode:Text.Wrap
                                Layout.bottomMargin:K.Units.largeSpacing
                                text:win.readerNote ? (win.readerNote.title || qsTr("Untitled note"))
                                    : win.emptyNotebook ? qsTr("Empty notebook") : qsTr("Select a note")
                            }
                            Rule {}
                            StatusText {
                                id:openingNoteStatus
                                objectName:"openingNote"
                                visible:!!win.openingNote && !win.noteOpenFailed
                                text:qsTr("Opening note…")
                                Announcer {target:openingNoteStatus}
                            }
                            Alert {
                                objectName:"noteOpenError"
                                visible:win.noteOpenFailed
                                Layout.fillWidth:true
                                text:win.problem
                            }
                            Button {
                                id:retryOpen
                                objectName:"noteOpenRetry"
                                visible:win.noteOpenFailed;enabled:!win.pending
                                text:qsTr("Retry");icon.name:win.themedIcon("view-refresh")
                                onClicked:win.retryNoteOpen()
                            }
                            K.InlineMessage {
                                objectName:"readOnlyNotice"
                                Layout.fillWidth:true
                                visible:!!win.readOnlyText && !win.editing
                                type:K.MessageType.Information
                                text:win.readOnlyText
                                actions: [
                                    K.Action {
                                        text:qsTr("Open in Joplin")
                                        icon.name:win.themedIcon("document-open")
                                        visible:win.canOpenInJoplin
                                        onTriggered:win.openInJoplin(win.current.id)
                                    }
                                ]
                            }
                            Txt {
                                visible:!!win.current && typeof win.current.body !== "string" && !win.problem
                                Layout.fillWidth:true;wrapMode:Text.Wrap
                                text:qsTr("This note’s content is unavailable in Faristol.")
                            }
                            NoteSections {
                                id:readerSections
                                note:win.readerBodyNote
                                view:readerScroll.contentItem as Flickable
                                keyboardLinks:true
                                highlighter:readerFind.highlighter
                                onLinkActivated: link=>win.followLink(link)
                                onLinkFocused: (text, area)=>win.reveal(readerScroll.contentItem, text, area.y, area.height)
                            }
                            Button {id:writeFirstNote;objectName:"writeFirstNote";visible:win.emptyNotebook&&!win.pending&&!win.readerNote&&win.canSaveNotes;text:qsTr("Write the first note");icon.name:win.themedIcon("document-new");onClicked:win.edit(true)}
                        }
                    }
                }
                // The draft keeps the reader's column and heading hierarchy.
                ColumnLayout {
                    id:draftColumn
                    objectName:"draftColumn"
                    visible:win.editing
                    // A reader request can leave the hidden draft controls in their current style.
                    readonly property bool draftEnabled:!win.editing || !win.pending
                    x:Math.max(page.margin, (page.width-width)/2);y:page.margin
                    width:Math.min(page.width-2*page.margin,page.measure);height:page.height-2*page.margin
                    spacing:K.Units.gridUnit
                    // The title uses the reader's title scale. On a short page with a large font it shrinks,
                    // so the note text keeps at least the title's height (JOPL-0146): the title gets at
                    // most half of the height left by the other rows. A serif line is up to 1.6 times its
                    // pixel size tall, plus the field's padding.
                    readonly property real chromeHeight:draftContext.implicitHeight+draftTools.implicitHeight+4*spacing+1
                        +(reloadedDraftNotice.visible ? reloadedDraftNotice.implicitHeight+spacing : 0)
                        +(attachStatus.visible ? attachStatus.implicitHeight+spacing : 0)
                    readonly property int titlePixelSize:Math.round(Math.min(win.textHeight*3.4,
                        Math.max(win.textHeight,((height-chromeHeight)/2-titleInput.topPadding-titleInput.bottomPadding)/1.6)))
                    Txt {
                        id:draftContext
                        objectName:"draftContext"
                        Layout.fillWidth:true;elide:Text.ElideRight
                        color:ReadableColor.secondary(K.Theme.textColor, K.Theme.backgroundColor)
                        text:(win.creating?qsTr("New note in %1"):qsTr("Editing in %1")).arg(win.book?win.label(win.book):"")
                    }
                    // After a reload the editor shows the current version; the replaced draft stays recoverable.
                    K.InlineMessage {
                        id:reloadedDraftNotice
                        objectName:"reloadedDraftNotice"
                        Layout.fillWidth:true
                        visible:!!win.reloadedDraft
                        type:K.MessageType.Information
                        text:qsTr("This is the current version of the note. Your draft is kept: reapply it or copy it.")
                        actions: [
                            K.Action {
                                objectName:"reapplyDraft"
                                text:qsTr("Reapply draft")
                                icon.name:win.themedIcon("edit-undo")
                                enabled:draftColumn.draftEnabled
                                onTriggered:win.reapplyDraft()
                            },
                            K.Action {
                                objectName:"copyDraft"
                                text:qsTr("Copy draft")
                                icon.name:win.themedIcon("edit-copy")
                                onTriggered:draftCopy.copyAll()
                            }
                        ]
                    }
                    // Holds the replaced draft text for the clipboard.
                    TextEdit {
                        id:draftCopy
                        visible:false
                        text:win.reloadedDraft?.body ?? ""
                        function copyAll(){selectAll();copy();deselect()}
                    }
                    C.TextField {
                        id:titleInput;objectName:"draftTitle"
                        Layout.fillWidth:true
                        // Align the title text with the column, as in the reader.
                        leftPadding:K.Units.smallSpacing;rightPadding:K.Units.smallSpacing
                        Layout.leftMargin:-leftPadding;Layout.rightMargin:-rightPadding
                        font.family:"serif";font.pixelSize:draftColumn.titlePixelSize;font.weight:Font.Normal
                        color:enabled ? K.Theme.textColor : K.Theme.disabledTextColor
                        // An empty title shows, in italics, the title that Save takes from the body.
                        placeholderText:win.derivedTitle || qsTr("Note title");enabled:draftColumn.draftEnabled
                        font.italic:!text && !!win.derivedTitle
                        Accessible.name:qsTr("Note title")
                        Accessible.description:win.derivedTitle
                            ? qsTr("Empty. Saving uses “%1” from the note text.").arg(win.derivedTitle) : ""
                        KeyNavigation.tab:formatBar.firstControl
                        background:Rectangle {
                            objectName:"draftTitleFrame"
                            color:"transparent";radius:K.Units.cornerRadius
                            border.width:titleInput.activeFocus ? 2 : 1
                            border.color:titleInput.activeFocus ? K.Theme.focusColor
                                : titleInput.hovered ? K.Theme.hoverColor : "transparent"
                        }
                    }
                    Rule {}
                    // A row for the formatting controls (JOPL-0046). The labeled Markdown source
                    // button shows the editor's mode, so the row has no caption; the body's
                    // accessible name still names the mode.
                    RowLayout {
                        id:draftTools
                        objectName:"draftTools"
                        Layout.fillWidth:true;spacing:K.Units.mediumSpacing
                        MarkdownFormatBar {
                            id:formatBar;objectName:"formatBar"
                            Layout.fillWidth:true
                            editor:bodyInput;enabled:draftColumn.draftEnabled;hideIcons:win.refreshingIcons
                            smallFont:win.smallFont
                            // The link picker finds notes as the main search does (JOPL-0189).
                            searchesNotes:true
                            noteMatches:win.linkMatches
                            onNoteQueryChanged:win.runLinkSearch()
                            onAttachRequested:attachFileDialog.choose(bodyInput.activeArea.cursorPosition)
                        }
                    }
                    // Shows the note formatted as the reader shows it and saves Markdown (JOPL-0132).
                    MarkdownEditor {
                        id:bodyInput;objectName:"draftBody";enabled:draftColumn.draftEnabled;hideIcons:win.refreshingIcons
                        // A switch would lose the links of files that are still being added.
                        busy:win.attaching
                        onModeToggled:editorPrefs.setValue("mode", bodyInput.mode)
                        Layout.fillWidth:true;Layout.fillHeight:true
                        font:win.font
                        textScale:win.textScale
                        // Align the text with the column, as in the reader; the padding holds the focus frame.
                        leftPadding:2*K.Units.largeSpacing;rightPadding:leftPadding
                        Layout.leftMargin:-leftPadding;Layout.rightMargin:-rightPadding
                        topPadding:K.Units.largeSpacing+K.Units.smallSpacing;bottomPadding:topPadding
                        placeholderText:qsTr("Write your note…")
                        Accessible.name:rawMode ? qsTr("Markdown source") : qsTr("Note text")
                        color:enabled ? K.Theme.textColor : K.Theme.disabledTextColor
                        // Drag a file into the editor to attach it (JOPL-0133).
                        onFilesDropped:(urls, position)=>win.attachFiles(urls, position)
                        // Paste an image to attach it.
                        onFilesPasted:(urls, position)=>win.attachFiles(urls, position)
                        // Files dropped in the Flatpak come through the FileTransfer portal (issue #43).
                        dropResolver:win.viewLibrary
                        // Resource images show as images (JOPL-0185).
                        resources:win.viewLibrary
                    }
                    // Shows that dropped files are being stored, until each link is in the note.
                    RowLayout {
                        id:attachStatus
                        objectName:"attachStatus"
                        Layout.fillWidth:true;spacing:K.Units.smallSpacing
                        visible:win.attaching
                        C.BusyIndicator {running:attachStatus.visible;Layout.preferredWidth:K.Units.iconSizes.smallMedium;Layout.preferredHeight:Layout.preferredWidth;Accessible.ignored:true}
                        Txt {
                            id:attachStatusText
                            objectName:"attachStatusText"
                            Layout.fillWidth:true;elide:Text.ElideMiddle
                            text:win.attachments.length === 1 ? qsTr("Attaching “%1”…").arg(win.attachments[0].name)
                                : qsTr("Attaching %n files…", "", win.attachments.length)
                            Accessible.role:Accessible.StatusBar;Accessible.name:text
                        }
                        Announcer {target:attachStatusText}
                    }
                }
            }
        }
        RowLayout {
            id:searchPanes
            readonly property bool previewOnly:win.narrow && win.searchPreviewRequested && !!win.selectedSearchResult
            visible:win.searchActive
            Layout.fillWidth:true
            Layout.fillHeight:true
            spacing:0
            Connections {
                target:win
                function onNarrowChanged() {
                    if (win.narrow && !searchPanes.previewOnly) {
                        if (win.contains(searchPreviewPane, win.activeFocusItem))
                            findBox.forceActiveFocus(Qt.OtherFocusReason)
                    } else if (!win.narrow && backFromSearchPreview.activeFocus)
                        openSearchSelection.forceActiveFocus(Qt.OtherFocusReason)
                    else if (!win.narrow && showSearchPreviewAction.activeFocus)
                        findBox.forceActiveFocus(Qt.OtherFocusReason)
                }
            }

            ColumnLayout {
                id:resultsPane
                readonly property color resultText:K.Theme.textColor
                readonly property color secondaryText:ReadableColor.secondary(K.Theme.textColor, K.Theme.backgroundColor)
                readonly property color selectedText:K.Theme.highlightedTextColor
                visible:!searchPanes.previewOnly
                Layout.fillWidth:win.narrow
                // The Search design gives results about a third of the workspace.
                Layout.preferredWidth:Math.max(win.width*.35, 20*win.u)
                Layout.fillHeight:true
                spacing:0
                RowLayout {
                    Layout.fillWidth:true
                    Layout.margins:K.Units.largeSpacing
                    // Keep the summary row's height when there is no query.
                    Layout.minimumHeight:win.textHeight
                    spacing:K.Units.largeSpacing
                    StatusText {
                        objectName:"searchResultCount"
                        visible:!!win.query
                        font.bold:true
                        text:win.resultCountText(win.searchCount, win.searchState === "complete" && !win.searchTitlesOnly && win.searchCountKnown)
                    }
                    Caption {
                        objectName:"searchScopeLabel"
                        Layout.fillWidth:true
                        visible:!!win.query && !win.canScopeSearch
                        elide:Text.ElideRight
                        text:qsTr("All notebooks")
                    }
                    // The scope: All notebooks, or the notebook where search started and the
                    // notebooks below it. Changing it runs the search again.
                    C.ComboBox {
                        id:searchScopeBox
                        objectName:"searchScope"
                        visible:win.canScopeSearch
                        Layout.fillWidth:true
                        Layout.maximumWidth:implicitWidth
                        Accessible.name:qsTr("Search in")
                        model:[qsTr("All notebooks"),
                               win.searchScopeBook ? qsTr("In %1").arg(win.label(win.searchScopeBook)) : ""]
                        currentIndex:win.searchInNotebook ? 1 : 0
                        onActivated: index => {
                            win.setSearchInNotebook(index === 1)
                            currentIndex = Qt.binding(() => win.searchInNotebook ? 1 : 0)
                            findBox.forceActiveFocus(Qt.OtherFocusReason)
                        }
                    }
                }
                Rule {}
                C.ScrollView {
                    id:resultsScroll
                    objectName:"searchResultsScroll"
                    Layout.fillWidth:true
                    Layout.fillHeight:true
                    clip:true
                    C.ScrollBar.horizontal.policy:C.ScrollBar.AlwaysOff
                    // The list makes and reuses rows near the view only, so a broad search shows its
                    // first page at once and scrolls without a delegate for each result (JOPL-0210).
                    ListView {
                        id:resultsList
                        objectName:"searchResultsList"
                        model:win.searchHits
                        reuseItems:true
                        // The next page of results loads as the list reaches its end (JOPL-0209).
                        onAtYEndChanged: if (atYEnd) win.loadMoreSearchResults()
                        onContentHeightChanged: if (atYEnd) win.loadMoreSearchResults()
                        boundsBehavior:Flickable.StopAtBounds
                        header:Item {
                            width:resultsList.width
                            implicitHeight:resultsHeader.implicitHeight+K.Units.smallSpacing
                            ColumnLayout {
                                id:resultsHeader
                                x:K.Units.largeSpacing
                                width:Math.max(0, parent.width - 2*x)
                                spacing:K.Units.smallSpacing

                                Item {Layout.preferredHeight:K.Units.smallSpacing}
                                Txt {
                                    Layout.fillWidth:true
                                    visible:!win.query || !win.searchCount
                                    wrapMode:Text.Wrap
                                    text:!win.query ? qsTr("Enter a note title, notebook name, or phrase.")
                                         : win.searchState === "complete" && !win.searchTitlesOnly ? qsTr("No matches.") : qsTr("No matches so far.")
                                }
                                K.InlineMessage {
                                    id:searchLoadMessage
                                    objectName:"searchLoadMessage"
                                    Layout.fillWidth:true
                                    visible:!!win.query && (win.searchState !== "complete" || win.searchTitlesOnly)
                                    type:win.searchState === "failed" ? K.MessageType.Warning : K.MessageType.Information
                                    text:win.searchState === "failed" ? qsTr("Some note contents could not be loaded.")
                                         : win.searchTitlesOnly ? qsTr("Searching note titles only until the search index is ready.")
                                         : qsTr("Loading note contents…")
                                    Accessible.role:win.searchState === "failed" ? Accessible.AlertMessage : Accessible.StatusBar
                                    Accessible.name:text
                                    Announcer {target:searchLoadMessage}
                                    // Kirigami reflows even hidden actions when the message wraps.
                                    actions:win.searchState === "failed" ? [retrySearchAction] : []
                                    K.Action {
                                        id:retrySearchAction
                                        text:qsTr("Retry")
                                        icon.name:win.themedIcon("view-refresh")
                                        onTriggered:win.retrySearch()
                                    }
                                }
                            }
                        }
                        delegate:Loader {
                            id:resultRow
                            required property var modelData
                            required property int index
                            property bool pooled:false
                            objectName:"searchResultDelegate"
                            width:resultsList.width
                            // Keep estimated space while each row builds over event-loop turns.
                            height:item?.implicitHeight ?? 4*win.textHeight
                            asynchronous:true
                            visible:!pooled && status === Loader.Ready
                            ListView.onPooled:pooled = true
                            ListView.onReused:pooled = false

                            sourceComponent:ColumnLayout {
                                id:hit
                                readonly property var modelData:resultRow.modelData
                                readonly property int index:resultRow.index
                                // The first note and the first notebook start their group under a heading.
                                readonly property bool groupStart:index === 0 || index === win.searchResults.notes.length
                                // Keep the visual inset inside the row the list places at x 0.
                                readonly property real inset:K.Units.largeSpacing
                                spacing:0
                                Loader {
                                    active:hit.groupStart
                                    visible:active
                                    Layout.fillWidth:true
                                    Layout.leftMargin:hit.inset
                                    Layout.rightMargin:hit.inset
                                    Layout.topMargin:hit.index ? K.Units.smallSpacing : 0
                                    sourceComponent:RowLayout {
                                        Heading {objectName:"searchGroupHeading";text:hit.modelData.kind === "note" ? qsTr("Notes") : qsTr("Notebooks");font.bold:true}
                                        Rule {}
                                    }
                                }
                                C.ItemDelegate {
                                    id:result
                                    readonly property var modelData:hit.modelData
                                    objectName:"searchResultRow"
                                    Layout.fillWidth:true
                                    Layout.leftMargin:hit.inset
                                    Layout.rightMargin:hit.inset
                                    focusPolicy:Qt.NoFocus
                                    highlighted:win.isSearchSelected(modelData)
                                    Accessible.selected:highlighted
                                    readonly property string titlePrefix: modelData.emoji ? modelData.emoji + " " : ""
                                    readonly property bool selectedColors: highlighted || down
                                    readonly property color foreground: selectedColors ? resultsPane.selectedText : resultsPane.resultText
                                    // Matches keep the row's text colour, which always contrasts with the row
                                    // background; bold and underline mark them (JOPL-0144).
                                    readonly property color matchColor: foreground
                                    text:win.searchResultTitle(modelData)
                                    Accessible.description:modelData.path
                                    C.ToolTip.visible:hovered && resultPath.truncated
                                    C.ToolTip.text:modelData.path
                                    onClicked: {
                                        win.selectSearchResult(modelData)
                                        if (win.narrow)
                                            win.showSearchPreview(Qt.OtherFocusReason)
                                        else
                                            findBox.forceActiveFocus(Qt.MouseFocusReason)
                                    }
                                    contentItem:ColumnLayout {
                                        spacing:K.Units.smallSpacing/2
                                        // Use the window's font and pane colors so each row does not
                                        // need to look up the system font for each piece of text.
                                        Text {
                                            Layout.fillWidth:true
                                            horizontalAlignment:Text.AlignLeft
                                            font.family:win.font.family
                                            font.pointSize:win.font.pointSize
                                            font.bold:true
                                            textFormat:Text.StyledText
                                            elide:Text.ElideRight
                                            color:result.foreground
                                            text:win.highlightedSearchText(result.modelData.title, result.modelData.matchRanges.title,
                                                                           result.matchColor, result.titlePrefix)
                                        }
                                        Text {
                                            Layout.fillWidth:true
                                            visible:!!text
                                            id:resultPath
                                            horizontalAlignment:Text.AlignLeft
                                            font.family:win.font.family
                                            font.pointSize:win.font.pointSize*.85
                                            textFormat:Text.PlainText
                                            elide:Text.ElideMiddle
                                            color:result.selectedColors ? result.foreground : resultsPane.secondaryText
                                            text:result.modelData.path
                                        }
                                        Text {
                                            Layout.fillWidth:true
                                            visible:!!text
                                            horizontalAlignment:Text.AlignLeft
                                            font:win.font
                                            wrapMode:Text.Wrap
                                            // Excerpts show at most two lines.
                                            maximumLineCount:2
                                            elide:Text.ElideRight
                                            color:result.foreground
                                            textFormat:Text.StyledText
                                            text:result.modelData.kind === "notebook"
                                                 ? (result.modelData.directNoteCount === 1 ? qsTr("1 direct note")
                                                    : qsTr("%1 direct notes").arg(result.modelData.directNoteCount))
                                                 : win.highlightedSearchText(result.modelData.excerpt, result.modelData.matchRanges.excerpt, result.matchColor)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
            K.Separator {visible:!win.narrow;Layout.fillHeight:true}
            Rectangle {
                id:searchPreviewPane
                visible:!win.narrow || searchPanes.previewOnly
                Layout.fillWidth:true
                Layout.fillHeight:true
                Layout.minimumWidth:0
                K.Theme.colorSet:K.Theme.View
                K.Theme.inherit:false
                color:K.Theme.backgroundColor

                ColumnLayout {
                    anchors.fill:parent
                    spacing:0

                    RowLayout {
                        Layout.fillWidth:true
                        Layout.margins:K.Units.smallSpacing
                        Layout.leftMargin:K.Units.largeSpacing
                        Layout.rightMargin:K.Units.largeSpacing
                        Action {
                            id:backFromSearchPreview
                            objectName:"backFromSearchPreview"
                            visible:win.narrow
                            text:qsTr("Results")
                            icon.name:win.themedIcon("go-previous")
                            onClicked: {
                                win.searchPreviewRequested = false
                                findBox.forceActiveFocus(Qt.OtherFocusReason)
                            }
                        }
                        // "Preview", or the note's title and notebook once the preview scrolls past them.
                        Txt {
                            objectName:"searchPreviewHeading"
                            readonly property bool pastTitle:!!win.searchPreviewNote
                                && previewScroll.contentItem.contentY > previewTitle.y + previewTitle.height
                            Layout.fillWidth:true
                            visible:!win.narrow
                            color:win.secondaryTextColor
                            elide:Text.ElideRight
                            text:pastTitle ? qsTr("%1 · %2").arg(previewTitle.text).arg(previewPath.text) : qsTr("Preview")
                        }
                        Item {visible:win.narrow;Layout.fillWidth:true}
                        // The body matches of the previewed note: the count, and steps between them.
                        Txt {
                            objectName:"searchPreviewMatches"
                            visible:previewMatches.count > 0
                            font:win.smallFont
                            text:previewMatches.status
                        }
                        Action {
                            objectName:"previousPreviewMatch"
                            visible:previewMatches.count > 0
                            display:C.AbstractButton.IconOnly
                            text:qsTr("Previous match")
                            icon.name:win.themedIcon("go-up-search")
                            Accessible.name:text
                            C.ToolTip.text:text
                            C.ToolTip.visible:hovered || visualFocus
                            onClicked:previewMatches.previous()
                        }
                        Action {
                            objectName:"nextPreviewMatch"
                            visible:previewMatches.count > 0
                            display:C.AbstractButton.IconOnly
                            text:qsTr("Next match")
                            icon.name:win.themedIcon("go-down-search")
                            Accessible.name:text
                            C.ToolTip.text:text
                            C.ToolTip.visible:hovered || visualFocus
                            onClicked:previewMatches.next()
                        }
                        Button {
                            id:openSearchSelection
                            objectName:"openSearchSelection"
                            visible:!!win.selectedSearchResult
                            text:win.selectedSearchResult?.kind === "notebook" ? qsTr("Open notebook") : qsTr("Open note")
                            icon.name:win.themedIcon("document-open")
                            onClicked:win.openSearchResult(win.selectedSearchResult)
                        }
                    }
                    Rule {}
                    MatchNavigator {
                        id:previewMatches
                        objectName:"previewMatches"
                        sections:previewSections
                        // The title marks matches too, so the count and the steps include it.
                        leading:[previewTitle]
                        view:previewScroll.contentItem as Flickable
                        topMargin:3*win.textHeight
                    }
                    ReadingScroll {
                        id:previewScroll
                        objectName:"searchPreviewScroll"
                        Accessible.name:qsTr("Note preview")
                        // An inset reading column, as in the Search design and the reader.
                        readonly property real inset:Math.min(width*.06, 2*win.u)
                        Layout.fillWidth:true
                        Layout.fillHeight:true
                        clip:true
                        contentHeight:previewColumn.implicitHeight + 2*inset

                        ColumnLayout {
                            id:previewColumn
                            x:previewScroll.inset
                            y:previewScroll.inset
                            width:Math.max(0, Math.min(previewScroll.availableWidth - 2*x, 40*win.textHeight))
                            spacing:K.Units.largeSpacing

                            RowLayout {
                                Layout.fillWidth:true
                                visible:!!win.selectedSearchResult
                                Jacket {
                                    objectName:"searchPreviewSwatch"
                                    readonly property var artwork:win.previewBook ? win.artworkFor(win.previewBook) : null
                                    visible:!!artwork
                                    // A compact identity mark beside the path, not a cover.
                                    Layout.preferredWidth:Math.round(1.5*K.Units.iconSizes.sizeForLabels)
                                    Layout.preferredHeight:K.Units.iconSizes.sizeForLabels
                                    motif:artwork?.motif ?? 0
                                    paper:artwork?.paper ?? K.Theme.backgroundColor
                                    ink:artwork?.ink ?? K.Theme.textColor
                                    spot:artwork?.spot ?? K.Theme.highlightColor
                                    imageSource:artwork?.imageSource ?? ""
                                    imageWidthLimit:160
                                }
                                Caption {
                                    id:previewPath
                                    objectName:"searchPreviewPath"
                                    Layout.fillWidth:true
                                    wrapMode:Text.Wrap
                                    text:win.previewBook ? win.path(win.previewBook) : qsTr("Notebook unavailable")
                                }
                            }
                            MarkedTitle {
                                id:previewTitle
                                objectName:"searchPreviewTitle"
                                Layout.fillWidth:true
                                visible:!!win.selectedSearchResult
                                highlighter:win.previewHighlighter
                                text:(win.searchPreviewNote?.title ?? win.selectedSearchResult?.title ?? "")
                                     || qsTr("Untitled note")
                            }
                            Rule {visible:!!win.selectedSearchResult}
                            StatusText {
                                id:searchPreviewLoadingStatus
                                objectName:"searchPreviewLoading"
                                visible:win.searchPreviewLoading
                                text:qsTr("Loading note preview…")
                                Announcer {target:searchPreviewLoadingStatus}
                            }
                            Alert {
                                objectName:"searchPreviewError"
                                Layout.fillWidth:true
                                visible:!!win.searchPreviewError
                                text:win.searchPreviewError
                            }
                            Action {
                                objectName:"searchPreviewRetry"
                                visible:!!win.searchPreviewError
                                text:qsTr("Retry")
                                icon.name:win.themedIcon("view-refresh")
                                onClicked:win.loadSearchPreview(win.selectedSearchResult)
                            }
                            Txt {
                                Layout.fillWidth:true
                                visible:!!win.searchPreviewNote && typeof win.searchPreviewNote.body !== "string"
                                wrapMode:Text.Wrap
                                text:qsTr("This note’s content is unavailable in Faristol.")
                            }
                            // The reader's sections, with inert links. Code blocks keep their Copy
                            // action, so a found command can be copied from the preview.
                            NoteSections {
                                id:previewSections
                                note:win.searchPreviewNote
                                view:previewScroll.contentItem as Flickable
                                bodyName:"searchPreviewBody"
                                highlighter:win.previewHighlighter
                            }
                            ColumnLayout {
                                id:previewContents
                                readonly property var folder:win.selectedSearchResult?.kind === "notebook" ? win.previewBook : null
                                readonly property var lines:win.viewLibrary.previewLines
                                Layout.fillWidth:true
                                visible:!!folder
                                spacing:0
                                // The previewed notebook's child notebooks, then its notes, in a list
                                // that makes rows near the preview's view only (JOPL-0215). The rows
                                // scroll with the preview: the list is as tall as the part of them
                                // that the preview shows and follows its scroll position.
                                Item {
                                    id:previewContentsArea
                                    readonly property Flickable outer:previewScroll.contentItem as Flickable
                                    // Every row is as tall as this one, so the list's height is exact.
                                    readonly property real rowHeight:rowProbe.implicitHeight
                                    // The top of the rows in the preview's content.
                                    readonly property real rowsTop:previewColumn.y+previewContents.y
                                    Layout.fillWidth:true
                                    Layout.preferredHeight:previewContents.folder ? previewContents.lines.count*rowHeight : 0
                                    C.ItemDelegate {id:rowProbe;visible:false;text:"X";icon.name:win.themedIcon("folder")}
                                    ReuseListView {
                                        id:previewContentsList
                                        objectName:"previewContentsList"
                                        // The part of the rows inside the preview's view.
                                        readonly property real shownTop:Math.max(0, Math.min(previewContentsArea.outer.contentY - previewContentsArea.rowsTop,
                                                                                             previewContentsArea.height - height))
                                        width:parent.width
                                        y:shownTop
                                        height:Math.min(previewContentsArea.height, previewContentsArea.outer.height)
                                        contentY:shownTop
                                        interactive:false
                                        rows:previewContents.folder ? previewContents.lines : null
                                        delegate:C.ItemDelegate {
                                            id:previewRow
                                            // "folders" with one notebook, or "note"; see ShelfRows.
                                            required property string kind
                                            required property var entry
                                            required property int index
                                            readonly property var modelData:(kind === "folders" ? entry.folders?.[0] : entry.note) ?? null
                                            readonly property bool previewEntry:true
                                            readonly property bool notebook:kind === "folders"
                                            width:ListView.view.width
                                            height:previewContentsArea.rowHeight
                                            objectName:"previewContentsRow"
                                            ListView.onPooled:visible = false
                                            ListView.onReused:visible = true
                                            text:!modelData ? "" : notebook ? win.label(modelData) : modelData.title
                                            icon.name:win.themedIcon(notebook ? "folder" : "document-open")
                                            Accessible.description:notebook ? qsTr("Notebook") : qsTr("Note")
                                            onClicked:win.openSearchResult({kind:notebook ? "notebook" : "note", id:modelData.id})
                                            onActiveFocusChanged:if (activeFocus) win.revealPreviewRow(index)
                                            // The list creates only the rows near the preview's view, so Tab and
                                            // Shift+Tab step through the rows here and leave them after the last.
                                            Keys.onTabPressed: event => {
                                                event.accepted = win.focusPreviewRow(index+1) || win.leavePreviewRows(previewRow, true)
                                            }
                                            Keys.onBacktabPressed: event => {
                                                event.accepted = win.focusPreviewRow(index-1, Qt.BacktabFocusReason)
                                                    || win.leavePreviewRows(previewRow, false)
                                            }
                                        }
                                    }
                                }
                                Txt {
                                    visible:!previewContents.lines.count
                                    text:qsTr("Empty notebook")
                                }
                            }
                        }
                    }
                }
            }
        }
        C.Control {
            objectName:"statusBar"
            Layout.fillWidth:true
            padding:0
            background:Rectangle {color:Qt.alpha(K.Theme.backgroundColor, 1)}
            contentItem:ColumnLayout {
                spacing:0
                Rule {}
                RowLayout {
                    Layout.fillWidth:true;Layout.leftMargin:K.Units.largeSpacing;Layout.rightMargin:K.Units.largeSpacing
                    Layout.topMargin:K.Units.smallSpacing;Layout.bottomMargin:K.Units.smallSpacing
                    // With no library open (the first-run page), the status bar names no library.
                    K.Icon {
                        objectName:"libraryIcon"
                        visible:!!win.libraryLabel
                        source:win.themedIcon(win.serviceLibrary?"network-connect":"folder")
                        Layout.preferredWidth:K.Units.iconSizes.sizeForLabels;Layout.preferredHeight:Layout.preferredWidth
                    }
                    Txt {
                        id:libraryName
                        objectName:"libraryName"
                        visible:!!text
                        text:win.libraryLabel
                        font:win.smallFont
                        elide:Text.ElideMiddle
                        Layout.maximumWidth:Math.max(8*win.u, implicitWidth)
                        Layout.fillWidth:false
                        Accessible.name:text
                        Accessible.description:win.librarySource === LibrarySource.Folder ? win.syncFolderPath : ""
                        HoverHandler {id:libraryNameHover}
                        C.ToolTip.visible:libraryNameHover.hovered && !!win.syncFolderPath && win.librarySource === LibrarySource.Folder
                        C.ToolTip.text:win.syncFolderPath
                    }
                    Item {Layout.fillWidth:true}
                    // The API server and MCP endpoint state (issue #22). The on and off icons have
                    // different shapes, so the state does not depend on colour alone.
                    ServerIndicator {
                        objectName:"apiServerIndicator"
                        serverOn:!!win.faristolApiHost?.running
                        text:qsTr("API")
                        onName:qsTr("API server on")
                        offName:qsTr("API server off")
                        address:serverOn ? String(win.faristolApiHost.listeningUrl) : ""
                    }
                    ServerIndicator {
                        objectName:"mcpServerIndicator"
                        serverOn:!!win.faristolApiHost?.running && !!win.faristolApiHost?.mcpEnabled
                        text:qsTr("MCP")
                        onName:qsTr("MCP server on")
                        offName:qsTr("MCP server off")
                        address:serverOn ? String(win.faristolApiHost.mcpUrl) : ""
                    }
                    Txt {objectName:"shortcutHint";text:win.shortcutHint;font:win.smallFont}
                }
            }
        }
    }
    K.InlineMessage {
        id:confirmationMessage
        objectName:"confirmation"
        visible:!!win.confirmation
        type:K.MessageType.Positive
        text:win.confirmation
        Accessible.role:Accessible.StatusBar;Accessible.name:text
        anchors.horizontalCenter:parent.horizontalCenter
        // Above the Undo message while that shows.
        anchors.bottom:trashUndo.visible ? trashUndo.top : parent.bottom
        anchors.bottomMargin:trashUndo.visible ? K.Units.smallSpacing : 2*K.Units.gridUnit
        // InlineMessage has no implicit width. Allow for the icon, the large gap before
        // the text and a small gap on each side inside the themed padding.
        width:Math.min(Math.ceil(confirmationMetrics.advanceWidth)+K.Units.iconSizes.smallMedium
                       +K.Units.largeSpacing+2*K.Units.smallSpacing+leftPadding+rightPadding,parent.width-2*K.Units.gridUnit)
        TextMetrics {id:confirmationMetrics;font:confirmationMessage.font;text:confirmationMessage.text}
    }
    Timer {id:confirmationTimer;interval:2*K.Units.humanMoment;onTriggered:win.confirmation=""}
    // The Undo message after a trash, and the result of Undo (issue #18). A new trash replaces
    // it; it hides when the person closes it or after its timeout, which waits while the pointer
    // is over it or it has the focus (see trashUndoHeld). The close button hides it without a
    // binding, so showTrashNotice shows it.
    K.InlineMessage {
        id:trashUndo
        objectName:"trashUndo"
        visible:false
        type:win.trashNotice?.undoable ? K.MessageType.Information : K.MessageType.Positive
        text:win.trashNotice?.text ?? ""
        showCloseButton:true
        Accessible.role:Accessible.StatusBar;Accessible.name:win.trashNotice?.spoken ?? ""
        anchors.horizontalCenter:parent.horizontalCenter
        anchors.bottom:parent.bottom;anchors.bottomMargin:2*K.Units.gridUnit
        width:Math.min(30*win.u,parent.width-2*K.Units.gridUnit)
        actions:[
            K.Action {
                id:trashUndoAction
                objectName:"trashUndoAction"
                text:qsTr("Undo")
                icon.name:win.themedIcon("edit-undo")
                visible:win.trashNotice?.undoable ?? false
                enabled:!win.pending && win.canTrash && !!win.trashOperation
                tooltip:win.withShortcut(text, undoTrashShortcut)
                onTriggered:win.undoTrash()
            }
        ]
        onVisibleChanged:{
            if (visible)
                return
            win.trashNotice = null
            win.trashOperation = null
            trashUndoTimer.stop()
            // A hidden button loses the focus; give it to the view.
            if (!win.activeFocusItem || win.activeFocusItem === win.contentItem)
                win.restoreFocus("reader")
        }
        HoverHandler {id:trashUndoHover}
        Announcer {target:trashUndo}
    }
    Timer {
        id:trashUndoTimer
        // Undo stays at least 16 seconds, so a keyboard or screen reader user has time to reach it.
        interval:win.trashNotice?.undoable ? Math.max(16000, 8*K.Units.humanMoment) : 2*K.Units.humanMoment
        onTriggered:trashUndo.visible = false
    }
    C.Dialog {
        id:connection;objectName:"connectionDialog";modal:true;anchors.centerIn:parent;width:Math.min(32*win.u,win.width-2*K.Units.largeSpacing);title:qsTr("Connect to local Joplin")
        padding:K.Units.gridUnit
        // A heading aligned with the form, as in the Joplin Server sign-in dialog.
        header:K.Heading {level:3;text:connection.title;wrapMode:Text.Wrap
            leftPadding:K.Units.gridUnit;rightPadding:K.Units.gridUnit;topPadding:K.Units.gridUnit;bottomPadding:0}
        property string problem: ""
        readonly property bool canConnect: !!token.text.trim()&&!win.pending
        function submit() {
            if(!canConnect)return
            problem=""
            win.pending=true
            library.connectService(token.text, portBox.value, win.editing ? win.book.id : "",
                                   win.editing && !win.creating ? win.current.id : "")
        }
        closePolicy:win.pending?C.Popup.NoAutoClose:C.Popup.CloseOnEscape
        contentItem:ColumnLayout {
            spacing:K.Units.largeSpacing
            Txt {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("In Joplin Desktop, open Tools → Options → Web Clipper. Enable the service, then copy its authorization token and check its port.")}
            // Labelled rows: the labels align right and the fields take the rest of the width.
            GridLayout {
                Layout.fillWidth:true
                columns:2;columnSpacing:K.Units.largeSpacing;rowSpacing:K.Units.mediumSpacing
                Txt {text:qsTr("Authorization token:");Layout.alignment:Qt.AlignRight|Qt.AlignVCenter}
                C.TextField {id:token;objectName:"connectionTokenField";Layout.fillWidth:true;echoMode:TextInput.Password;enabled:!win.pending;Accessible.name:qsTr("Authorization token");onAccepted:connection.submit()}
                Txt {id:portLabel;text:qsTr("Local port:");Layout.alignment:Qt.AlignRight|Qt.AlignVCenter}
                C.SpinBox {id:portBox;from:1;to:65535;editable:true;enabled:!win.pending&&!win.editing;Accessible.name:qsTr("Local port")
                    // A port shows as typed, without digit grouping, as in Configure.
                    textFromValue:(value, locale) => String(value);valueFromText:(text, locale) => Number(text)
                    Keys.onReturnPressed:connection.submit();Keys.onEnterPressed:connection.submit()}
            }
            Alert {objectName:"connectionError";visible:!!connection.problem;text:connection.problem;Layout.fillWidth:true}
            Caption {Layout.fillWidth:true;Layout.topMargin:K.Units.smallSpacing;wrapMode:Text.Wrap
                text:qsTr("Faristol remembers the port. It keeps the token only for this session.")}
            RowLayout {Layout.alignment:Qt.AlignRight;Layout.topMargin:K.Units.largeSpacing;spacing:K.Units.mediumSpacing
                C.Button {text:qsTr("Cancel");enabled:!win.pending;onClicked:connection.close()}
                C.Button {
                    text:win.pending?qsTr("Connecting…"):qsTr("Connect")
                    enabled:connection.canConnect
                    onClicked:connection.submit()
                }
            }
        }
        onAboutToShow:portBox.value=win.connectedPort
        onOpened:token.forceActiveFocus()
        onClosed:{token.clear();connection.problem=""}
    }
    // Sign in to a self-hosted Joplin Server account. The password field is cleared once Library takes it.
    C.Dialog {
        id:serverSignIn;objectName:"serverSignInDialog";modal:true;anchors.centerIn:parent
        width:Math.min(32*win.u,win.width-2*K.Units.largeSpacing);title:qsTr("Sign in to Joplin Server")
        padding:K.Units.gridUnit
        header:K.Heading {level:3;text:serverSignIn.title;wrapMode:Text.Wrap
            leftPadding:K.Units.gridUnit;rightPadding:K.Units.gridUnit;topPadding:K.Units.gridUnit;bottomPadding:0}
        property string problem: ""
        // The open account signs in again and keeps its library. Cancel stays available meanwhile.
        property bool reauthenticating: false
        readonly property bool busy: win.pending||reauthenticating
        readonly property bool canSubmit: !!serverUrlField.text.trim()&&!!serverEmailField.text.trim()&&!busy
        function ask(reason) {
            problem=reason
            if(!visible)open()
            else serverPasswordField.forceActiveFocus()
        }
        function submit() {
            if(!canSubmit)return
            problem=""
            const url=serverUrlField.text.trim(), email=serverEmailField.text.trim()
            if(library.reauthenticateServer(url, email, serverPasswordField.text)){
                serverPasswordField.clear()
                reauthenticating=true
                return
            }
            // Another sign-in replaces the library, and the draft would go with it.
            if(win.editing){
                problem=qsTr("Enter the password of the open account. To sign in to another account, first save or discard the open note.")
                serverPasswordField.forceActiveFocus()
                return
            }
            const reason=win.connectServer(url, email, serverPasswordField.text)
            if(reason){
                problem=reason
                serverUrlField.forceActiveFocus()
                return
            }
            serverPasswordField.clear()
            win.pending=true
        }
        closePolicy:win.pending?C.Popup.NoAutoClose:C.Popup.CloseOnEscape
        contentItem:ColumnLayout {
            spacing:K.Units.largeSpacing
            Txt {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Use the Joplin Server account that your other devices sync with.")}
            GridLayout {
                Layout.fillWidth:true
                columns:2;columnSpacing:K.Units.largeSpacing;rowSpacing:K.Units.mediumSpacing
                Txt {text:qsTr("Server address:");Layout.alignment:Qt.AlignRight|Qt.AlignVCenter}
                C.TextField {id:serverUrlField;objectName:"serverUrlField";Layout.fillWidth:true
                    placeholderText:qsTr("https://joplin.example.com");enabled:!serverSignIn.busy
                    inputMethodHints:Qt.ImhUrlCharactersOnly|Qt.ImhNoAutoUppercase|Qt.ImhNoPredictiveText;Accessible.name:qsTr("Server address")
                    Accessible.description:serverUrlHint.text;onAccepted:serverSignIn.submit()}
                Item {Layout.preferredWidth:0;Layout.preferredHeight:0}
                Caption {id:serverUrlHint;Layout.fillWidth:true;Layout.topMargin:-K.Units.smallSpacing;wrapMode:Text.Wrap
                    text:qsTr("Use https://. Plain http:// works only for a server on this computer.")}
                Txt {text:qsTr("Email:");Layout.alignment:Qt.AlignRight|Qt.AlignVCenter}
                C.TextField {id:serverEmailField;objectName:"serverEmailField";Layout.fillWidth:true
                    placeholderText:qsTr("name@example.com");enabled:!serverSignIn.busy
                    inputMethodHints:Qt.ImhEmailCharactersOnly|Qt.ImhNoAutoUppercase|Qt.ImhNoPredictiveText;Accessible.name:qsTr("Email")
                    onAccepted:serverSignIn.submit()}
                Txt {text:qsTr("Password:");Layout.alignment:Qt.AlignRight|Qt.AlignVCenter}
                C.TextField {id:serverPasswordField;objectName:"serverPasswordField";Layout.fillWidth:true
                    echoMode:TextInput.Password;enabled:!serverSignIn.busy
                    inputMethodHints:Qt.ImhSensitiveData|Qt.ImhNoPredictiveText;Accessible.name:qsTr("Password");onAccepted:serverSignIn.submit()}
            }
            Alert {objectName:"serverSignInError";visible:!!serverSignIn.problem;text:serverSignIn.problem;Layout.fillWidth:true}
            Caption {Layout.fillWidth:true;Layout.topMargin:K.Units.smallSpacing;wrapMode:Text.Wrap
                text:qsTr("Faristol remembers the address and the email. The system keyring keeps the password; without a keyring, Faristol asks for it again when the session ends.")}
            RowLayout {Layout.alignment:Qt.AlignRight;Layout.topMargin:K.Units.largeSpacing;spacing:K.Units.mediumSpacing
                C.Button {objectName:"serverSignInCancel";text:qsTr("Cancel");enabled:!win.pending;Accessible.name:text;onClicked:serverSignIn.close()}
                C.Button {
                    objectName:"serverSignInButton"
                    text:serverSignIn.busy?qsTr("Signing in…"):qsTr("Sign in")
                    Accessible.name:text
                    enabled:serverSignIn.canSubmit
                    onClicked:serverSignIn.submit()
                }
            }
        }
        // The stored account fills the fields; the password is never stored.
        onAboutToShow:{
            const account=win.storedServerAccount()
            if(account.url)serverUrlField.text=account.url
            if(account.email)serverEmailField.text=account.email
        }
        onOpened:{
            if(!serverUrlField.text)serverUrlField.forceActiveFocus()
            else if(!serverEmailField.text)serverEmailField.forceActiveFocus()
            else serverPasswordField.forceActiveFocus()
        }
        // A draft that waited for the sign-in takes the focus back.
        onClosed:{
            serverPasswordField.clear();serverSignIn.problem="";reauthenticating=false
            if(win.editing)win.queueFocusMove(win.focusNote)
        }
    }
    // The desktop's folder dialog. On KDE and in a sandbox it is the portal's native dialog.
    D.FolderDialog {
        id:syncFolderDialog
        objectName:"syncFolderDialog"
        title:qsTr("Choose the Joplin sync folder")
        onAccepted:win.chooseSyncFolder(selectedFolder)
        onRejected:win.restoreFocus("view")
    }
    // The folder dialog for a new library, kept apart from syncFolderDialog so that dialog still
    // refuses an empty folder.
    D.FolderDialog {
        id:newLibraryDialog
        objectName:"newLibraryDialog"
        title:qsTr("Choose an empty folder for the new library")
        onAccepted:win.createSyncFolder(selectedFolder)
        onRejected:win.restoreFocus("view")
    }
    // Cover actions shared by shelf cards and the open notebook's sidebar.
    C.Dialog {
        id:notebookCreate
        objectName:"newNotebookDialog"
        modal:true
        anchors.centerIn:parent
        title:qsTr("New notebook")
        closePolicy:busy ? C.Popup.NoAutoClose : C.Popup.CloseOnEscape

        property string parentId
        property string requestId
        property bool busy:false
        property string problem
        property Item returnFocus

        function choose(notebookId, focusTarget) {
            // An empty ID is the top level of the library.
            if (!win.canCreateNotebooks || win.pending || win.editing || (notebookId && !win.hasBook(notebookId)))
                return
            parentId = notebookId
            returnFocus = focusTarget
            requestId = ""
            problem = ""
            notebookName.clear()
            open()
        }
        function submit() {
            if (!createNotebookButton.enabled)
                return
            problem = ""
            busy = true
            requestId = win.viewLibrary.createChildNotebook(parentId, notebookName.text.trim(), requestId)
        }
        function finish(id, reason, unconfirmed) {
            if (id !== requestId || !busy)
                return
            busy = false
            if (!unconfirmed)
                requestId = ""
            if (reason) {
                problem = reason
                if (unconfirmed)
                    createNotebookButton.forceActiveFocus()
                else
                    notebookName.forceActiveFocus()
                return
            }
            if (parentId)
                notebookNavigation.setBranchExpanded(parentId, true)
            close()
            win.confirm(qsTr("Notebook created"))
        }
        onOpened:notebookName.forceActiveFocus()
        onClosed:win.queueFocusMove(() => {
            if (returnFocus?.visible)
                returnFocus.forceActiveFocus(Qt.OtherFocusReason)
        })

        contentItem:ColumnLayout {
            C.Label {
                objectName:"newNotebookParent"
                Layout.fillWidth:true
                text:notebookCreate.parentId ? qsTr("Create in %1").arg(win.path(win.bookById(notebookCreate.parentId)))
                                             : qsTr("Create at the top level")
                textFormat:Text.PlainText
                wrapMode:Text.Wrap
            }
            C.TextField {
                id:notebookName
                objectName:"newNotebookName"
                Layout.fillWidth:true
                placeholderText:qsTr("Notebook name")
                Accessible.name:placeholderText
                readOnly:notebookCreate.busy || !!notebookCreate.requestId
                onAccepted:notebookCreate.submit()
            }
            K.InlineMessage {
                Layout.fillWidth:true
                visible:!!notebookCreate.problem
                text:notebookCreate.problem
                type:K.MessageType.Error
            }
        }
        width:Math.min(28*win.u,win.width-2*K.Units.largeSpacing)
        footer:C.DialogButtonBox {
            C.Button {
                id:createNotebookButton
                objectName:"createNotebookButton"
                text:qsTr("Create")
                icon.name:win.themedIcon("folder-new")
                enabled:!notebookCreate.busy && !!notebookName.text.trim() && win.canCreateNotebooks
                onClicked:notebookCreate.submit()
            }
            C.Button {
                text:qsTr("Cancel")
                enabled:!notebookCreate.busy
                C.DialogButtonBox.buttonRole:C.DialogButtonBox.RejectRole
            }
        }
    }
    // Rename… from the notebook actions: the shelf card, the sidebar header and the tree menu.
    C.Dialog {
        id:notebookRename
        objectName:"renameNotebookDialog"
        modal:true
        anchors.centerIn:parent
        title:qsTr("Rename notebook")
        closePolicy:busy ? C.Popup.NoAutoClose : C.Popup.CloseOnEscape

        property string notebookId
        property string currentTitle
        property string requestId
        property bool busy:false
        property string problem
        property Item returnFocus

        function choose(notebook, focusTarget) {
            const row = notebook?.id && win.hasBook(notebook.id) ? win.bookById(notebook.id) : null
            if (!win.canRenameNotebooks || win.pending || win.editing || !row || win.notebookRenameReason(row))
                return
            notebookId = row.id
            currentTitle = row.title
            returnFocus = focusTarget
            requestId = ""
            problem = ""
            renameNotebookTitle.text = currentTitle
            open()
        }
        function submit() {
            if (!renameNotebookButton.enabled)
                return
            problem = ""
            busy = true
            win.hideTrashMessages()
            requestId = library.renameNotebook(notebookId, renameNotebookTitle.text.trim(), requestId)
        }
        function finish(id, result) {
            if (id !== requestId || !busy)
                return
            busy = false
            if (!result.unconfirmed)
                requestId = ""
            if (!result.ok) {
                problem = result.reason || qsTr("Faristol could not rename the notebook.")
                if (result.unconfirmed)
                    renameNotebookButton.forceActiveFocus()
                else
                    renameNotebookTitle.forceActiveFocus()
                return
            }
            // The rows have the new title. The open notebook is a copy of its row, so the window
            // title, the headers and the breadcrumbs follow it once it is read again.
            if (win.book?.id === notebookId)
                win.book = win.bookById(notebookId)
            close()
            // The Undo message shows the result without Undo, and its Announcer speaks it, as after a move.
            const text = qsTr("Renamed “%1” to “%2”").arg(currentTitle).arg(result.title)
            win.showTrashNotice({text: text, spoken: text, undoable: false})
        }
        onOpened: {
            renameNotebookTitle.forceActiveFocus()
            renameNotebookTitle.selectAll()
        }
        onClosed:win.queueFocusMove(() => {
            if (returnFocus?.visible)
                returnFocus.forceActiveFocus(Qt.OtherFocusReason)
        })

        contentItem:ColumnLayout {
            C.TextField {
                id:renameNotebookTitle
                objectName:"renameNotebookTitle"
                Layout.fillWidth:true
                placeholderText:qsTr("Notebook name")
                Accessible.name:placeholderText
                readOnly:notebookRename.busy || !!notebookRename.requestId
                onAccepted:notebookRename.submit()
            }
            K.InlineMessage {
                Layout.fillWidth:true
                visible:!!notebookRename.problem
                text:notebookRename.problem
                type:K.MessageType.Error
            }
        }
        width:Math.min(28*win.u,win.width-2*K.Units.largeSpacing)
        footer:C.DialogButtonBox {
            C.Button {
                id:renameNotebookButton
                objectName:"renameNotebookButton"
                text:qsTr("Rename")
                icon.name:win.themedIcon("edit-rename")
                // An unconfirmed rename keeps its title, so the button retries it.
                enabled:!notebookRename.busy && win.canRenameNotebooks
                    && (!!notebookRename.requestId || (!!renameNotebookTitle.text.trim() && renameNotebookTitle.text.trim() !== notebookRename.currentTitle))
                onClicked:notebookRename.submit()
            }
            C.Button {
                text:qsTr("Cancel")
                enabled:!notebookRename.busy
                C.DialogButtonBox.buttonRole:C.DialogButtonBox.RejectRole
            }
        }
    }
    DeferredMenu {
        id:coverMenu
        objectName:"coverMenu"
        property var book:null
        // The control that opened the menu, which takes the focus back after a dialog.
        property Item origin:null
        function show(notebook, item, x, y) {
            book = notebook
            origin = item
            popup(item, x, y)
        }
        C.MenuItem {
            objectName:"changeCover"
            text:qsTr("Change cover…")
            icon.name:win.themedIcon("games-config-background")
            enabled:!win.pending
            onTriggered:coverPicker.choose(coverMenu.book)
        }
        C.MenuItem {
            objectName:"resetCover"
            text:qsTr("Reset cover")
            icon.name:win.themedIcon("edit-reset")
            enabled:!win.pending && win.hasCoverOverride(coverMenu.book)
            onTriggered:win.resetCover(coverMenu.book)
        }
        C.MenuSeparator {}
        ReasonMenuItem {
            objectName:"renameNotebookCover"
            text:qsTr("Rename…")
            icon.name:win.themedIcon("edit-rename")
            visible:win.canRenameNotebooks
            reason:win.notebookRenameReason(coverMenu.book)
            enabled:!win.pending && !win.editing && !reason
            onTriggered: {
                const notebook = coverMenu.book
                const returnFocus = coverMenu.origin
                coverMenu.afterClose(() => notebookRename.choose(notebook, returnFocus))
            }
        }
        C.MenuItem {
            objectName:"copyNotebookIdCover"
            text:qsTr("Copy Notebook ID")
            icon.name:win.themedIcon("edit-copy")
            enabled:!!coverMenu.book?.id
            onTriggered:win.copyItemId(coverMenu.book, true)
        }
        // Move… and Move to Trash are the last group, apart from the cover actions (issue #18).
        C.MenuSeparator {visible:win.canTrash}
        ReasonMenuItem {
            objectName:"moveNotebookCover"
            text:qsTr("Move…")
            icon.name:win.themedIcon("edit-move")
            visible:win.canTrash
            reason:win.notebookMoveReason(coverMenu.book)
            enabled:!win.pending && !win.editing && !reason
            onTriggered: {
                const notebook = coverMenu.book
                const returnFocus = coverMenu.origin
                coverMenu.afterClose(() => win.chooseNotebookMove(notebook, returnFocus))
            }
        }
        ReasonMenuItem {
            objectName:"trashNotebookCover"
            text:qsTr("Move Notebook to Trash…")
            icon.name:win.themedIcon("user-trash")
            visible:win.canTrash
            enabled:!win.pending && !win.editing && !reason
            reason:win.notebookTrashReason
            onTriggered: {
                const notebook = coverMenu.book
                coverMenu.afterClose(() => win.trashNotebook(notebook))
            }
        }
    }
    // The actions of one note: the sidebar and shelf note rows and the reader's note share it
    // (issue #18). Right click, the Menu key and Shift+F10 open it.
    DeferredMenu {
        id:noteMenu
        objectName:"noteMenu"
        property var note:null
        // Opens the menu for `note` at (x, y) in `item`, when it has an action to show. Show in
        // File Manager and Export as Markdown… show for every note while no draft is open (issue
        // #45). While one is open, only Open in Joplin, or Move… and Move to Trash, which canTrash
        // shows together, can show.
        function show(target, item, x, y) {
            if (!target?.id || (win.editing && !win.canOpenInJoplin && !win.canTrash))
                return false
            note = target
            popup(item, x, y)
            return true
        }
        C.MenuItem {
            objectName:"noteMenuOpenInJoplin"
            text:qsTr("Open in Joplin")
            icon.name:win.themedIcon("document-open")
            visible:win.canOpenInJoplin
            onTriggered:win.openInJoplin(noteMenu.note.id)
        }
        // A separator shows only between two groups that show: Open in Joplin, the file actions,
        // and Move… with Move to Trash.
        C.MenuSeparator {visible:win.canOpenInJoplin && (!win.editing || win.canTrash)}
        ReasonMenuItem {
            objectName:"noteMenuShowInFileManager"
            text:qsTr("Show in File Manager")
            icon.name:win.themedIcon("system-file-manager")
            visible:!win.editing
            reason:win.noteFileReason(noteMenu.note)
            enabled:!reason
            onTriggered: {
                const target = noteMenu.note
                noteMenu.afterClose(() => win.showNoteInFileManager(target))
            }
        }
        ReasonMenuItem {
            objectName:"noteMenuExportMarkdown"
            text:qsTr("Export as Markdown…")
            icon.name:win.themedIcon("document-export")
            visible:!win.editing
            reason:win.noteExportReason(noteMenu.note)
            enabled:!reason
            onTriggered: {
                const target = noteMenu.note
                noteMenu.afterClose(() => win.exportNote(target))
            }
        }
        C.MenuItem {
            objectName:"noteMenuCopyId"
            text:qsTr("Copy Note ID")
            icon.name:win.themedIcon("edit-copy")
            visible:!win.editing
            enabled:!!noteMenu.note?.id
            onTriggered:win.copyItemId(noteMenu.note, false)
        }
        C.MenuSeparator {visible:!win.editing && win.canTrash}
        // Move… shows exactly where Move to Trash shows (issue #19).
        ReasonMenuItem {
            objectName:"noteMenuMove"
            text:qsTr("Move…")
            icon.name:win.themedIcon("edit-move")
            visible:win.canTrash
            reason:win.noteMoveReason(noteMenu.note)
            enabled:!win.pending && !reason
            onTriggered: {
                const target = noteMenu.note
                noteMenu.afterClose(() => win.chooseNoteMove(target))
            }
        }
        ReasonMenuItem {
            objectName:"noteMenuTrash"
            text:qsTr("Move to Trash")
            icon.name:win.themedIcon("user-trash")
            visible:win.canTrash
            reason:win.noteTrashReason(noteMenu.note)
            enabled:!win.pending && !reason
            onTriggered: {
                const target = noteMenu.note
                noteMenu.afterClose(() => win.trashNote(target))
            }
        }
    }
    // The format bar's Attach files… button: the chosen files are attached at the caret, as
    // dropped files are.
    D.FileDialog {
        id:attachFileDialog
        objectName:"attachFileDialog"
        // The text position where the chosen files go.
        property int position:0
        title:qsTr("Attach files")
        fileMode:D.FileDialog.OpenFiles
        function choose(caret) {
            position = caret
            open()
        }
        onAccepted:{
            win.attachFiles(Array.from(selectedFiles), position)
            bodyInput.forceActiveFocus()
        }
        onRejected:bodyInput.forceActiveFocus()
    }
    // Export as Markdown… (issue #45) writes the note body as it is: the text only. Attachments
    // are not copied, and links to them keep their form.
    D.FileDialog {
        id:exportMarkdownDialog
        objectName:"exportMarkdownDialog"
        // The note that an accepted dialog exports.
        property string body
        property string noteTitle
        title:qsTr("Export as Markdown (text only: attachments are not included, and links to them stay as they are)")
        fileMode:D.FileDialog.SaveFile
        defaultSuffix:"md"
        nameFilters:[qsTr("Markdown files (*.md)")]
        // Opens the dialog for `note`, which has its body, with a file named after its title in
        // the documents folder.
        function choose(note) {
            body = note.body
            noteTitle = note.title || qsTr("Untitled note")
            const folder = StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
            currentFolder = folder
            selectedFile = folder.toString() + "/" + encodeURIComponent(win.viewLibrary.markdownFileName(note.title ?? ""))
            open()
        }
        onAccepted:win.writeExport(body, noteTitle, selectedFile)
    }
    C.Dialog {
        id:coverPicker;objectName:"coverPicker"
        modal:true;anchors.centerIn:parent
        width:Math.min(30*win.u,win.width-2*K.Units.largeSpacing)
        title:book ? qsTr("Cover for %1").arg(win.label(book)) : ""
        property var book:null
        property var imported:[]
        property string importError:""
        readonly property var artwork:book ? win.artworkFor(book) : NotebookArtwork.forMotif(0)
        readonly property string currentImage:book && artwork.imageSource?.toString() ? win.coverOverride(book.id) : ""
        // The choice under the pointer or with the focus, which the preview shows; null shows the
        // notebook's cover now.
        property var previewChoice:null
        readonly property var previewArtwork:previewChoice ? previewChoice.artwork : artwork
        readonly property url previewImage:previewChoice ? previewChoice.imageSource : (artwork.imageSource ?? "")
        // qmllint disable unqualified
        function choose(notebook) {
            book = notebook
            imported = library.importedCovers()
            importError = ""
            previewChoice = null
            open()
        }
        // Removes the imported cover at `index` and keeps keyboard focus in the picker.
        function removeImage(index) {
            const id = imported[index]
            const error = library.removeCoverImage(id)
            imported = library.importedCovers()
            importError = error
            if (win.coverImageUrl(id).toString() === "")
                win.forgetCoverImage(id)
            const next = imageCoverRepeater.itemAt(Math.min(index, imported.length - 1))
            if (next)
                next.forceActiveFocus(Qt.TabFocusReason)
            else
                importCoverButton.forceActiveFocus(Qt.TabFocusReason)
        }
        function importImage(file) {
            const result = library.importCoverImage(file)
            importError = result.error ?? ""
            if (result.id)
                applyCover(result.id)
            else
                importCoverButton.forceActiveFocus(Qt.TabFocusReason)
        }
        // qmllint enable unqualified
        function applyCover(cover) {
            win.setCover(book, cover)
            close()
        }
        D.FileDialog {
            id:coverFileDialog
            objectName:"coverImageFileDialog"
            title:qsTr("Choose a notebook cover image")
            nameFilters:[qsTr("Images (*.png *.jpg *.jpeg *.webp)"), qsTr("All files (*)")]
            onAccepted:coverPicker.importImage(selectedFile)
            onRejected:win.queueFocusMove(() => {
                if (coverPicker.opened)
                    importCoverButton.forceActiveFocus(Qt.TabFocusReason)
            })
        }
        footer:C.DialogButtonBox {
            standardButtons:C.DialogButtonBox.Cancel
            // Reset cover is here as well as in the cover menu, while the notebook has a chosen cover.
            C.Button {
                objectName:"pickerResetCover"
                visible:!!coverPicker.book && win.hasCoverOverride(coverPicker.book)
                C.DialogButtonBox.buttonRole:C.DialogButtonBox.ResetRole
                text:qsTr("Reset cover")
                icon.name:win.themedIcon("edit-reset")
                enabled:!win.pending
                onClicked: {
                    win.resetCover(coverPicker.book)
                    coverPicker.close()
                }
            }
            C.Button {
                id:importCoverButton
                objectName:"importCoverImage"
                C.DialogButtonBox.buttonRole:C.DialogButtonBox.ActionRole
                text:qsTr("Import image…")
                icon.name:win.themedIcon("document-open")
                onClicked:coverFileDialog.open()
            }
        }
        contentItem:ColumnLayout {
            spacing:K.Units.smallSpacing
            // A preview of the notebook with the cover under the pointer or the focus, as the
            // shelf shows it: the artwork, then the title on the cover's paper.
            Rectangle {
                objectName:"coverPreview"
                Layout.fillWidth:true
                Layout.preferredHeight:coverPickerTitle.implicitHeight + 3*win.u + 2*K.Units.largeSpacing
                color:coverPicker.previewArtwork.paper
                Accessible.role:Accessible.Graphic
                Accessible.name:qsTr("Preview: %1").arg(coverPreviewName.text)
                Jacket {
                    x:K.Units.mediumSpacing
                    width:parent.width-x;height:3*win.u
                    paper:coverPicker.previewArtwork.paper
                    ink:coverPicker.previewArtwork.ink
                    spot:coverPicker.previewArtwork.spot
                    motif:coverPicker.previewArtwork.motif
                    imageSource:coverPicker.previewImage
                    imageWidthLimit:480
                }
                Txt {
                    id:coverPickerTitle
                    x:K.Units.mediumSpacing+K.Units.largeSpacing;y:3*win.u+K.Units.largeSpacing
                    width:parent.width-x-K.Units.largeSpacing
                    text:coverPicker.book ? win.label(coverPicker.book) : ""
                    color:coverPicker.previewArtwork.ink
                    font.family:"serif";font.bold:true;font.pixelSize:Math.round(win.textHeight*1.77)
                    elide:Text.ElideRight
                }
            }
            Caption {
                id:coverPreviewName
                objectName:"coverPreviewName"
                Accessible.name:qsTr("Previewed cover: %1").arg(text)
                text:coverPicker.previewChoice ? coverPicker.previewChoice.Accessible.name
                    : coverPicker.currentImage ? qsTr("Imported cover") : win.motifNames[coverPicker.artwork.motif] ?? ""
            }
            Alert {
                Layout.fillWidth:true
                visible:text !== ""
                text:coverPicker.importError
            }
            C.ScrollView {
                Layout.fillWidth:true
                Layout.preferredHeight:Math.min(coverGrid.implicitHeight, win.height * .65)
                contentWidth:availableWidth
                C.ScrollBar.horizontal.policy:C.ScrollBar.AlwaysOff
                Flickable {
                    id:coverFlick
                    contentHeight:coverGrid.height
                    boundsBehavior:Flickable.StopAtBounds
                    clip:true
                    GridLayout {
                        id:coverGrid
                        width:coverFlick.width
                        columns:4
                        columnSpacing:K.Units.largeSpacing;rowSpacing:K.Units.largeSpacing
                        Repeater {
                            id:motifRepeater
                            model:NotebookArtwork.palettes.length
                            CoverChoice {
                                required property int index
                                viewport:coverFlick
                                artwork:NotebookArtwork.forMotif(index)
                                checked:!coverPicker.currentImage && index === coverPicker.artwork.motif
                                Accessible.name:win.motifNames[index] ?? qsTr("Cover %1").arg(index + 1)
                                C.ToolTip.text:Accessible.name
                                C.ToolTip.visible:hovered
                                onClicked:coverPicker.applyCover(index)
                            }
                        }
                        Caption {
                            visible:coverPicker.imported.length > 0
                            Layout.columnSpan:4
                            text:qsTr("Imported covers")
                        }
                        Repeater {
                            id:imageCoverRepeater
                            model:coverPicker.imported
                            CoverChoice {
                                required property int index
                                required property string modelData
                                viewport:coverFlick
                                artwork:coverPicker.artwork
                                imageSource:win.coverImageUrl(modelData)
                                checked:modelData === coverPicker.currentImage
                                Accessible.name:qsTr("Imported cover %1").arg(index + 1)
                                removeName:qsTr("Remove imported cover %1").arg(index + 1)
                                onClicked:coverPicker.applyCover(modelData)
                                onRemoveRequested:coverPicker.removeImage(index)
                            }
                        }
                    }
                }
            }
        }
        onOpened: {
            const importedIndex = imported.indexOf(currentImage)
            const choice = importedIndex >= 0 ? imageCoverRepeater.itemAt(importedIndex) : motifRepeater.itemAt(artwork.motif)
            choice?.forceActiveFocus(Qt.TabFocusReason)
        }
        onClosed:win.focusCover(book?.id)
    }
    component CoverChoice:C.AbstractButton {
        id:coverChoice
        required property var artwork
        required property Flickable viewport
        property url imageSource
        // The accessible name of the remove button. An empty name means the cover has none.
        property string removeName
        signal removeRequested()
        Layout.fillWidth:true
        Layout.preferredHeight:3*win.u
        focusPolicy:Qt.StrongFocus
        hoverEnabled:true
        checkable:true
        Accessible.role:Accessible.RadioButton
        Keys.onReturnPressed:clicked()
        Keys.onEnterPressed:clicked()
        Keys.onDeletePressed: event => {
            event.accepted = !!removeName
            if (removeName)
                removeRequested()
        }
        // The picker's preview follows the choice under the pointer, or else the focused one.
        onHoveredChanged:coverPicker.previewChoice = hovered ? coverChoice : (activeFocus ? coverChoice : null)
        onActiveFocusChanged: {
            if (activeFocus)
                coverPicker.previewChoice = coverChoice
            else if (coverPicker.previewChoice === coverChoice)
                coverPicker.previewChoice = null
            if (!activeFocus)
                return
            if (y < viewport.contentY)
                viewport.contentY = y
            else if (y + height > viewport.contentY + viewport.height)
                viewport.contentY = y + height - viewport.height
        }
        contentItem:Jacket {
            motif:coverChoice.artwork.motif
            paper:coverChoice.artwork.paper
            ink:coverChoice.artwork.ink
            spot:coverChoice.artwork.spot
            imageSource:coverChoice.imageSource
            imageWidthLimit:320
        }
        // Shown on hover and on keyboard focus. The Delete key on the cover does the same.
        Action {
            objectName:"removeCover"
            anchors.top:parent.top;anchors.right:parent.right
            anchors.margins:K.Units.smallSpacing
            display:C.AbstractButton.IconOnly
            flat:false
            hoverEnabled:true
            text:coverChoice.removeName
            Accessible.name:text
            icon.name:win.themedIcon("edit-delete")
            C.ToolTip.text:text
            C.ToolTip.visible:hovered || visualFocus
            visible:!!coverChoice.removeName
                && (coverChoice.hovered || coverChoice.activeFocus || hovered || activeFocus)
            onClicked:coverChoice.removeRequested()
        }
        background:Rectangle {
            color:"transparent"
            border.width:coverChoice.checked || coverChoice.visualFocus || coverChoice.hovered ? K.Units.smallSpacing/2 : 0
            border.color:coverChoice.visualFocus ? K.Theme.focusColor
                : coverChoice.checked ? K.Theme.highlightColor : K.Theme.hoverColor
        }
    }
    // Speaks the sidebar change, which moves no focus (JOPL-0202).
    Item {
        id:sidebarStatus
        objectName:"sidebarStatus"
        Accessible.role:Accessible.StatusBar
        Accessible.name:win.sidebarAnnouncement
        Announcer {target:sidebarStatus}
    }
    C.Dialog {
        id:configure;objectName:"configureDialog"
        modal:true;anchors.centerIn:parent
        width:Math.min(36*win.u,win.width-2*K.Units.largeSpacing)
        // The height follows the page, capped by the window. The FormCard groups bring their
        // own margins, as in a FormCardDialog (JOPL-0168).
        height:Math.min(implicitHeight,win.height-2*K.Units.largeSpacing)
        padding:0
        title:qsTr("Configure Faristol")
        standardButtons:C.Dialog.RestoreDefaults|C.Dialog.Close
        property string syncFolder: ""
        contentItem:ConfigurePage {
            id:configurePage
            port:win.connectedPort
            cardSize:win.cardSize
            textSize:win.textSize
            cardDimensions:win.cardDimensions
            notebookOrder:win.notebookOrder
            noteOrder:win.noteOrder
            syncFolder:configure.syncFolder
            apiServerAvailable:!!win.faristolApiHost
            // The controller stores the setting (issue #40).
            backgroundModeAvailable:!!win.faristolShell
            runInBackground:!!win.faristolShell?.runInBackground
            trayAvailable:!!win.faristolShell?.trayAvailable
            onRunInBackgroundEdited: enabled => {
                if (win.faristolShell)
                    win.faristolShell.runInBackground = enabled
            }
            onOpenApiServer:win.openApiServerSettings(null)
            onOpenAbout:win.openAbout(null)
            portEditable:!win.editing&&!win.pending
            syncFolderEditable:!win.editing&&!win.pending
            serverAccount:win.serverAccountLabel
            serverEditable:!win.editing&&!win.pending
            onSignInServer:{
                configure.close()
                serverSignIn.open()
            }
            onSignOutServer:win.signOutServer()
            lockedReason:win.editing ? qsTr("Save or discard the open note first.")
                : win.pending ? qsTr("Wait until Faristol finishes loading or saving.") : ""
            onPortEdited: port => win.setPortPreference(port)
            onCardSizeEdited: size => win.setCardSizePreference(size)
            onTextSizeEdited: size => win.setTextSizePreference(size)
            onNotebookOrderEdited: order => win.setSortPreference("notebookOrder", order)
            onNoteOrderEdited: order => win.setSortPreference("noteOrder", order)
            onChooseSyncFolder:{
                configure.close()
                win.showSyncFolderDialog()
            }
        }
        // A typed port that is not stored yet goes too, even when the stored port is already the
        // default (JOPL-0195).
        onReset: {
            win.restoreDefaultPreferences()
            configurePage.showStoredPort()
        }
        onAboutToShow:syncFolder=library.sourceKind === LibrarySource.Folder ? String(connectionPrefs.value("syncFolder", "")) : ""
        // Back from API Server or About gives the focus to the button that opened that page.
        property var backFocus:null
        onOpened: {
            if (backFocus === apiSettings)
                configurePage.focusApiServer()
            else if (backFocus === aboutDialog)
                configurePage.focusAbout()
            else
                configurePage.focusFirstField()
            backFocus = null
        }
        // Closing the dialog ends a port edit, so a typed port is stored (JOPL-0193).
        onAboutToHide:configurePage.commitPort()
        // A settings page that takes Configure's place keeps the focus.
        onClosed:if (!apiSettings.visible && !aboutDialog.visible) win.restoreFocus("view")
    }
    // The header of a settings page that can take Configure Faristol's place: Back, then the title.
    component SettingsPageHeader: C.Control {
        id:pageHeader
        required property C.Dialog dialog
        leftPadding:K.Units.largeSpacing;rightPadding:K.Units.largeSpacing
        topPadding:K.Units.largeSpacing;bottomPadding:K.Units.smallSpacing
        contentItem:RowLayout {
            spacing:K.Units.smallSpacing
            C.ToolButton {
                objectName:pageHeader.dialog.objectName + "Back"
                visible:pageHeader.dialog.fromConfigure
                display:C.AbstractButton.IconOnly
                text:qsTr("Back to Configure Faristol")
                icon.name:win.themedIcon(pageHeader.mirrored ? "go-next" : "go-previous")
                Accessible.name:text
                C.ToolTip.text:text
                C.ToolTip.visible:hovered || visualFocus
                onClicked:pageHeader.dialog.back()
            }
            C.Label {
                Layout.fillWidth:true
                text:pageHeader.dialog.title
                elide:Text.ElideRight
                font.bold:true
                font.pointSize:win.font.pointSize*1.2
                Accessible.role:Accessible.Heading
                Accessible.name:text
            }
        }
    }
    C.Dialog {
        id:apiSettings;objectName:"apiServerDialog"
        modal:true;anchors.centerIn:parent
        width:configure.width
        height:Math.min(implicitHeight,win.height-2*K.Units.largeSpacing)
        padding:0
        title:qsTr("API Server")
        standardButtons:C.Dialog.Close
        header:SettingsPageHeader {dialog:apiSettings}
        contentItem:ApiServerPage {
            id:apiSettingsPage
            host:win.faristolApiHost
        }
        // Opened from Configure Faristol, in its place; Back returns there.
        property bool fromConfigure:false
        property bool goingBack:false
        function back() {
            goingBack = true
            close()
        }
        // The control that opened the dialog outside Configure Faristol, which gets the focus back.
        property Item returnFocus:null
        onAboutToShow:apiSettingsPage.prepare()
        onOpened:apiSettingsPage.focusFirstField()
        onClosed:{
            // Back, Close and Escape on a page opened from Configure Faristol return there, as
            // a settings page does.
            if (goingBack || fromConfigure) {
                configure.backFocus = apiSettings
                configure.open()
            } else if (returnFocus?.visible) {
                returnFocus.forceActiveFocus(Qt.TabFocusReason)
            } else {
                win.restoreFocus("view")
            }
            goingBack = false
            fromConfigure = false
            returnFocus = null
        }
    }
    C.Dialog {
        id:aboutDialog;objectName:"aboutDialog"
        modal:true;anchors.centerIn:parent
        width:configure.width
        height:Math.min(implicitHeight,win.height-2*K.Units.largeSpacing)
        padding:0
        title:qsTr("About Faristol")
        standardButtons:C.Dialog.Close
        header:SettingsPageHeader {dialog:aboutDialog}
        contentItem:AboutPage {
            id:aboutPage
        }
        // Opened from Configure Faristol, in its place; Back returns there.
        property bool fromConfigure:false
        property bool goingBack:false
        function back() {
            goingBack = true
            close()
        }
        // The control that opened the dialog outside Configure Faristol, which gets the focus back.
        property Item returnFocus:null
        onAboutToShow:aboutPage.prepare()
        onOpened:aboutPage.focusFirstField()
        onClosed:{
            // Back, Close and Escape on a page opened from Configure Faristol return there, as
            // a settings page does.
            if (goingBack || fromConfigure) {
                configure.backFocus = aboutDialog
                configure.open()
            } else if (returnFocus?.visible) {
                returnFocus.forceActiveFocus(Qt.TabFocusReason)
            } else {
                win.restoreFocus("view")
            }
            goingBack = false
            fromConfigure = false
            returnFocus = null
        }
    }

    Connections {
        target: win.faristolApiHost
        function onMcpConsentChanged() {
            if (win.faristolApiHost.mcpConsentPending) {
                mcpConsent.shown = win.faristolApiHost.mcpConsentRequest
                mcpNotebook.reset("-")
                mcpConsent.open()
            } else {
                mcpConsent.close()
            }
        }
    }

    C.Dialog {
        id: mcpConsent
        objectName: "mcpConsentDialog"
        // FaristolApiHost.mcpConsentRequest when the prompt opened. It stays set while the dialog
        // closes, so the prompt does not change mode during its exit transition.
        property var shown: ({})
        // A registered client asks for its stored grant: the owner approves or denies it. The
        // public client asks the owner to choose a notebook for read access.
        readonly property bool registeredClient: shown.registered === true
        // The style's Cancel text, restored for the public client after a registered prompt.
        property string cancelText
        modal: true
        focus: true
        anchors.centerIn: parent
        width: Math.min(30 * K.Units.gridUnit, win.width - 2 * K.Units.largeSpacing)
        title: registeredClient ? qsTr("Allow MCP client access?") : qsTr("Allow local MCP access?")
        closePolicy: C.Popup.CloseOnEscape
        standardButtons: C.Dialog.Ok | C.Dialog.Cancel

        onOpened: {
            const allow = standardButton(C.Dialog.Ok)
            const deny = standardButton(C.Dialog.Cancel)
            if (!cancelText)
                cancelText = deny.text
            allow.text = Qt.binding(() => mcpConsent.registeredClient ? qsTr("Approve") : qsTr("Allow read access"))
            allow.enabled = Qt.binding(() => mcpConsent.registeredClient || mcpNotebook.currentIndex >= 0)
            deny.text = Qt.binding(() => mcpConsent.registeredClient ? qsTr("Deny") : mcpConsent.cancelText)
            // Approve is never the first focus. The message reads the client and its address first.
            if (registeredClient)
                mcpClientMessage.forceActiveFocus(Qt.TabFocusReason)
            else
                mcpNotebook.forceActiveFocus(Qt.TabFocusReason)
        }
        onAccepted: {
            if (registeredClient)
                win.faristolApiHost.resolveRegisteredMcpConsent(true)
            else
                win.faristolApiHost.resolveMcpConsent(mcpNotebook.currentValue ?? "")
        }
        onRejected: {
            if (registeredClient)
                win.faristolApiHost.resolveRegisteredMcpConsent(false)
            else
                win.faristolApiHost.resolveMcpConsent("")
        }

        contentItem: ColumnLayout {
            spacing: K.Units.smallSpacing
            ConsentDetail {
                id: mcpClientMessage
                objectName: "mcpClientMessage"
                visible: mcpConsent.registeredClient
                text: qsTr("A registered MCP client is requesting access to %1. Approve only if you started this sign-in. The client gets the access shown below.").arg(win.faristolApiHost?.selectedLibrary ?? "")
                // Each part takes one value, so text in a value is never read as a placeholder.
                label: [qsTr("Client: %1").arg(mcpConsent.shown.name ?? ""), qsTr("Requesting address: %1").arg(mcpConsent.shown.peer ?? "")].join(qsTr(", "))
            }
            GridLayout {
                objectName: "mcpClientDetails"
                visible: mcpConsent.registeredClient
                Layout.fillWidth: true
                columns: 2
                columnSpacing: K.Units.largeSpacing
                rowSpacing: K.Units.smallSpacing
                C.Label {
                    text: qsTr("Client")
                    Layout.alignment: Qt.AlignTop
                }
                ConsentDetail {
                    objectName: "mcpClientName"
                    label: qsTr("Client")
                    text: mcpConsent.shown.name ?? ""
                }
                C.Label {
                    text: qsTr("Client ID")
                    Layout.alignment: Qt.AlignTop
                }
                ConsentDetail {
                    objectName: "mcpClientId"
                    label: qsTr("Client ID")
                    text: mcpConsent.shown.clientId ?? ""
                    font: win.fixedFont
                }
                C.Label {
                    text: qsTr("Notebook scope")
                    Layout.alignment: Qt.AlignTop
                }
                ConsentDetail {
                    objectName: "mcpClientScope"
                    label: qsTr("Notebook scope")
                    text: mcpConsent.shown.notebook ?? ""
                }
                C.Label {
                    text: qsTr("Access")
                    Layout.alignment: Qt.AlignTop
                }
                ConsentDetail {
                    objectName: "mcpClientAccess"
                    label: qsTr("Access")
                    text: {
                        const permissions = [qsTr("Read")]
                        if (mcpConsent.shown.notesWrite)
                            permissions.push(qsTr("Write notes"))
                        if (mcpConsent.shown.notebooksWrite)
                            permissions.push(qsTr("Manage notebooks"))
                        return permissions.join(qsTr(", "))
                    }
                }
                C.Label {
                    text: qsTr("Requesting address")
                    Layout.alignment: Qt.AlignTop
                }
                ConsentDetail {
                    objectName: "mcpClientPeer"
                    label: qsTr("Requesting address")
                    text: mcpConsent.shown.peer ?? ""
                }
            }
            C.Label {
                id: mcpConsentMessage
                visible: !mcpConsent.registeredClient
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: qsTr("A local MCP client is requesting access to %1. If you started the connection, choose a notebook to let the client search and read notes in it and its subnotebooks.").arg(win.faristolApiHost?.selectedLibrary ?? "")
            }
            C.Label {
                visible: !mcpConsent.registeredClient
                text: qsTr("Notebook scope")
            }
            NotebookScopePicker {
                id: mcpNotebook
                objectName: "mcpNotebookScope"
                visible: !mcpConsent.registeredClient
                Layout.fillWidth: true
                notebooks: win.faristolApiHost?.notebooks ?? []
                Accessible.description: mcpConsentMessage.text
            }
        }
    }

    ImportWizard {
        id:importer
        anchors.centerIn:parent
        width:Math.min(36*win.u,win.width-2*K.Units.largeSpacing)
        // Each step sets the height it needs, up to a bound that keeps the window around it visible.
        height:Math.min(implicitHeight,32*win.u,win.height-2*K.Units.largeSpacing)
        busy:win.importing
        refreshingIcons:win.refreshingIcons
        previewComponent:NoteSections {
            note:importer.previewNote
            copyable:false
            bodyName:"importPreviewBody"
        }
        onImportRequested:(notebookId, title, body, images) => win.importNote(notebookId, title, body, images)
        onClosed: {
            win.cleanUpImport()
            win.restoreFocus("view")
        }
    }
    C.Dialog {
        id:deleteScratch
        objectName:"deleteScratchDialog"
        modal:true;anchors.centerIn:parent
        title:qsTr("Delete this Scratchpad note?")
        standardButtons:C.Dialog.Yes|C.Dialog.Cancel
        onAccepted:win.deleteScratchNote()
        onClosed:win.restoreFocus("reader")
    }
    // Asks before a notebook and its contents move to the Trash (issue #18). It counts what moves
    // first, and Move to Trash stays disabled until the count arrives or when the library refuses.
    C.Dialog {
        id:trashNotebookDialog
        objectName:"trashNotebookDialog"
        modal:true
        anchors.centerIn:parent
        width:Math.min(28*win.u,win.width-2*K.Units.largeSpacing)
        title:qsTr("Move “%1” to Trash?").arg(label)
        closePolicy:C.Popup.CloseOnEscape

        property string notebookId
        property string label
        // The inspectTrash request that the dialog waits for, or "".
        property string requestId
        readonly property bool inspecting:!!requestId
        property int notebookCount:0
        property int noteCount:0
        property string blockedReason
        property Item returnFocus
        property bool confirmed:false
        readonly property string countText:{
            const notebooks = notebookCount === 1 ? qsTr("1 notebook") : qsTr("%n notebooks", "", notebookCount)
            const notes = noteCount === 1 ? qsTr("1 note") : qsTr("%n notes", "", noteCount)
            if (notebookCount && noteCount)
                return qsTr("Its %1 and %2 move to the Trash with it.").arg(notebooks).arg(notes)
            const only = notebookCount ? notebooks : notes
            return (notebookCount || noteCount) === 1 ? qsTr("Its %1 moves to the Trash with it.").arg(only)
                                                      : qsTr("Its %1 move to the Trash with it.").arg(only)
        }
        readonly property string bodyText:notebookCount || noteCount
            ? countText + " " + qsTr("You can restore them from Joplin's Trash.")
            : qsTr("You can restore it from Joplin's Trash.")

        function choose(notebook) {
            notebookId = notebook.id
            label = win.label(notebook)
            notebookCount = 0
            noteCount = 0
            blockedReason = ""
            confirmed = false
            returnFocus = win.activeFocusItem
            requestId = library.inspectTrash(true, notebook.id)
            open()
        }
        function finishInspection(id, result) {
            if (!id || id !== requestId)
                return
            notebookCount = result.notebooks ?? 0
            noteCount = result.notes ?? 0
            blockedReason = result.blockedReason ?? ""
            requestId = ""
        }
        function confirm() {
            if (!trashNotebookConfirm.enabled)
                return
            confirmed = true
            close()
            win.startTrash({notebook: true, id: notebookId, title: label, count: notebookCount + noteCount})
        }
        onDiscarded:confirm()
        onOpened:trashNotebookCancel.forceActiveFocus(Qt.TabFocusReason)
        onClosed:{
            requestId = ""
            // After a trash, the navigation and the Undo message place the focus.
            if (!confirmed)
                win.queueFocusMove(() => {
                    if (returnFocus?.visible)
                        returnFocus.forceActiveFocus(Qt.OtherFocusReason)
                    else
                        win.restoreFocus("view")
                })
        }

        contentItem:ColumnLayout {
            C.BusyIndicator {
                objectName:"trashNotebookBusy"
                Layout.alignment:Qt.AlignHCenter
                visible:trashNotebookDialog.inspecting
                running:visible
                Accessible.name:qsTr("Counting the notebook's contents…")
            }
            C.Label {
                objectName:"trashNotebookCounts"
                Layout.fillWidth:true
                visible:!trashNotebookDialog.inspecting && !trashNotebookDialog.blockedReason
                text:trashNotebookDialog.bodyText
                textFormat:Text.PlainText
                wrapMode:Text.Wrap
                activeFocusOnTab:true
                Accessible.role:Accessible.StaticText
                Accessible.name:text
            }
            K.InlineMessage {
                objectName:"trashNotebookBlocked"
                Layout.fillWidth:true
                visible:!!trashNotebookDialog.blockedReason
                text:trashNotebookDialog.blockedReason
                type:K.MessageType.Warning
            }
        }
        footer:C.DialogButtonBox {
            C.Button {
                id:trashNotebookConfirm
                objectName:"trashNotebookConfirm"
                text:qsTr("Move to Trash")
                icon.name:win.themedIcon("user-trash")
                enabled:!trashNotebookDialog.inspecting && !trashNotebookDialog.blockedReason && win.canTrash && !win.pending
                Accessible.name:text
                C.DialogButtonBox.buttonRole:C.DialogButtonBox.DestructiveRole
            }
            C.Button {
                id:trashNotebookCancel
                objectName:"trashNotebookCancel"
                text:qsTr("Cancel")
                C.DialogButtonBox.buttonRole:C.DialogButtonBox.RejectRole
            }
        }
    }
    // Moves one note to another notebook (issue #19). The picker preselects the note's notebook,
    // and Move stays disabled until the choice is another notebook that accepts notes. Moves never
    // start while a draft is open, so the dialog has no discard step.
    C.Dialog {
        id:moveNoteDialog
        objectName:"moveNoteDialog"
        modal:true
        anchors.centerIn:parent
        width:Math.min(28*win.u,win.width-2*K.Units.largeSpacing)
        title:qsTr("Move “%1”").arg(noteTitle)
        closePolicy:C.Popup.CloseOnEscape

        // The note to move. It stays after the dialog closes, so that a Move click finds it whether
        // the dialog reports accepted before or after closed.
        property var note:null
        property Item returnFocus
        readonly property string noteTitle:note ? note.title || qsTr("Untitled note") : ""
        // The note's notebook now, from the rows when they have the note.
        readonly property string currentNotebookId:{
            if (!note)
                return ""
            const row = win.noteRevision >= 0 ? win.notes.get(note.id) : null
            return String(row?.parent_id ?? note.parent_id ?? "")
        }
        readonly property string chosenId:moveNotePicker.currentValue ?? ""
        readonly property bool canMove:!!note && !!chosenId && win.bookRevision >= 0 && win.canMoveNoteTo(note, chosenId)
        // Why Move is disabled for the chosen notebook, or "".
        readonly property string blockedReason:{
            if (!note || !chosenId || canMove)
                return ""
            if (chosenId === currentNotebookId)
                return qsTr("The note is already in this notebook.")
            if (win.bookRevision >= 0 && !win.notebookAcceptsNotes(win.bookById(chosenId)))
                return qsTr("Faristol cannot move notes into a shared, encrypted or locked notebook.")
            return win.noteMoveReason(note)
        }
        function choose(target) {
            note = target
            returnFocus = win.activeFocusItem
            moveNotePicker.reset(currentNotebookId)
            open()
        }
        function confirm() {
            if (!canMove)
                return
            const target = note, notebookId = chosenId
            close()
            win.moveNote(target, notebookId)
        }
        onAccepted:confirm()
        onOpened:moveNotePicker.forceActiveFocus(Qt.TabFocusReason)
        onClosed:{
            // A successful move places the focus again once its result arrives (focusAfterMove).
            win.queueFocusMove(() => {
                if (returnFocus?.visible)
                    returnFocus.forceActiveFocus(Qt.OtherFocusReason)
                else
                    win.restoreFocus("view")
            })
        }

        contentItem:ColumnLayout {
            NotebookScopePicker {
                id:moveNotePicker
                objectName:"moveNotePicker"
                Layout.fillWidth:true
                Layout.fillHeight:true
                allowAll:false
                showCovered:false
                accessibleName:qsTr("Destination notebook")
                notebooks:moveNoteDialog.note && win.books.revision >= 0 ? win.notebookPickerRows() : []
                Keys.onReturnPressed:moveNoteDialog.confirm()
                Keys.onEnterPressed:moveNoteDialog.confirm()
            }
            C.Label {
                objectName:"moveNoteBlocked"
                Layout.fillWidth:true
                visible:!!moveNoteDialog.blockedReason
                text:moveNoteDialog.blockedReason
                textFormat:Text.PlainText
                wrapMode:Text.Wrap
                activeFocusOnTab:true
                Accessible.role:Accessible.StaticText
                Accessible.name:text
            }
        }
        footer:C.DialogButtonBox {
            C.Button {
                id:moveNoteConfirm
                objectName:"moveNoteConfirm"
                text:qsTr("Move")
                icon.name:win.themedIcon("edit-move")
                enabled:moveNoteDialog.canMove
                Accessible.name:text
                Accessible.description:moveNoteDialog.blockedReason
                C.DialogButtonBox.buttonRole:C.DialogButtonBox.AcceptRole
            }
            C.Button {
                objectName:"moveNoteCancel"
                text:qsTr("Cancel")
                icon.name:win.themedIcon("dialog-cancel")
                C.DialogButtonBox.buttonRole:C.DialogButtonBox.RejectRole
            }
        }
    }
    // Moves one notebook, with everything inside it, to another notebook or to the top level (issue
    // #100). Nothing is chosen at first, and Move stays disabled until the choice is a valid target.
    C.Dialog {
        id:moveNotebookDialog
        objectName:"moveNotebookDialog"
        modal:true
        anchors.centerIn:parent
        width:Math.min(28*win.u,win.width-2*K.Units.largeSpacing)
        title:qsTr("Move “%1”").arg(notebookTitle)
        closePolicy:C.Popup.CloseOnEscape

        // The notebook to move. It stays after the dialog closes, as in moveNoteDialog.
        property var notebook:null
        property Item returnFocus
        readonly property string notebookTitle:notebook ? notebook.title || qsTr("Untitled notebook") : ""
        // The chosen notebook ID, "" for the top level, or undefined for no choice.
        readonly property var chosenId:moveNotebookPicker.currentValue
        readonly property bool canMove:win.canMoveNotebookTo(notebook, chosenId)
        // Why Move is disabled for the chosen target, or "".
        readonly property string blockedReason:!notebook || chosenId === undefined ? ""
            : win.notebookTargetReason(notebook, chosenId) || win.notebookMoveReason(notebook)
        function choose(target, focusTarget) {
            notebook = target
            returnFocus = focusTarget
            moveNotebookPicker.reset("-")
            open()
        }
        function confirm() {
            if (!canMove)
                return
            const target = notebook, parentId = chosenId
            close()
            win.moveNotebook(target, parentId)
        }
        onAccepted:confirm()
        onOpened:moveNotebookPicker.forceActiveFocus(Qt.TabFocusReason)
        onClosed:{
            // A successful move places the focus again once its result arrives (focusAfterMove).
            win.queueFocusMove(() => {
                if (returnFocus?.visible)
                    returnFocus.forceActiveFocus(Qt.OtherFocusReason)
                else
                    win.restoreFocus("view")
            })
        }

        contentItem:ColumnLayout {
            NotebookScopePicker {
                id:moveNotebookPicker
                objectName:"moveNotebookPicker"
                Layout.fillWidth:true
                Layout.fillHeight:true
                allowAll:true
                pinnedLabel:qsTr("Top level")
                pinnedEnabled:!!moveNotebookDialog.notebook && !!win.notebookParent(win.bookById(moveNotebookDialog.notebook.id))
                showCovered:false
                accessibleName:qsTr("Destination notebook")
                notebooks:moveNotebookDialog.notebook && win.books.revision >= 0 ? win.notebookPickerRows() : []
                Keys.onReturnPressed:moveNotebookDialog.confirm()
                Keys.onEnterPressed:moveNotebookDialog.confirm()
            }
            C.Label {
                objectName:"moveNotebookBlocked"
                Layout.fillWidth:true
                visible:!!moveNotebookDialog.blockedReason
                text:moveNotebookDialog.blockedReason
                textFormat:Text.PlainText
                wrapMode:Text.Wrap
                activeFocusOnTab:true
                Accessible.role:Accessible.StaticText
                Accessible.name:text
            }
        }
        footer:C.DialogButtonBox {
            C.Button {
                objectName:"moveNotebookConfirm"
                text:qsTr("Move")
                icon.name:win.themedIcon("edit-move")
                enabled:moveNotebookDialog.canMove
                Accessible.name:text
                Accessible.description:moveNotebookDialog.blockedReason
                C.DialogButtonBox.buttonRole:C.DialogButtonBox.AcceptRole
            }
            C.Button {
                objectName:"moveNotebookCancel"
                text:qsTr("Cancel")
                icon.name:win.themedIcon("dialog-cancel")
                C.DialogButtonBox.buttonRole:C.DialogButtonBox.RejectRole
            }
        }
    }
    C.Dialog {
        id:discard;modal:true;anchors.centerIn:parent;title:qsTr("Discard this draft?")
        standardButtons:C.Dialog.Discard|C.Dialog.Cancel
        onDiscarded:{
            const exitApp=win.quitting, leave=win.disconnecting, trashed=win.trashingNote
            win.discardDraft();close()
            // The window closes again, and its final pass hides it or quits (issue #40).
            if(exitApp)win.close()
            else if(leave)win.disconnectLibrary()
            else if(trashed)win.trashNote(trashed)
        }
        // Cancel after a close keeps the window, so a full quit that asked for it ends (issue #40).
        onRejected:if(win.quitting)win.faristolShell?.cancelQuit()
        onClosed:{
            win.quitting=false;win.disconnecting=false;win.trashingNote=null
            // Closing the dialog returns focus to the hidden editor, so move it again.
            if(!win.editing)win.restoreFocus("reader")
        }
    }
}
