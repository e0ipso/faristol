import QtQuick
import QtTest
import "../src" as Folio

// Reading a Joplin sync folder as the library (JOPL-0101). Every folder is a disposable folder
// that the harness creates in a temporary directory, never a Joplin profile.
TestCase {
    id: test
    name: "SyncFolder"
    when: windowShown

    // connectedtest.cpp exposes the harness objects as context properties.
    // qmllint disable unqualified
    readonly property var lib: library
    readonly property var fixture: harnessFixture
    // qmllint enable unqualified

    property var win
    Component { id: folio; Folio.Main {} }

    // Text that must never reach a message: file contents stay out of what Folio shows.
    readonly property string secret: "SECRET-MARKER-5b2e"

    readonly property string travel: "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
    readonly property string archive: "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
    readonly property string trashedBook: "cccccccccccccccccccccccccccccccc"
    readonly property string lockedBook: "dddddddddddddddddddddddddddddddd"
    readonly property string packing: "0123456789abcdef0123456789abcdef"
    readonly property string route: "1123456789abcdef0123456789abcdef"
    readonly property string htmlNote: "2123456789abcdef0123456789abcdef"
    readonly property string trashedNote: "3123456789abcdef0123456789abcdef"
    readonly property string conflict: "4123456789abcdef0123456789abcdef"
    readonly property string lockedNote: "5123456789abcdef0123456789abcdef"
    readonly property string resource: "6123456789abcdef0123456789abcdef"

    SignalSpy { id: ready; target: test.lib; signalName: "libraryReady" }
    SignalSpy { id: bodies; target: test.lib; signalName: "searchBodiesReady" }
    SignalSpy { id: failures; target: test.lib; signalName: "failed" }
    SignalSpy { id: opened; target: test.lib; signalName: "noteReady" }
    SignalSpy { id: openFailures; target: test.lib; signalName: "noteOpenFailed" }
    SignalSpy { id: previews; target: test.lib; signalName: "notePreviewReady" }
    SignalSpy { id: notebooks; target: test.lib; signalName: "notebookResolved" }

    function init() {
        for (const spy of [ready, bodies, failures, opened, openFailures, previews, notebooks])
            spy.clear()
    }

    function cleanup() {
        fixture.recordAnnouncements(false)
        if (win)
            win.destroy()
        win = null
    }

    // An item file as Joplin's BaseItem.serialize writes it: the title, the body when it is not
    // empty, then one property per line.
    function item(title, body, props) {
        const lines = []
        if (title !== undefined)
            lines.push(title, "")
        if (body)
            lines.push(body, "")
        for (const key of Object.keys(props))
            lines.push(key + ": " + props[key])
        return lines.join("\n")
    }

    function notebook(id, title, props) {
        return item(title, "", Object.assign({
            id: id, created_time: "2026-11-01T09:00:00.000Z", updated_time: "2026-11-01T09:00:00.000Z",
            user_created_time: "", user_updated_time: "", encryption_cipher_text: "", encryption_applied: 0,
            parent_id: "", is_shared: 0, share_id: "", master_key_id: "", icon: "", deleted_time: 0, type_: 2
        }, props))
    }

    function note(id, parent, title, body, updated, props) {
        return item(title, body, Object.assign({
            id: id, parent_id: parent, created_time: "2026-11-01T09:00:00.000Z", updated_time: updated,
            is_conflict: 0, latitude: "0.00000000", author: "", source_url: "", is_todo: 0, todo_due: 0,
            todo_completed: 0, source: "joplin-desktop", markup_language: 1, encryption_cipher_text: "",
            encryption_applied: 0, is_shared: 0, share_id: "", conflict_original_id: "", deleted_time: 0, type_: 1
        }, props))
    }

    function makeFolder(files) {
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"}))
        for (const name of Object.keys(files))
            fixture.writeSyncFile(path, name, files[name])
        return path
    }

    // A folder with every kind of entry that the folder source must read or ignore.
    function libraryFolder() {
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"}))
        for (const directory of ["locks", ".resource", "temp", "notes"])
            fixture.makeSyncDirectory(path, directory)
        const files = {}
        files[travel + ".md"] = notebook(travel, "Travel", {icon: "{\"emoji\":\"🧳\"}"})
        files[archive + ".md"] = notebook(archive, "Archive", {parent_id: travel})
        files[trashedBook + ".md"] = notebook(trashedBook, "Old trips", {deleted_time: 1764000000000})
        files[lockedBook + ".md"] = item(undefined, "", {
            id: lockedBook, parent_id: "", updated_time: "2026-11-01T09:00:00.000Z", deleted_time: 0, type_: 2,
            encryption_applied: 1, encryption_cipher_text: secret
        })
        files[packing + ".md"] = note(packing, travel, "Packing list", "# Packing\n\nPassport and charger\n\nlast line",
                                      "2026-11-03T10:00:00.000Z", {author: "First\\nSecond"})
        files[route + ".md"] = note(route, archive, "Route", "Coastal road", "2026-11-02T10:00:00.000Z", {})
        files[htmlNote + ".md"] = note(htmlNote, travel, "Clipped page", "<p>Ferry timetable</p>", "2026-11-01T10:00:00.000Z",
                                       {markup_language: 2})
        files[trashedNote + ".md"] = note(trashedNote, travel, "Trashed", "Hidden trash body", "2026-11-04T10:00:00.000Z",
                                          {deleted_time: 1764000000000})
        files[conflict + ".md"] = note(conflict, travel, "Packing list", "Conflict copy body", "2026-11-05T10:00:00.000Z",
                                       {is_conflict: 1})
        files[lockedNote + ".md"] = item(undefined, "", {
            id: lockedNote, parent_id: travel, updated_time: "2026-11-01T08:00:00.000Z", deleted_time: 0, type_: 1,
            encryption_applied: 1, encryption_cipher_text: secret
        })
        files[resource + ".md"] = item("photo.jpg", "", {id: resource, mime: "image/jpeg", type_: 4})
        // Entries that are not root item files.
        files["locks/" + "eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee.md"] = note("eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee", travel, "In locks", "x", "2026-11-01T10:00:00.000Z", {})
        files[".resource/" + "ffffffffffffffffffffffffffffffff.md"] = note("ffffffffffffffffffffffffffffffff", travel, "In resource", "x", "2026-11-01T10:00:00.000Z", {})
        files["temp/" + "9999999999999999999999999999999a.md"] = note("9999999999999999999999999999999a", travel, "In temp", "x", "2026-11-01T10:00:00.000Z", {})
        files["notes/" + "8888888888888888888888888888888a.md"] = note("8888888888888888888888888888888a", travel, "In notes", "x", "2026-11-01T10:00:00.000Z", {})
        files["README.md"] = "Not an item"
        files[packing + ".md.folio-tmp"] = note(packing, travel, "Temporary", "x", "2026-11-01T10:00:00.000Z", {})
        for (const name of Object.keys(files))
            fixture.writeSyncFile(path, name, files[name])
        return path
    }

    function load(path) {
        compare(lib.openSyncFolder(path), "")
        tryCompare(ready, "count", 1)
        compare(lib.source, "folder")
        return {folders: ready.signalArguments[0][0], notes: ready.signalArguments[0][1]}
    }

    function ids(rows) {
        return rows.map(row => row.id)
    }

    function test_loadsNotebooksAndNotes() {
        const path = libraryFolder()
        const before = fixture.syncFolderSnapshot(path)
        const library = load(path)

        // Trashed notebooks stay out. The encrypted notebook shows as locked.
        compare(ids(library.folders), [archive, lockedBook, travel])
        const travelRow = library.folders.find(row => row.id === travel)
        compare(travelRow.title, "Travel")
        compare(travelRow.icon, "{\"emoji\":\"🧳\"}")
        compare(library.folders.find(row => row.id === archive).parent_id, travel)
        compare(library.folders.find(row => row.id === lockedBook).title, "Encrypted notebook")
        verify(JSON.stringify(library).indexOf(secret) < 0, "The cipher text stays out of the library")

        // Newest first. Trashed notes, conflict copies, resources and files outside the root stay out.
        compare(ids(library.notes), [packing, route, htmlNote, lockedNote])
        const packingRow = library.notes[0]
        compare(packingRow.title, "Packing list")
        compare(packingRow.parent_id, travel)
        compare(packingRow.updated_time, Date.UTC(2026, 10, 3, 10))
        compare(packingRow.author, "First\nSecond")
        verify(!("body" in packingRow))
        compare(failures.count, 0)

        compare(fixture.syncFolderSnapshot(path), before, "Reading the folder changes nothing in it")
    }

    function test_opensNotesFromTheFolder() {
        const path = libraryFolder()
        const before = fixture.syncFolderSnapshot(path)
        load(path)

        lib.loadNote(packing, 1)
        compare(opened.count, 1)
        const packingNote = opened.signalArguments[0][1]
        compare(packingNote.body, "# Packing\n\nPassport and charger\n\nlast line")
        compare(packingNote.title, "Packing list")
        compare(packingNote.editable, false)

        // Encrypted notes show as locked with no content.
        lib.loadNote(lockedNote, 2)
        compare(opened.count, 2)
        const locked = opened.signalArguments[1][1]
        compare(locked.title, "Encrypted note")
        verify(!("body" in locked))
        verify(JSON.stringify(locked).indexOf(secret) < 0, "The cipher text stays out of the reader")

        // Conflict copies and trashed notes still open by ID; a trashed note's preview hides its body.
        lib.loadNote(conflict, 3)
        compare(opened.signalArguments[2][1].is_conflict, 1)
        compare(opened.signalArguments[2][1].body, "Conflict copy body")
        lib.previewNote(trashedNote, 4)
        compare(previews.count, 1)
        verify(!("body" in previews.signalArguments[0][1]))

        // IDs from QML never reach a path unless they are item IDs.
        lib.loadNote("../" + packing, 5)
        lib.loadNote("locks/eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee", 6)
        lib.loadNote(travel, 7)
        compare(openFailures.count, 3)
        compare(opened.count, 3)

        lib.loadNotebook(archive, 8)
        compare(notebooks.signalArguments[0][1].title, "Archive")
        compare(notebooks.signalArguments[0][2], "")
        lib.loadNotebook(trashedBook, 9)
        verify(notebooks.signalArguments[1][2] !== "")

        compare(fixture.syncFolderSnapshot(path), before, "Opening notes changes nothing in the folder")
    }

    function test_indexesBodiesForSearch() {
        load(libraryFolder())
        compare(bodies.count, 1)
        const batch = bodies.signalArguments[0][0]
        compare(Object.keys(batch).sort(), [htmlNote, packing, route].sort())
        compare(batch[packing].body, "# Packing\n\nPassport and charger\n\nlast line")
        compare(batch[packing].markup_language, 1)
        compare(batch[htmlNote].markup_language, 2)
    }

    function test_skipsMalformedFilesWithoutQuotingThem() {
        const files = {}
        files[packing + ".md"] = note(packing, travel, "Kept", "Body", "2026-11-03T10:00:00.000Z", {})
        files[route + ".md"] = "Title\n\nBody\n\nid: " + route + "\n" + secret + " without a colon\ntype_: 1"
        files[htmlNote + ".md"] = item("No type", "", {id: htmlNote, parent_id: travel})
        files[trashedNote + ".md"] = note(packing, travel, "Wrong ID", secret, "2026-11-03T10:00:00.000Z", {})
        files[conflict + ".md"] = note(conflict, travel, "Bad time", secret, "yesterday " + secret, {})
        files[lockedNote + ".md"] = note(lockedNote, travel, "Bad number", secret, "2026-11-03T10:00:00.000Z", {deleted_time: secret})
        const path = makeFolder(files)
        const before = fixture.syncFolderSnapshot(path)
        const library = load(path)
        compare(ids(library.notes), [packing])
        compare(failures.count, 1)
        const message = failures.signalArguments[0][0]
        verify(message.indexOf("skipped 5 files") >= 0, message)
        verify(message.indexOf(secret) < 0, message)
        compare(fixture.syncFolderSnapshot(path), before)
    }

    function test_reportsOneSkippedFile() {
        const files = {}
        files[packing + ".md"] = "not an item"
        load(makeFolder(files))
        compare(failures.count, 1)
        verify(failures.signalArguments[0][0].indexOf("skipped 1 file ") >= 0, failures.signalArguments[0][0])
    }

    function test_foldersAreNotSaved() {
        load(libraryFolder())
        lib.saveNote(travel, {}, {title: "New", body: "Body"})
        compare(failures.count, 1)
        verify(failures.signalArguments[0][0].indexOf("cannot save") >= 0, failures.signalArguments[0][0])
        verify(!lib.editable({id: packing, parent_id: travel}))
    }

    // JOPL-0137: each folder note says why Folio cannot edit it.
    function test_readOnlyReasons() {
        const path = libraryFolder()
        load(path)
        const reasons = {}
        reasons[packing] = "library"
        reasons[htmlNote] = "html"
        reasons[lockedNote] = "encrypted"
        for (const id of Object.keys(reasons)) {
            opened.clear()
            lib.loadNote(id, 7)
            tryCompare(opened, "count", 1)
            const note = opened.signalArguments[0][1]
            compare(note.read_only_reason, reasons[id], id)
            compare(note.editable, false, id)
        }
    }

    function test_anotherLibraryReplacesAPendingRead() {
        const path = libraryFolder()
        compare(lib.openSyncFolder(path), "")
        lib.openFixture([{id: "f", title: "Sample"}], [])
        compare(lib.source, "fixture")
        compare(ready.count, 1)
        wait(50)
        compare(ready.count, 1, "The dropped folder read never replaces the sample library")
        compare(lib.source, "fixture")
    }

    function test_mainShowsTheFolderLibrary() {
        const path = libraryFolder()
        fixture.clearSettings()
        fixture.setSetting("Connection/syncFolder", path)
        win = folio.createObject(test)
        verify(win)
        compare(win.librarySource, "folder")
        // The folder is read after Main finishes opening it.
        tryVerify(() => win.books.length > 0)
        compare(win.librarySource, "folder")
        compare(win.problem, "")
        compare(win.books.map(book => book.id), [archive, lockedBook, travel])
        compare(win.notes.map(row => row.id), [packing, route, htmlNote, lockedNote])
        fixture.clearSettings()
    }

    // JOPL-0140: search matches the note bodies that the folder source indexes.
    function test_searchFindsFolderNoteBodies() {
        const path = libraryFolder()
        fixture.clearSettings()
        fixture.setSetting("Connection/syncFolder", path)
        win = folio.createObject(test)
        verify(win)
        tryVerify(() => win.searchBodies.has(packing) && win.searchBodies.has(htmlNote))
        const field = findChild(win.contentItem, "searchField")
        verify(field)
        // "charger" appears only in the body of "Packing list"; "Ferry" only in the HTML note body.
        field.text = "charger"
        tryCompare(win, "query", "charger")
        compare(win.searchResults.notes.map(result => result.id), [packing])
        const hit = win.searchResults.notes[0]
        verify(!hit.titleMatch)
        compare(hit.matchRanges.excerpt.map(range => hit.excerpt.substr(range.start, range.length)), ["charger"])
        field.text = "ferry"
        compare(win.searchResults.notes.map(result => result.id), [htmlNote])
        // Title search is unchanged.
        field.text = "route"
        compare(win.searchResults.notes.map(result => result.id), [route])
        compare(win.searchResults.notes[0].titleMatch, true)
        fixture.clearSettings()
    }

    function control(name) {
        const item = findChild(win.contentItem, name)
        verify(item, "Missing control: " + name)
        return item
    }

    function findVisibleItem(item, matches) {
        if (!item.visible)
            return null
        if (matches(item))
            return item
        for (const child of item.children) {
            const match = findVisibleItem(child, matches)
            if (match)
                return match
        }
        return null
    }

    function openFolderWindow(path) {
        fixture.clearSettings()
        fixture.setSetting("Connection/syncFolder", path)
        win = folio.createObject(test)
        verify(win)
        win.requestActivate()
        tryCompare(win, "active", true)
        tryVerify(() => win.books.length > 0)
        compare(win.librarySource, "folder")
    }

    // Cross-ticket flow: a sync folder library (JOPL-0101) opens a note in the reader with the
    // read-only notice and the Joplin handoff (JOPL-0137), and its #tag link searches the folder
    // note bodies (JOPL-0127, JOPL-0140).
    function test_folderNoteReadOnlyAndTagSearch() {
        const tagged = "a123456789abcdef0123456789abcdef"
        const pouch = "b123456789abcdef0123456789abcdef"
        const gearbox = "c123456789abcdef0123456789abcdef"
        const files = {}
        files[travel + ".md"] = notebook(travel, "Travel", {})
        files[archive + ".md"] = notebook(archive, "Archive", {})
        files[tagged + ".md"] = note(tagged, travel, "Packing", "Pack the #gear bag.\n\n```sh\necho #gear\n```",
                                     "2026-11-03T10:00:00.000Z", {})
        files[pouch + ".md"] = note(pouch, archive, "Pouch", "Charger in the #Gear pouch.", "2026-11-02T10:00:00.000Z", {})
        files[gearbox + ".md"] = note(gearbox, travel, "Car", "Check the #gearbox oil.", "2026-11-01T10:00:00.000Z", {})
        fixture.handoff = ""
        openFolderWindow(makeFolder(files))
        tryVerify(() => [tagged, pouch, gearbox].every(id => win.searchBodies.has(id)))

        win.openNoteInNotebook(win.notes.find(row => row.id === tagged))
        tryVerify(() => win.current?.id === tagged && !win.pending)
        compare(win.current.read_only_reason, "library")
        verify(!win.canEdit)
        const text = "Folio does not edit notes in this library."
        compare(win.readOnlyText, text)
        const notice = control("readOnlyNotice")
        verify(notice.visible)
        compare(notice.text, text)
        const handoff = notice.actions[0]
        compare(handoff.text, "Open in Joplin")
        verify(handoff.visible, "A folder note offers the Joplin handoff")
        handoff.trigger()
        compare(fixture.handoff, "joplin://x-callback-url/openNote?id=" + tagged)
        const edit = control("editNoteAction")
        verify(!edit.enabled)
        compare(edit.Accessible.description, text)

        let reader
        tryVerify(() => !!(reader = findVisibleItem(control("readerScroll"), item => item.objectName === "noteBody")
                           ) && reader.links.length === 1)
        compare(reader.links[0].href, "folio-tag:gear", "The tag inside code is not a link")
        for (let step = 0; step < 40 && win.activeFocusItem?.objectName !== "readerLink"; ++step)
            keyClick(Qt.Key_Tab)
        compare(win.activeFocusItem.objectName, "readerLink")
        compare(win.activeFocusItem.Accessible.name, "Search for tag #gear")
        keyClick(Qt.Key_Return)
        tryCompare(win, "searchActive", true)
        compare(win.query, "#gear")
        tryCompare(win.searchResults.notes, "length", 2)
        compare(win.searchResults.notes.map(result => result.id).sort(), [tagged, pouch])
        compare(win.searchResults.notebooks.length, 0, "A tag search lists no notebooks")
        fixture.clearSettings()
    }

    // Cross-ticket flow: a skipped folder file (JOPL-0101) is shown in the window alert and spoken
    // once, assertively (JOPL-0142), without the file contents.
    function test_skippedFolderFileIsAnnounced() {
        const files = {}
        files[travel + ".md"] = notebook(travel, "Travel", {})
        files[packing + ".md"] = "not an item " + secret
        fixture.recordAnnouncements(true)
        openFolderWindow(makeFolder(files))
        tryVerify(() => win.problem.indexOf("skipped 1 file ") >= 0, 5000, win.problem)
        verify(win.problem.indexOf(secret) < 0, "The alert never quotes the file")
        wait(50)
        const spoken = fixture.announcements().filter(entry => entry.message === win.problem)
        compare(spoken.map(entry => entry.assertive ? "assertive" : "polite"), ["assertive"])
        verify(fixture.announcements().every(entry => entry.message.indexOf(secret) < 0))
        fixture.clearSettings()
    }
}
