import QtQuick
import QtTest
import com.canpicasoft.faristol.library
import QtQuick.Controls as Controls
import "../src" as Faristol
import "../src/AnnouncementQueue.js" as AnnouncementQueue

// Reading a Joplin sync folder as the library (JOPL-0101) and saving notes into it (JOPL-0102).
// Every folder is a disposable folder that the harness creates in a temporary directory, never a
// Joplin profile.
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
    Component { id: faristol; Faristol.Main {} }

    // Text that must never reach a message: file contents stay out of what Faristol shows.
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

    property bool recordReadySignal: true
    SignalSpy { id: ready; target: test.recordReadySignal ? test.lib : null; signalName: "libraryReady" }
    SignalSpy { id: listed; target: test.lib; signalName: "libraryListed" }
    SignalSpy { id: bodies; target: test.lib; signalName: "searchBodiesReady" }
    SignalSpy { id: searchDone; target: test.lib; signalName: "searchLoadFinished" }
    SignalSpy { id: reconciled; target: test.lib; signalName: "searchNotesReconciled" }
    SignalSpy { id: failures; target: test.lib; signalName: "failed" }
    SignalSpy { id: opened; target: test.lib; signalName: "noteReady" }
    SignalSpy { id: openFailures; target: test.lib; signalName: "noteOpenFailed" }
    SignalSpy { id: previews; target: test.lib; signalName: "notePreviewReady" }
    SignalSpy { id: previewFailures; target: test.lib; signalName: "notePreviewFailed" }
    SignalSpy { id: notebooks; target: test.lib; signalName: "notebookResolved" }
    SignalSpy { id: saves; target: test.lib; signalName: "saved" }
    SignalSpy { id: conflicts; target: test.lib; signalName: "saveConflict" }
    SignalSpy { id: createFailures; target: test.lib; signalName: "resourceCreateFailed" }
    SignalSpy { id: deletions; target: test.lib; signalName: "resourceDeleted" }
    SignalSpy { id: notebookCreates; target: test.lib; signalName: "notebookCreateFinished" }
    SignalSpy { id: synced; target: test.lib; signalName: "syncFinished" }
    Component { id: searchResults; SignalSpy {} }
    // Holds the worker threads as soon as the folder's rows are listed, before the source queues
    // its search body read (JOPL-0230).
    Connections {
        id: workerHold
        target: test.lib
        enabled: false
        function onLibraryListed() {
            test.fixture.holdWorkers()
        }
    }

    function init() {
        for (const spy of [ready, listed, bodies, searchDone, reconciled, failures, opened, openFailures, previews, previewFailures, notebooks, saves, conflicts, deletions, notebookCreates, synced])
            spy.clear()
    }

    function cleanup() {
        fixture.stopGuiTimer()
        recordReadySignal = true
        workerHold.enabled = false
        fixture.releaseWorkers()
        fixture.lockSearchIndex(false)
        fixture.recordAnnouncements(false)
        fixture.restorePortal(lib)
        fixture.setFlatpakId(false)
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
        files[packing + ".md.faristol-tmp"] = note(packing, travel, "Temporary", "x", "2026-11-01T10:00:00.000Z", {})
        for (const name of Object.keys(files))
            fixture.writeSyncFile(path, name, files[name])
        return path
    }

    // The library once every row has arrived. The rows arrive in parts (JOPL-0211), so they are
    // sorted here as the source sorts them: notebooks by title, notes newest first.
    function load(path) {
        compare(lib.openSyncFolder(path), "")
        tryCompare(listed, "count", 1, 120000)
        compare(ready.count, 1)
        compare(lib.sourceKind, LibrarySource.Folder)
        const folders = lib.notebooks.rows().sort((a, b) => a.title.localeCompare(b.title) || (a.id < b.id ? -1 : a.id > b.id ? 1 : 0))
        const notes = lib.notes.rows().sort((a, b) => b.updated_time - a.updated_time || (a.id < b.id ? -1 : a.id > b.id ? 1 : 0))
        return {folders: folders, notes: notes}
    }

    // Every search body of the finished body read. A worker reads the bodies after the library
    // and sends them in batches (JOPL-0208).
    function searchBatches() {
        tryCompare(searchDone, "count", 1, 20000)
        const merged = {}
        for (const args of bodies.signalArguments)
            Object.assign(merged, args[0])
        return merged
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

        // Notes open on a worker thread, so the answer comes after control returns (JOPL-0208).
        lib.loadNote(packing, 1)
        compare(opened.count, 0)
        tryCompare(opened, "count", 1)
        const packingNote = opened.signalArguments[0][1]
        compare(packingNote.body, "# Packing\n\nPassport and charger\n\nlast line")
        compare(packingNote.title, "Packing list")
        compare(packingNote.editable, true)

        // Encrypted notes show as locked with no content.
        lib.loadNote(lockedNote, 2)
        tryCompare(opened, "count", 2)
        const locked = opened.signalArguments[1][1]
        compare(locked.title, "Encrypted note")
        verify(!("body" in locked))
        verify(JSON.stringify(locked).indexOf(secret) < 0, "The cipher text stays out of the reader")

        // Conflict copies and trashed notes still open by ID; a trashed note's preview hides its body.
        lib.loadNote(conflict, 3)
        tryCompare(opened, "count", 3)
        compare(opened.signalArguments[2][1].is_conflict, 1)
        compare(opened.signalArguments[2][1].body, "Conflict copy body")
        lib.previewNote(trashedNote, 4)
        tryCompare(previews, "count", 1)
        verify(!("body" in previews.signalArguments[0][1]))

        // IDs from QML never reach a path unless they are item IDs.
        lib.loadNote("../" + packing, 5)
        lib.loadNote("locks/eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee", 6)
        lib.loadNote(travel, 7)
        tryCompare(openFailures, "count", 3)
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
        const batch = searchBatches()
        compare(searchDone.signalArguments[0][0], true)
        compare(Object.keys(batch).sort(), [htmlNote, packing, route].sort())
        compare(batch[packing].body, "# Packing\n\nPassport and charger\n\nlast line")
        compare(batch[packing].markup_language, 1)
        compare(batch[htmlNote].markup_language, 2)
    }

    // JOPL-0208: the library keeps only metadata. A large file is read in two parts for it, and
    // its body is read when the note opens, from the file as it is then.
    function test_readsNoteBodiesOnDemand() {
        const files = {}
        files[travel + ".md"] = notebook(travel, "Travel", {})
        // Longer than the parts the metadata read takes, with blank lines and property-like lines.
        const longBody = Array.from({length: 1500}, (_, line) => line % 7 ? "Line " + line + ": text" : "").join("\n")
        files[packing + ".md"] = note(packing, travel, "Big note", longBody, "2026-11-03T10:00:00.000Z", {})
        // A property block longer than those parts, so the whole file is read.
        files[route + ".md"] = note(route, travel, "Long properties", longBody, "2026-11-02T10:00:00.000Z",
                                    {user_data: "x".repeat(9000)})
        files[htmlNote + ".md"] = note(htmlNote, travel, "Small", "Short body", "2026-11-01T10:00:00.000Z", {})
        const path = makeFolder(files)
        const library = load(path)
        compare(ids(library.notes), [packing, route, htmlNote])
        compare(library.notes.map(row => row.title), ["Big note", "Long properties", "Small"])
        compare(library.notes[0].updated_time, Date.UTC(2026, 10, 3, 10))
        compare(library.notes[1].user_data, "x".repeat(9000))
        verify(library.notes.every(row => !("body" in row)))
        compare(loaded(packing).body, longBody)
        compare(loaded(route).body, longBody)
        compare(searchBatches()[packing].body, longBody)

        // A note whose file changed after the library loaded opens with its current body.
        fixture.writeSyncFile(path, htmlNote + ".md",
                              note(htmlNote, travel, "Small", "Changed on disk", "2026-11-01T11:00:00.000Z", {}))
        compare(loaded(htmlNote).body, "Changed on disk")
    }

    // JOPL-0208: the source keeps the 8 notes it opened last. A cached note is used only while its
    // file keeps its size and modification time.
    function test_cachesRecentlyOpenedNotes() {
        const files = {}
        files[travel + ".md"] = notebook(travel, "Travel", {})
        const id = index => "7" + String(index).padStart(31, "0")
        for (let index = 0; index < 10; ++index)
            files[id(index) + ".md"] = note(id(index), travel, "Note " + index, "Body " + index + " aaaa", "2026-11-03T10:00:00.000Z", {})
        const path = makeFolder(files)
        load(path)
        const name = id(0) + ".md"
        compare(loaded(id(0)).body, "Body 0 aaaa")

        // The same size and time: the cache answers with the body it read.
        const time = Number(fixture.syncFolderSnapshot(path)[name].split(":")[0])
        fixture.writeSyncFile(path, name, note(id(0), travel, "Note 0", "Body 0 bbbb", "2026-11-03T10:00:00.000Z", {}))
        fixture.setSyncFileTime(path, name, time)
        compare(loaded(id(0)).body, "Body 0 aaaa")

        // Eight other notes push it out, so the next open reads the file.
        for (let index = 1; index <= 8; ++index)
            compare(loaded(id(index)).body, "Body " + index + " aaaa")
        compare(loaded(id(0)).body, "Body 0 bbbb")

        // Seven others keep it, and a newer time reads the file again.
        for (let index = 1; index <= 7; ++index)
            loaded(id(index))
        fixture.writeSyncFile(path, name, note(id(0), travel, "Note 0", "Body 0 cccc", "2026-11-03T10:00:00.000Z", {}))
        fixture.setSyncFileTime(path, name, time + 2000)
        compare(loaded(id(0)).body, "Body 0 cccc")
    }

    // JOPL-0208: a note whose file is gone or broken fails to open, cached or not.
    function test_reportsNoteReadFailures() {
        const path = libraryFolder()
        load(path)
        compare(loaded(packing).title, "Packing list")
        fixture.removeSyncFile(path, packing + ".md")
        opened.clear()
        lib.loadNote(packing, 2)
        tryCompare(openFailures, "count", 1)
        compare(openFailures.signalArguments[0][0], 2)
        lib.previewNote(packing, 3)
        tryCompare(previewFailures, "count", 1)
        fixture.writeSyncFile(path, route + ".md", "Route\n\nno properties " + secret)
        lib.loadNote(route, 4)
        tryCompare(openFailures, "count", 2)
        verify(openFailures.signalArguments[1][1].indexOf(secret) < 0)
        compare(opened.count, 0)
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

    // A folder with end-to-end encryption opens read-only, and nothing in it is written.
    function test_encryptedFoldersAreNotSaved() {
        const files = {}
        files[travel + ".md"] = notebook(travel, "Travel", {})
        files[packing + ".md"] = note(packing, travel, "Packing list", "Body", "2026-11-03T10:00:00.000Z", {})
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: true, updatedTime: 0}, appMinVersion: "3.7.0"}))
        for (const name of Object.keys(files))
            fixture.writeSyncFile(path, name, files[name])
        const before = fixture.syncFolderSnapshot(path)
        const library = load(path)
        compare(lib.syncFolderReadOnly, true)
        // The worker thread lists the rows (JOPL-0204), and they show the read-only folder too.
        compare(library.notes[0].editable, false)
        compare(library.notes[0].read_only_reason, "library")
        lib.loadNote(packing, 1)
        tryCompare(opened, "count", 1)
        const loaded = opened.signalArguments[0][1]
        compare(loaded.editable, false)
        compare(loaded.read_only_reason, "library")
        verify(!lib.editable(loaded))
        lib.saveNote(travel, loaded, {body: "Changed"})
        lib.saveNote(travel, {}, {title: "New", body: "Body"})
        compare(failures.count, 2)
        verify(failures.signalArguments[0][0].indexOf("end-to-end encryption") >= 0, failures.signalArguments[0][0])
        compare(saves.count, 0)
        compare(fixture.syncFolderSnapshot(path), before)
    }

    // JOPL-0137: each folder note says why Faristol cannot edit it.
    function test_readOnlyReasons() {
        const path = libraryFolder()
        const library = load(path)
        const reasons = {}
        reasons[packing] = ""
        reasons[htmlNote] = "html"
        reasons[lockedNote] = "encrypted"
        for (const id of Object.keys(reasons)) {
            // The listed row says the same as the opened note (JOPL-0204).
            const row = library.notes.find(note => note.id === id)
            compare(row.read_only_reason, reasons[id], id)
            compare(row.editable, reasons[id] === "", id)
            opened.clear()
            lib.loadNote(id, 7)
            tryCompare(opened, "count", 1)
            const note = opened.signalArguments[0][1]
            compare(note.read_only_reason, reasons[id], id)
            compare(note.editable, reasons[id] === "", id)
        }
    }

    // The property lines of an item file: every line below the last blank line.
    function properties(text) {
        const lines = text.split("\n")
        let start = lines.length
        while (start > 0 && lines[start - 1].trim() !== "")
            --start
        return lines.slice(start)
    }

    function property(text, key) {
        const line = properties(text).find(entry => entry.startsWith(key + ":"))
        return line === undefined ? undefined : line.slice(key.length + 1).trim()
    }

    function withoutTimes(lines) {
        return lines.filter(line => !/^(user_)?updated_time:/.test(line))
    }

    function modified(path, name) {
        return Number(fixture.syncFolderSnapshot(path)[name].split(":")[0])
    }

    function tempEntries(path) {
        return Object.keys(fixture.syncFolderSnapshot(path)).filter(name => name.startsWith("temp/"))
    }

    function reload(path) {
        ready.clear()
        listed.clear()
        return load(path)
    }

    // A note as Joplin Desktop writes it, with a key Faristol does not know, escaped and empty
    // values, and resource references in the body.
    function richNote() {
        return item("Packing list", "# Packing\n\n![photo](:/" + resource + ")\n\n[Ticket](:/" + route + ")", {
            id: packing, parent_id: travel, created_time: "2026-11-01T09:00:00.000Z", updated_time: "2026-11-03T10:00:00.000Z",
            is_conflict: 0, latitude: "0.00000000", longitude: "0.00000000", altitude: "0.0000", author: "First\\nSecond",
            source_url: "", is_todo: 0, todo_due: 0, todo_completed: 0, source: "joplin-desktop",
            source_application: "net.cozic.joplin-desktop", application_data: "", order: 1796205558819,
            user_created_time: "2026-11-01T09:00:00.000Z", user_updated_time: "2026-11-03T10:00:00.000Z",
            encryption_cipher_text: "", encryption_applied: 0, markup_language: 1, is_shared: 0, share_id: "",
            conflict_original_id: "", master_key_id: "", user_data: "", deleted_time: 0, is_locked: 0,
            extracted_resource_ids: "", plugin_future_key: "kept value", type_: 1
        })
    }

    function richFolder() {
        const files = {}
        files[travel + ".md"] = notebook(travel, "Travel", {})
        files[packing + ".md"] = richNote()
        return makeFolder(files)
    }

    function loaded(id) {
        opened.clear()
        lib.loadNote(id, 1)
        tryCompare(opened, "count", 1)
        return opened.signalArguments[0][1]
    }

    // JOPL-0102: an edit replaces the title or body and the two update times, and nothing else.
    function test_savesAnEditedNote() {
        const path = richFolder()
        const name = packing + ".md"
        const before = fixture.readSyncFile(path, name)
        const beforeTime = modified(path, name)
        load(path)
        const original = loaded(packing)
        verify(lib.editable(original))
        const body = original.body + "\n\nAdded line."
        lib.saveNote(travel, original, {body: body})
        compare(failures.count, 0, failures.count ? failures.signalArguments[0][0] : "")
        compare(saves.count, 1)

        const after = fixture.readSyncFile(path, name)
        verify(after.endsWith("type_: 1"), "The file ends with the last value and no newline")
        verify(after.startsWith("Packing list\n\n" + body + "\n\nid: " + packing + "\n"))
        verify(after.indexOf(":/" + resource + ")") >= 0 && after.indexOf(":/" + route + ")") >= 0)
        compare(withoutTimes(properties(after)), withoutTimes(properties(before)), "Other properties keep every byte")
        verify(properties(after).includes("author: First\\nSecond"))
        verify(properties(after).includes("source_url: "), "An empty value keeps its space")
        const updated = Date.parse(property(after, "updated_time"))
        verify(updated > Date.parse(property(before, "updated_time")))
        compare(property(after, "user_updated_time"), property(after, "updated_time"))
        verify(modified(path, name) > beforeTime, "The file mtime moves forward")
        compare(tempEntries(path), [], "No temporary file stays in temp/")

        const saved = saves.signalArguments[0][0]
        compare(saved.id, packing)
        compare(saved.body, body)
        compare(saved.updated_time, updated)
        verify(saved.editable)

        // A title edit keeps the body bytes and moves the times again.
        const secondTime = modified(path, name)
        lib.saveNote(travel, saved, {title: "Packing list, final"})
        compare(saves.count, 2)
        const again = fixture.readSyncFile(path, name)
        verify(again.startsWith("Packing list, final\n\n" + body + "\n\nid: "))
        compare(withoutTimes(properties(again)), withoutTimes(properties(before)))
        verify(Date.parse(property(again, "updated_time")) > updated)
        verify(modified(path, name) > secondTime)

        const library = reload(path)
        compare(failures.count, 0, "Faristol reads its own file as a valid item")
        compare(library.notes.find(row => row.id === packing).title, "Packing list, final")
        compare(loaded(packing).body, body)
    }

    function test_saveConflictLeavesTheFileUntouched() {
        const path = richFolder()
        const name = packing + ".md"
        load(path)
        const original = loaded(packing)
        fixture.writeSyncFile(path, name, richNote().replace("updated_time: 2026-11-03T10:00:00.000Z",
                                                             "updated_time: 2026-11-04T10:00:00.000Z"))
        const before = fixture.syncFolderSnapshot(path)
        lib.saveNote(travel, original, {body: "Draft"})
        compare(conflicts.count, 1)
        compare(saves.count, 0)
        compare(failures.count, 0)
        compare(fixture.syncFolderSnapshot(path), before)

        // The reload reads the current version, which then saves.
        const current = loaded(packing)
        compare(current.updated_time, Date.parse("2026-11-04T10:00:00.000Z"))
        lib.saveNote(travel, current, {body: "Draft"})
        compare(saves.count, 1)
    }

    function test_refusesNotesFaristolMustNotWrite() {
        const path = libraryFolder()
        const before = fixture.syncFolderSnapshot(path)
        load(path)
        const locked = {id: lockedNote, parent_id: travel, updated_time: Date.parse("2026-11-01T08:00:00.000Z"), title: "x", body: "y"}
        lib.saveNote(travel, locked, {body: "z"})
        verify(failures.signalArguments[0][0].indexOf("encrypted") >= 0, failures.signalArguments[0][0])
        lib.saveNote(travel, loaded(htmlNote), {body: "<p>z</p>"})
        lib.saveNote(travel, loaded(trashedNote), {body: "z"})
        lib.saveNote(archive, loaded(packing), {body: "Wrong notebook"})
        lib.saveNote(travel, loaded(packing), {title: "Two\nlines"})
        lib.saveNote(travel, Object.assign(loaded(packing), {id: "../" + packing}), {body: "z"})
        lib.saveNote(trashedBook, {}, {title: "New", body: "In the trash"})
        lib.saveNote(lockedBook, {}, {title: "New", body: "In an encrypted notebook"})
        compare(failures.count, 8)
        compare(saves.count, 0)
        compare(fixture.syncFolderSnapshot(path), before)

        // The target is checked again before every save (JOPL-0100).
        fixture.writeSyncFile(path, "info.json", JSON.stringify({version: 4, e2ee: {value: false, updatedTime: 0}}))
        const changed = fixture.syncFolderSnapshot(path)
        failures.clear()
        lib.saveNote(travel, loaded(packing), {body: "z"})
        compare(failures.count, 1)
        verify(failures.signalArguments[0][0].indexOf("newer Joplin sync format") >= 0, failures.signalArguments[0][0])
        compare(saves.count, 0)
        compare(fixture.syncFolderSnapshot(path), changed)
    }

    function test_createsANewNote() {
        const path = richFolder()
        load(path)
        const body = "First line\n\n[file](:/" + resource + ")"
        lib.saveNote(travel, {}, {title: "Fresh", body: body})
        compare(failures.count, 0, failures.count ? failures.signalArguments[0][0] : "")
        compare(saves.count, 1)
        const created = saves.signalArguments[0][0]
        verify(/^[0-9a-f]{32}$/.test(created.id), created.id)
        compare(created.parent_id, travel)
        compare(created.body, body)
        verify(created.editable)

        const text = fixture.readSyncFile(path, created.id + ".md")
        verify(text.startsWith("Fresh\n\n" + body + "\n\nid: " + created.id + "\n"))
        verify(text.endsWith("type_: 1"), "The file ends with the last value and no newline")
        compare(properties(text).map(line => line.split(":")[0]), [
            "id", "parent_id", "created_time", "updated_time", "is_conflict", "latitude", "longitude", "altitude", "author",
            "source_url", "is_todo", "todo_due", "todo_completed", "source", "source_application", "application_data",
            "order", "user_created_time", "user_updated_time", "encryption_cipher_text", "encryption_applied",
            "markup_language", "is_shared", "share_id", "conflict_original_id", "master_key_id", "user_data",
            "deleted_time", "is_locked", "extracted_resource_ids", "type_"
        ])
        compare(property(text, "parent_id"), travel)
        verify(/^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d\.\d{3}Z$/.test(property(text, "updated_time")))
        compare(property(text, "user_updated_time"), property(text, "updated_time"))
        compare(tempEntries(path), [])

        // A note with an empty body has no body section, as Joplin writes it.
        lib.saveNote(travel, {}, {title: "Title only", body: ""})
        compare(saves.count, 2)
        const titleOnly = saves.signalArguments[1][0]
        verify(titleOnly.id !== created.id)
        verify(fixture.readSyncFile(path, titleOnly.id + ".md").startsWith("Title only\n\nid: " + titleOnly.id + "\n"))

        const library = reload(path)
        compare(failures.count, 0)
        compare(library.notes.filter(row => row.id === created.id || row.id === titleOnly.id).length, 2)
        compare(loaded(created.id).body, body)
    }

    // GitHub issue #11: a child notebook made in Faristol, and a note made in it in the same
    // session, must be item files that Joplin Desktop reads. The key lists and the file ending are
    // the ones in docs/research/joplin-filesystem-sync.md.
    function test_createsANewChildNotebookAndANoteInIt() {
        const path = richFolder()
        load(path)
        const timeFormat = /^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d\.\d{3}Z$/
        const times = ["created_time", "updated_time", "user_created_time", "user_updated_time"]
        const rootItems = snapshot => Object.keys(snapshot).filter(name => /^[^/]+\.md$/.test(name))
        const itemsBefore = rootItems(fixture.syncFolderSnapshot(path))
        const before = Date.now()

        // The New notebook dialog calls createChildNotebook (src/Main.qml, notebookCreate).
        const request = lib.createChildNotebook(travel, "Fresh child", "")
        tryCompare(notebookCreates, "count", 1)
        compare(notebookCreates.signalArguments[0][0], request)
        compare(notebookCreates.signalArguments[0][1], "", "The create has no refusal reason")
        compare(notebookCreates.signalArguments[0][2], false, "The write is confirmed")

        const added = rootItems(fixture.syncFolderSnapshot(path)).filter(name => !itemsBefore.includes(name))
        compare(added.length, 1, JSON.stringify(added))
        const bookId = added[0].slice(0, -3)
        verify(/^[0-9a-f]{32}$/.test(bookId), bookId)
        let book
        tryVerify(() => !!(book = lib.notebooks.get(bookId)), 5000, "The new notebook is in the library")
        compare(book.title, "Fresh child")
        compare(book.parent_id, travel)

        const bookText = fixture.readSyncFile(path, bookId + ".md")
        verify(bookText.startsWith("Fresh child\n\nid: " + bookId + "\n"), bookText)
        verify(bookText.endsWith("type_: 2"), "The notebook file ends with the last value and no newline")
        compare(properties(bookText).map(line => line.split(":")[0]), [
            "id", "created_time", "updated_time", "user_created_time", "user_updated_time", "encryption_cipher_text",
            "encryption_applied", "parent_id", "is_shared", "share_id", "master_key_id", "icon", "user_data",
            "deleted_time", "type_"
        ])
        compare(property(bookText, "id"), bookId)
        compare(property(bookText, "parent_id"), travel)
        for (const key of times) {
            verify(timeFormat.test(property(bookText, key)), key + ": " + property(bookText, key))
            verify(Date.parse(property(bookText, key)) >= before, key + " is the time of the create")
        }
        // The kernel stamps files with a coarse clock that can trail Date.now() by a few
        // milliseconds, so the bound is the start of the second.
        verify(modified(path, bookId + ".md") >= Math.floor(before / 1000) * 1000, "The file mtime is not older than the create")
        compare(tempEntries(path), [], "No temporary file stays in temp/")

        // A note in the notebook that this session made.
        const body = "Inside the new notebook."
        lib.saveNote(bookId, {}, {title: "Child note", body: body})
        compare(failures.count, 0, failures.count ? failures.signalArguments[0][0] : "")
        compare(saves.count, 1)
        const created = saves.signalArguments[0][0]
        verify(/^[0-9a-f]{32}$/.test(created.id), created.id)
        compare(created.parent_id, bookId)

        const noteText = fixture.readSyncFile(path, created.id + ".md")
        verify(noteText.startsWith("Child note\n\n" + body + "\n\nid: " + created.id + "\n"), noteText)
        verify(noteText.endsWith("type_: 1"), "The note file ends with the last value and no newline")
        compare(properties(noteText).map(line => line.split(":")[0]), [
            "id", "parent_id", "created_time", "updated_time", "is_conflict", "latitude", "longitude", "altitude", "author",
            "source_url", "is_todo", "todo_due", "todo_completed", "source", "source_application", "application_data",
            "order", "user_created_time", "user_updated_time", "encryption_cipher_text", "encryption_applied",
            "markup_language", "is_shared", "share_id", "conflict_original_id", "master_key_id", "user_data",
            "deleted_time", "is_locked", "extracted_resource_ids", "type_"
        ])
        compare(property(noteText, "parent_id"), bookId)
        for (const key of times)
            verify(timeFormat.test(property(noteText, key)), key + ": " + property(noteText, key))
        compare(tempEntries(path), [], "No temporary file stays in temp/")

        const library = reload(path)
        compare(failures.count, 0, failures.count ? failures.signalArguments[0][0] : "")
        const listedBook = library.folders.find(row => row.id === bookId)
        verify(listedBook, "The new notebook is listed after a reload")
        compare(listedBook.parent_id, travel)
        const listedNote = library.notes.find(row => row.id === created.id)
        verify(listedNote, "The new note is listed after a reload")
        compare(listedNote.parent_id, bookId)
        compare(loaded(created.id).body, body)
    }

    function test_failedWriteKeepsTheFile() {
        const path = richFolder()
        const name = packing + ".md"
        fixture.makeSyncDirectory(path, "temp")
        load(path)
        const original = loaded(packing)
        const before = fixture.readSyncFile(path, name)
        const items = Object.keys(fixture.syncFolderSnapshot(path)).filter(entry => entry.endsWith(".md"))
        fixture.setSyncFolderWritable(path, false)
        try {
            lib.saveNote(travel, original, {body: "Draft"})
            lib.saveNote(travel, {}, {title: "New", body: "Draft"})
        } finally {
            fixture.setSyncFolderWritable(path, true)
        }
        compare(saves.count, 0)
        compare(failures.count, 2)
        verify(failures.signalArguments[0][0].indexOf("Your draft stays available") >= 0, failures.signalArguments[0][0])
        compare(fixture.readSyncFile(path, name), before)
        compare(tempEntries(path), [], "Faristol removes its temporary files")
        compare(Object.keys(fixture.syncFolderSnapshot(path)).filter(entry => entry.endsWith(".md")), items)

        // Retrying the unconfirmed new note writes one note, not two.
        lib.saveNote(travel, {}, {title: "New", body: "Draft"})
        compare(saves.count, 1)
        lib.saveNote(travel, original, {body: "Draft"})
        compare(saves.count, 2)
        compare(Object.keys(fixture.syncFolderSnapshot(path)).filter(entry => entry.endsWith(".md")).length, items.length + 1)
    }

    function test_anotherLibraryReplacesAPendingRead() {
        const path = libraryFolder()
        compare(lib.openSyncFolder(path), "")
        lib.openFixture([{id: "f", title: "Sample"}], [])
        compare(lib.sourceKind, LibrarySource.Fixture)
        compare(ready.count, 1)
        wait(50)
        compare(ready.count, 1, "The dropped folder read never replaces the sample library")
        compare(lib.sourceKind, LibrarySource.Fixture)
    }

    // JOPL-0225: the sample library finds a note by its ID at once, so 20,000 notes open in a
    // few seconds. A new note goes first and the lookups still find every note.
    function test_largeSampleLibraryOpensQuickly() {
        const count = 20000
        const noteId = index => "f" + index.toString(16).padStart(31, "0")
        const rows = []
        for (let index = 0; index < count; ++index)
            rows.push({id: noteId(index), parent_id: "f", title: "Note " + index, body: "Body " + index, updated_time: index + 1})
        const started = Date.now()
        lib.openFixture([{id: "f", title: "Sample"}], rows)
        const elapsed = Date.now() - started
        compare(ready.count, 1)
        // The load finishes once the search index holds the bodies (JOPL-0209).
        compare(Object.keys(searchBatches()).length, count)
        verify(elapsed < 5000, "The sample library took " + elapsed + " ms to open 20,000 notes")

        lib.saveNote("f", {}, {title: "New", body: "First"})
        compare(saves.count, 1)
        const created = saves.signalArguments[0][0].id
        for (const [requestId, id] of [[1, created], [2, noteId(0)], [3, noteId(count - 1)]])
            lib.loadNote(id, requestId)
        tryCompare(opened, "count", 3)
        compare([0, 1, 2].map(call => opened.signalArguments[call][1].body), ["First", "Body 0", "Body " + (count - 1)])
        const original = opened.signalArguments[2][1]
        lib.saveNote("f", original, {body: "Edited"})
        compare(saves.count, 2)
        lib.loadNote(noteId(count - 1), 4)
        tryCompare(opened, "count", 4)
        compare(opened.signalArguments[3][1].body, "Edited")
    }

    // JOPL-0141: a large folder is read off the GUI thread. The folder is made when the test
    // runs, in the harness's temporary directory.
    readonly property int largeCount: 4000
    readonly property int largeBooks: 10

    // An item ID: `kind` and `index` in 32 hexadecimal digits.
    function largeId(kind, index) {
        const digits = index.toString(16)
        return kind + "0".repeat(31 - digits.length) + digits
    }

    // Note `index` is newer than note `index - 1`, so the library lists the notes from the last
    // to the first.
    function largeFolder() {
        const files = {}
        for (let book = 0; book < largeBooks; ++book)
            files[largeId("a", book) + ".md"] = notebook(largeId("a", book), "Shelf " + (100 + book), {})
        for (let index = 0; index < largeCount; ++index) {
            const id = largeId("e", index)
            const updated = new Date(Date.UTC(2026, 0, 1) + index * 1000).toISOString()
            files[id + ".md"] = note(id, largeId("a", index % largeBooks), "Note " + index, "Body " + index + " lighthouse", updated, {})
        }
        return makeFolder(files)
    }

    // The times at which the GUI thread ran a timer.
    property var ticks: []
    Timer { id: ticker; interval: 5; repeat: true; onTriggered: test.ticks.push(Date.now()) }

    // JOPL-0141: the read of a large folder runs off the GUI thread. While every worker thread is
    // held, the scan cannot start, so the GUI thread must keep running timer ticks and no row may
    // arrive. A read on the GUI thread would block openSyncFolder until every row was found.
    function test_largeFolderKeepsTheWindowResponsive() {
        const path = largeFolder()
        // Do not copy the rows of libraryReady into a SignalSpy on the GUI thread.
        recordReadySignal = false
        fixture.holdWorkers()
        windowTicks = []
        fixture.startGuiTimer()
        compare(lib.openSyncFolder(path), "")
        const base = windowTicks.length
        const held = 10
        tryVerify(() => windowTicks.length >= base + held, 10000, "The GUI thread runs timer ticks while the read waits for a worker")
        // The folder sends its first rows before libraryListed (JOPL-0211), so check the models too.
        compare(listed.count, 0, "The library is not listed while the workers are held")
        compare(lib.notebooks.count, 0, "No notebook rows arrive while the workers are held")
        compare(lib.notes.count, 0, "No note rows arrive while the workers are held")
        fixture.releaseWorkers()
        tryCompare(listed, "count", 1, 120000)
        fixture.stopGuiTimer()
        compare(lib.sourceKind, LibrarySource.Folder)
        compare(lib.notebooks.rows().length, largeBooks)
        compare(lib.notes.rows().length, largeCount)
    }

    function test_largeFolderMatchesItsFiles() {
        const library = load(largeFolder())
        compare(ids(library.folders), Array.from({length: largeBooks}, (_, book) => largeId("a", book)))
        compare(library.notes.length, largeCount)
        const expected = []
        for (let index = largeCount - 1; index >= 0; --index)
            expected.push(largeId("e", index))
        compare(ids(library.notes), expected)
        const last = library.notes[0]
        compare(last.title, "Note " + (largeCount - 1))
        compare(last.parent_id, largeId("a", (largeCount - 1) % largeBooks))
        compare(last.updated_time, Date.UTC(2026, 0, 1) + (largeCount - 1) * 1000)
        verify(!("body" in last))
        compare(failures.count, 0)
        const batch = searchBatches()
        compare(Object.keys(batch).length, largeCount)
        compare(batch[largeId("e", 7)].body, "Body 7 lighthouse")
    }

    // libraryListed can arrive before the atomic cache write commits. Wait for this folder's file.
    function waitForMetadataCache(path, previousStamp) {
        const cache = fixture.metadataCachePath(path)
        try {
            tryVerify(() => fixture.pathExists(cache)
                            && (previousStamp === undefined || fixture.fileModified(cache) !== previousStamp),
                      5000, "The read writes the metadata cache at " + cache)
        } catch (error) {
            console.warn("Metadata cache for " + path + ": expected " + cache
                         + ", exists=" + fixture.pathExists(cache)
                         + ", modified:size:changed=" + fixture.fileModified(cache)
                         + ", previous stamp=" + (previousStamp ?? "none")
                         + ", cache files=" + JSON.stringify(fixture.metadataCaches()))
            throw error
        }
        return cache
    }

    // Closes the open folder, as quitting Faristol does, by opening an empty one.
    function closeFolder() {
        // The open folder's body read ends first, so each read reports its end once.
        tryCompare(searchDone, "count", 1, 20000)
        compare(lib.openSyncFolder(makeFolder({})), "")
        tryCompare(listed, "count", 2)
        tryCompare(searchDone, "count", 2, 20000)
        init()
    }

    // JOPL-0211: a warm start shows the cached library at once, and the background check then
    // applies the files that changed, arrived or went while Faristol was closed.
    function test_warmStartAppliesChangesMadeWhileClosed() {
        const path = libraryFolder()
        const cold = load(path)
        compare(ids(cold.notes), [packing, route, htmlNote, lockedNote])
        waitForMetadataCache(path)
        closeFolder()

        const added = "7123456789abcdef0123456789abcdef"
        fixture.writeSyncFile(path, packing + ".md", note(packing, travel, "Packing list, final", "Passport", "2026-11-06T10:00:00.000Z", {}))
        fixture.setSyncFileTime(path, packing + ".md", Date.UTC(2026, 10, 6, 10))
        fixture.writeSyncFile(path, added + ".md", note(added, archive, "Ferry", "Harbour times", "2026-11-07T10:00:00.000Z", {}))
        fixture.removeSyncFile(path, route + ".md")

        compare(lib.openSyncFolder(path), "")
        tryCompare(ready, "count", 1)
        // The first rows are the cached ones, before any file is checked.
        const cachedNotes = ready.signalArguments[0][1]
        compare(ids(cachedNotes).sort(), [packing, route, htmlNote, lockedNote].sort())
        compare(cachedNotes.find(row => row.id === packing).title, "Packing list")
        verify(!lib.loading, "The cached library shows without the loading status")
        compare(lib.notes.count, 4)

        tryCompare(listed, "count", 1, 20000)
        compare(ids(lib.notes.rows()).sort(), [added, packing, htmlNote, lockedNote].sort())
        compare(lib.notes.get(packing).title, "Packing list, final")
        compare(lib.notes.get(added).parent_id, archive)
        compare(lib.notes.get(route), undefined)
        compare(failures.count, 0)
        // The search index gets the changed and new notes, and loses the removed one.
        const batch = searchBatches()
        compare(batch[packing].body, "Passport")
        compare(batch[added].body, "Harbour times")
        compare(batch[route], undefined)
        compare(loaded(packing).body, "Passport")
    }

    // JOPL-0211: an unchanged folder opens from the cache with the same rows as a full read, and
    // Faristol never writes to the sync folder for the cache.
    function test_warmStartMatchesAFullRead() {
        const path = libraryFolder()
        const cold = load(path)
        const coldFailures = failures.count
        waitForMetadataCache(path)
        closeFolder()
        failures.clear()
        const before = fixture.syncFolderSnapshot(path)

        compare(lib.openSyncFolder(path), "")
        tryCompare(ready, "count", 1)
        compare(ids(ready.signalArguments[0][0]), ids(cold.folders))
        compare(ids(ready.signalArguments[0][1]), ids(cold.notes))
        tryCompare(listed, "count", 1, 20000)
        compare(lib.notes.count, cold.notes.length)
        compare(lib.notebooks.count, cold.folders.length)
        compare(lib.notebooks.get(lockedBook).title, "Encrypted notebook")
        verify(!JSON.stringify(lib.notebooks.rows()).includes(secret), "Encrypted data stays out of the rows")
        // The cache keeps the skipped files too, so the warning stays the same.
        compare(failures.count, coldFailures)
        compare(fixture.syncFolderSnapshot(path), before)
    }

    function test_damagedCacheFallsBackToAFullRead_data() {
        return [{tag: "truncated"}, {tag: "flipped"}, {tag: "format"}, {tag: "garbage"}]
    }

    // JOPL-0211: a damaged or older cache reads the whole folder, with no message, and is
    // written again.
    function test_damagedCacheFallsBackToAFullRead(data) {
        const path = libraryFolder()
        const cold = load(path)
        const coldFailures = failures.count
        const cache = waitForMetadataCache(path)
        closeFolder()
        verify(fixture.damageCache(cache, data.tag))
        const damaged = fixture.fileModified(cache)
        fixture.writeSyncFile(path, route + ".md", note(route, archive, "Route, revised", "Inland road", "2026-11-08T10:00:00.000Z", {}))
        fixture.setSyncFileTime(path, route + ".md", Date.UTC(2026, 10, 8, 10))
        failures.clear()

        const library = reload(path)
        compare(ids(library.notes), [route, packing, htmlNote, lockedNote])
        compare(library.notes[0].title, "Route, revised")
        compare(ids(library.folders), ids(cold.folders))
        // No message tells of the cache; only the skipped files are reported, as on every read.
        compare(failures.count, coldFailures)
        for (const args of failures.signalArguments)
            verify(args[0].startsWith("Faristol skipped"), args[0])

        // The read wrote a sound cache again: the next start shows every row at once.
        waitForMetadataCache(path, damaged)
        closeFolder()
        compare(lib.openSyncFolder(path), "")
        tryCompare(ready, "count", 1)
        compare(ids(ready.signalArguments[0][1]), [route, packing, htmlNote, lockedNote])
        compare(ready.signalArguments[0][1][0].title, "Route, revised")
        tryCompare(listed, "count", 1, 20000)
    }

    // JOPL-0218: the check for links reads every note file on a worker thread. A resource that
    // a note links, or that an unreadable note may link, stays; one that no note links goes.
    function test_resourceDeleteChecksNoteFilesOffTheGuiThread_data() {
        return [
            {tag: "no note links it", link: "", unreadable: false, deleted: true},
            {tag: "a note links it", link: "![photo](:/" + resource + ")", unreadable: false, deleted: false},
            {tag: "a note cannot be read", link: "", unreadable: true, deleted: false}
        ]
    }

    function test_resourceDeleteChecksNoteFilesOffTheGuiThread(data) {
        const files = {}
        for (let index = 0; index < largeCount; ++index) {
            const id = largeId("e", index)
            const body = index === largeCount - 1 && data.link ? data.link : "Body " + index
            files[id + ".md"] = note(id, travel, "Note " + index, body, "2026-11-01T10:00:00.000Z", {})
        }
        files[travel + ".md"] = notebook(travel, "Travel", {})
        files[resource + ".md"] = item("photo.jpg", "", {id: resource, mime: "image/jpeg", type_: 4})
        const path = makeFolder(files)
        fixture.makeSyncDirectory(path, ".resource")
        fixture.writeSyncFile(path, ".resource/" + resource, "blob")
        load(path)
        if (data.unreadable)
            fixture.writeSyncFile(path, largeId("e", 3) + ".md", "Not a Joplin item")
        ticks = []
        const started = Date.now()
        lib.deletePendingResource(resource, "")
        compare(deletions.count, 0, "No answer before control returns to the event loop")
        ticker.start()
        tryCompare(deletions, "count", 1, 60000)
        ticker.stop()
        const answered = Date.now()
        compare(deletions.signalArguments[0][0], resource)
        compare(deletions.signalArguments[0][1], data.deleted)
        compare(fixture.pathExists(path + "/" + resource + ".md"), !data.deleted)
        compare(fixture.pathExists(path + "/.resource/" + resource), !data.deleted)
        // The GUI thread kept running timers while the worker read the note files.
        const times = [started].concat(ticks.filter(time => time < answered), [answered])
        let longest = 0
        for (let i = 1; i < times.length; ++i)
            longest = Math.max(longest, times[i] - times[i - 1])
        verify(longest < 250, "The GUI thread was blocked for " + longest + " ms of " + (answered - started) + " ms")
    }

    // JOPL-0218: closing the folder drops a resource delete that has not removed a file. The
    // library relays no answer for a closed folder, and the files stay, so Main retries the
    // pending delete on the next load of the folder.
    function test_closeDropsAResourceDelete() {
        const path = libraryFolder()
        fixture.writeSyncFile(path, ".resource/" + resource, "blob")
        load(path)
        lib.deletePendingResource(resource, "")
        compare(lib.openSyncFolder(makeFolder({})), "")
        tryCompare(ready, "count", 2)
        wait(100)
        compare(deletions.count, 0, "The closed folder's delete is dropped")
        verify(fixture.pathExists(path + "/" + resource + ".md"))
        verify(fixture.pathExists(path + "/.resource/" + resource))
    }

    function test_anotherFolderReplacesALargeRead() {
        const large = largeFolder()
        // The time a whole read takes, so the test waits for the dropped read below to finish.
        const started = Date.now()
        load(large)
        searchBatches()
        const duration = Date.now() - started
        init()

        compare(lib.openSyncFolder(large), "")
        const library = load(libraryFolder())
        compare(ids(library.notes), [packing, route, htmlNote, lockedNote])
        wait(2 * duration + 200)
        compare(ready.count, 1, "The dropped read of the large folder never replaces the small one")
        compare(searchDone.count, 1)
        compare(Object.keys(searchBatches()).sort(), [htmlNote, packing, route].sort())
        compare(lib.sourceKind, LibrarySource.Folder)
        opened.clear()
        lib.loadNote(largeId("e", 1), 1)
        tryCompare(openFailures, "count", 1)
        compare(opened.count, 0, "A note of the dropped folder does not open")

        compare(lib.openSyncFolder(large), "")
        lib.openFixture([{id: "f", title: "Sample"}], [])
        wait(2 * duration + 200)
        compare(ready.count, 2, "The dropped read never replaces the sample library")
        compare(lib.sourceKind, LibrarySource.Fixture)
    }

    // JOPL-0155, JOPL-0204, JOPL-0205: a large folder shows a loading status with its item count
    // until the library is ready, and the window stays responsive. Screen readers hear it once.
    property int largestItemCount: 0
    Connections {
        target: test.lib
        function onLoadingChanged() { test.largestItemCount = Math.max(test.largestItemCount, test.lib.itemCount) }
    }

    property var windowTicks: []
    property var statusTexts: []
    property Text windowLoadingStatus
    Connections {
        target: test.fixture
        function onGuiTick(elapsed) { test.windowTicks.push(elapsed) }
    }
    // Record every status text. Progress that arrives in one event batch would be missed by a tick.
    Connections {
        target: test.windowLoadingStatus
        function onTextChanged() {
            const status = test.windowLoadingStatus
            const texts = test.statusTexts
            if (status.visible && status.text !== texts[texts.length - 1])
                texts.push(status.text)
        }
    }

    function test_largeFolderShowsLoadingStatus() {
        const path = largeFolder()
        largestItemCount = 0
        fixture.recordAnnouncements(true)
        fixture.clearSettings()
        // This test reads the window and the models. Avoid copying all the rows in libraryReady
        // into a SignalSpy while measuring the GUI thread.
        recordReadySignal = false
        fixture.setSetting("Connection/syncFolder", path)
        win = faristol.createObject(test)
        verify(win)
        const status = control("libraryLoading")
        verify(status.visible, "The status shows while the folder loads")
        verify(lib.loading)
        verify(status.text.startsWith("Loading the sync folder…"), status.text)
        compare(status.Accessible.name, "Loading the sync folder…")
        // The window stays responsive and counts the items while the worker reads them (JOPL-0204).
        windowTicks = [0]
        statusTexts = []
        windowLoadingStatus = status
        fixture.startGuiTimer()
        // The shelf fills while the worker reads (JOPL-0211); the status stays until the last row.
        tryVerify(() => !lib.loading && win.books.count > 0, 120000)
        const total = fixture.stopGuiTimer()
        windowTicks.push(total)
        let longest = 0
        for (let i = 1; i < windowTicks.length; ++i)
            longest = Math.max(longest, windowTicks[i] - windowTicks[i - 1])
        verify(longest < total / 2, "The window was blocked for " + longest + " ms of " + total + " ms")
        const itemTotal = Number(largeCount + largeBooks).toLocaleString(Qt.locale(), "f", 0)
        const counted = statusTexts.filter(text => text.endsWith(" of " + itemTotal + " items"))
        verify(counted.length > 1, "The status counts the items as they are read: " + statusTexts.join(" | "))
        verify(!lib.loading)
        verify(!status.visible, "The status clears when the library is ready")
        // A search finds every body once the load finishes. The bodies arrive after the library,
        // from a worker (JOPL-0208), and go to the search index on its own thread (JOPL-0209).
        tryCompare(win, "searchState", "complete", 20000)
        const field = findChild(win.contentItem, "searchField")
        // Bodies "Body 99 lighthouse", "Body 199 lighthouse" and so on hold the phrase.
        const phrase = "99 lighthouse"
        field.text = phrase
        tryCompare(win, "query", phrase)
        compare(win.searchResults.notes.length, largeCount / 100)
        field.text = ""
        // The window lists every note, and the newest one opens.
        compare(win.notes.count, largeCount)
        const newest = win.notes.rows().find(row => row.id === largeId("e", largeCount - 1))
        verify(newest, "The window lists the newest note")
        win.openNoteInNotebook(newest)
        tryVerify(() => win.current?.id === newest.id && !win.pending, 20000, "The newest note opens")
        compare(lib.loadedItems, 0)
        compare(lib.itemCount, 0)
        compare(largestItemCount, largeCount + largeBooks, "The read reports the number of item files")
        // Announcements wait their turn in the shared queue (JOPL-0200).
        wait(AnnouncementQueue.gap + 50)
        const spoken = fixture.announcements().filter(entry => entry.message.startsWith("Loading the sync folder"))
        compare(spoken.map(entry => entry.message + (entry.assertive ? " (assertive)" : "")), ["Loading the sync folder…"])
        fixture.clearSettings()
    }

    function test_replacedFolderReadClearsLoadingStatus() {
        const path = largeFolder()
        // Recording starts before the window opens, as the screen reader is there before Faristol.
        fixture.recordAnnouncements(true)
        openFolderWindow(libraryFolder())
        const spoken = () => fixture.announcements().filter(entry => entry.message.startsWith("Loading the sync folder")).length
        wait(AnnouncementQueue.gap + 50)
        const before = spoken()
        compare(lib.openSyncFolder(path), "")
        const status = control("libraryLoading")
        verify(status.visible)
        tryVerify(() => spoken() === before + 1, 5000, "The status is announced")
        verify(lib.loading, "The read is still running")
        // Another library cancels the read and clears the status at once.
        lib.openFixture([{id: "f", title: "Sample"}], [])
        verify(!lib.loading)
        verify(!status.visible)
        wait(AnnouncementQueue.gap + 50)
        compare(spoken(), before + 1, "Clearing the status says nothing more")
        fixture.clearSettings()
    }

    function test_mainShowsTheFolderLibrary() {
        const path = libraryFolder()
        fixture.clearSettings()
        fixture.setSetting("Connection/syncFolder", path)
        win = faristol.createObject(test)
        verify(win)
        compare(win.librarySource, LibrarySource.Folder)
        // The folder is read after Main finishes opening it.
        tryVerify(() => win.books.count > 0)
        compare(win.librarySource, LibrarySource.Folder)
        compare(win.problem, "")
        compare(win.books.rows().map(book => book.id), [archive, lockedBook, travel])
        compare(win.notes.rows().map(row => row.id), [packing, route, htmlNote, lockedNote])
        fixture.clearSettings()
    }

    // JOPL-0135: the folder library follows the stored sort orders, using the item files' times.
    function test_folderLibraryFollowsTheSortOrder() {
        const first = "d123456789abcdef0123456789abcdef"
        const second = "e123456789abcdef0123456789abcdef"
        const third = "f123456789abcdef0123456789abcdef"
        const files = {}
        files[travel + ".md"] = notebook(travel, "Travel", {created_time: "2026-11-03T09:00:00.000Z", updated_time: "2026-11-01T09:00:00.000Z"})
        files[archive + ".md"] = notebook(archive, "Archive", {created_time: "2026-11-01T09:00:00.000Z", updated_time: "2026-11-02T09:00:00.000Z"})
        files[first + ".md"] = note(first, travel, "Bravo", "x", "2026-11-01T10:00:00.000Z", {created_time: "2026-11-02T09:00:00.000Z"})
        files[second + ".md"] = note(second, travel, "alpha", "x", "2026-11-03T10:00:00.000Z", {created_time: "2026-11-01T09:00:00.000Z"})
        files[third + ".md"] = note(third, travel, "Charlie", "x", "2026-11-02T10:00:00.000Z", {created_time: "2026-11-03T09:00:00.000Z"})
        const path = makeFolder(files)
        const expected = {
            "title-asc": {books: [archive, travel], notes: [second, first, third]},
            "title-desc": {books: [travel, archive], notes: [third, first, second]},
            "updated-desc": {books: [archive, travel], notes: [second, third, first]},
            "updated-asc": {books: [travel, archive], notes: [first, third, second]},
            "created-desc": {books: [travel, archive], notes: [third, first, second]},
            "created-asc": {books: [archive, travel], notes: [second, first, third]}
        }
        for (const order of Object.keys(expected)) {
            openFolderWindow(path)
            win.setSortPreference("notebookOrder", order)
            win.setSortPreference("noteOrder", order)
            compare(win.subbooks(null).map(book => book.id), expected[order].books, order + " notebooks")
            compare(win.children(win.byId.get(travel)).map(row => row.id), expected[order].notes, order + " notes")
            // A new window reads the stored orders before the folder loads.
            win.destroy()
            win = null
            fixture.setSetting("Connection/syncFolder", path)
            win = faristol.createObject(test)
            tryVerify(() => win.books.count > 0)
            compare(win.books.rows().map(book => book.id), expected[order].books, order + " stored notebooks")
            compare(win.notes.rows().map(row => row.id), expected[order].notes, order + " stored notes")
            win.destroy()
            win = null
        }
        fixture.clearSettings()
    }

    // JOPL-0140: search matches the note bodies that the folder source indexes.
    function test_searchFindsFolderNoteBodies() {
        const path = libraryFolder()
        fixture.clearSettings()
        fixture.setSetting("Connection/syncFolder", path)
        win = faristol.createObject(test)
        verify(win)
        // The search index holds the bodies once the folder's load finishes (JOPL-0209).
        tryVerify(() => win.books.count > 0)
        tryCompare(win, "searchState", "complete")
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
        tryCompare(win, "query", "ferry")
        compare(win.searchResults.notes.map(result => result.id), [htmlNote])
        // Title search is unchanged.
        field.text = "route"
        tryCompare(win, "query", "route")
        compare(win.searchResults.notes.map(result => result.id), [route])
        compare(win.searchResults.notes[0].titleMatch, true)
        fixture.clearSettings()
    }

    function test_searchLoadingAnnouncements_data() {
        return [
            {tag: "preview-and-contents", indexReady: true, term: "route", previewId: route,
             loadMessage: "Loading note contents…", spoken: "Loading note preview… Loading note contents…"},
            {tag: "titles-only", indexReady: false, term: "coastal", previewId: "",
             loadMessage: "Searching note titles only until the search index is ready.",
             spoken: "Searching note titles only until the search index is ready."}
        ]
    }

    // Orca can drop the second of two separate announcements. When the statuses appear together
    // Faristol speaks them as one. An unavailable index has its own status.
    function test_searchLoadingAnnouncements(data) {
        const path = libraryFolder()
        fixture.clearSettings()
        fixture.setSetting("Connection/syncFolder", path)
        if (!data.indexReady)
            verify(fixture.lockSearchIndex(true))
        workerHold.enabled = true
        win = faristol.createObject(test)
        verify(win)
        tryCompare(listed, "count", 1)
        workerHold.enabled = false
        // SQLite opens on its own thread. The held workers pause the body and preview reads.
        if (data.indexReady)
            tryCompare(lib.searchIndex, "ready", true)
        win.requestActivate()
        tryCompare(win, "active", true)

        keyClick(Qt.Key_K, Qt.ControlModifier)
        const field = control("searchField")
        tryCompare(field, "activeFocus", true)
        fixture.recordAnnouncements(true)
        field.text = data.term
        tryCompare(win, "query", data.term)
        compare(win.searchTitlesOnly, !data.indexReady)
        compare(win.selectedSearchResult?.id ?? "", data.previewId)
        const status = control("searchLoadMessage")
        verify(status.visible)
        compare(status.Accessible.name, data.loadMessage)
        compare(control("searchPreviewLoading").visible, !!data.previewId)
        tryVerify(() => fixture.announcements().length > 0 && AnnouncementQueue.waiting.length === 0,
                  5000, "The loading announcement is delivered and the queue is empty")
        compare(fixture.announcements().map(entry => entry.message + (entry.assertive ? " (assertive)" : "")),
                [data.spoken])
        compare(win.searchState, "loading")
        compare(bodies.count, 0)
        compare(searchDone.count, 0)
        compare(previews.count, 0)

        fixture.releaseWorkers()
        tryCompare(win, "searchState", "complete")
        if (data.previewId) {
            tryVerify(() => !control("searchPreviewLoading").visible, 5000, "The preview loads")
            verify(!status.visible)
        } else {
            verify(status.visible, "The unavailable index still limits results to titles")
        }
        fixture.clearSettings()
    }

    // The ids of the notes that the search index finds for `term`, in order (JOPL-0209).
    function searchIds(term) {
        const results = searchResults.createObject(test, {target: lib.searchIndex, signalName: "resultsReady"})
        const generation = lib.searchIndex.search(term, 50)
        tryVerify(() => {
            for (let index = 0; index < results.count; ++index) {
                if (results.signalArguments[index][0] === generation)
                    return true
            }
            return false
        }, 5000, "Results for " + term)
        const args = results.signalArguments.find(args => args[0] === generation)
        results.destroy()
        verify(!args[5], "The index answers, not the title-only search")
        return args[2].map(result => result.id)
    }

    // The search index survives a restart and reads only the notes whose files changed. Saves
    // and new notes go into the index without a body read (JOPL-0209).
    function test_searchIndexReadsOnlyChangedNotes() {
        const path = libraryFolder()
        load(path)
        compare(Object.keys(searchBatches()).sort(), [packing, route, htmlNote].sort())
        compare(searchIds("charger"), [packing])

        // The same files after a restart: no body is read again.
        lib.close()
        init()
        load(path)
        tryVerify(() => lib.searchIndex.ready)
        compare(Object.keys(searchBatches()), [])
        compare(searchIds("charger"), [packing])
        compare(searchIds("coastal"), [route])

        // One changed note is read again, and a removed note leaves the index.
        lib.close()
        init()
        const name = route + ".md"
        const time = Number(fixture.syncFolderSnapshot(path)[name].split(":")[0])
        fixture.writeSyncFile(path, name, note(route, archive, "Route", "Mountain pass", "2026-11-02T11:00:00.000Z", {}))
        fixture.setSyncFileTime(path, name, time + 2000)
        fixture.removeSyncFile(path, packing + ".md")
        load(path)
        compare(Object.keys(searchBatches()), [route])
        compare(searchIds("coastal"), [])
        compare(searchIds("mountain"), [route])
        compare(searchIds("charger"), [])
        compare(searchIds("ferry"), [htmlNote])

        // A save and a new note update the index at once, with no body read.
        lib.saveNote(archive, loaded(route), {body: "Harbour crossing"})
        compare(failures.count, 0, failures.count ? failures.signalArguments[0][0] : "")
        lib.saveNote(travel, {}, {title: "Fresh", body: "Lighthouse visit"})
        compare(failures.count, 0, failures.count ? failures.signalArguments[0][0] : "")
        compare(saves.count, 2)
        const created = saves.signalArguments[1][0].id
        tryVerify(() => searchIds("harbour").length === 1)
        compare(searchIds("harbour"), [route])
        compare(searchIds("mountain"), [])
        compare(searchIds("lighthouse"), [created])
        compare(bodies.count, 1, "Only the load read bodies")
        compare(searchDone.count, 1)
    }

    // Opens the open note's More actions menu and returns it; a menu item reads as visible only
    // while its menu is open. Open in Joplin is there (the toolbar keeps the note's main actions).
    function openNoteActions() {
        const overflow = findChild(win.contentItem, "toolbarOverflow")
        verify(overflow && overflow.visible, "More actions shows for the open note")
        const menu = findChild(overflow, "toolbarOverflowMenu")
        verify(waitForPolish(win))
        overflow.clicked()
        tryCompare(menu, "opened", true)
        return menu
    }
    function noteActionItem(menu, name) {
        const found = Array.from({length: menu.count}, (_, index) => menu.itemAt(index)).find(entry => entry?.objectName === name)
        verify(found, "Missing menu item: " + name)
        return found
    }
    function closeNoteActions(menu) {
        menu.close()
        tryCompare(menu, "visible", false)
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
        win = faristol.createObject(test)
        verify(win)
        win.requestActivate()
        tryCompare(win, "active", true)
        tryVerify(() => win.books.count > 0)
        compare(win.librarySource, LibrarySource.Folder)
    }

    // Cross-ticket flow: a sync folder library (JOPL-0101) opens a note in the reader with the
    // Joplin handoff and saving (JOPL-0154), and its #tag link searches the folder note bodies
    // (JOPL-0127, JOPL-0140).
    function test_folderNoteEditableAndTagSearch() {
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
        tryCompare(win, "searchState", "complete")

        win.openNoteInNotebook(win.notes.rows().find(row => row.id === tagged))
        tryVerify(() => win.current?.id === tagged && !win.pending)
        compare(win.current.read_only_reason, "")
        verify(win.canSaveNotes)
        verify(win.canEdit)
        compare(win.readOnlyText, "")
        verify(!findVisibleItem(win.contentItem, item => item.objectName === "readOnlyNotice"), "No read-only notice")
        verify(control("editNoteAction").enabled)
        const actions = openNoteActions()
        const handoff = noteActionItem(actions, "noteHandoff")
        verify(handoff.visible, "A folder note offers the Joplin handoff")
        handoff.click()
        tryCompare(actions, "visible", false)
        tryCompare(fixture, "handoff", "joplin://x-callback-url/openNote?id=" + tagged)

        let reader
        tryVerify(() => !!(reader = findVisibleItem(control("readerScroll"), item => item.objectName === "noteBody")
                           ) && reader.links.length === 1)
        compare(reader.links[0].href, "faristol-tag:gear", "The tag inside code is not a link")
        for (let step = 0; step < 40 && win.activeFocusItem?.objectName !== "readerLink"; ++step)
            keyClick(Qt.Key_Tab)
        compare(win.activeFocusItem.objectName, "readerLink")
        compare(win.activeFocusItem.Accessible.name, "Search for tag #gear")
        keyClick(Qt.Key_Return)
        tryCompare(win, "searchActive", true)
        tryCompare(win, "query", "#gear")
        tryCompare(win.searchResults.notes, "length", 2)
        compare(win.searchResults.notes.map(result => result.id).sort(), [tagged, pouch])
        compare(win.searchResults.notebooks.length, 0, "A tag search lists no notebooks")
        fixture.clearSettings()
    }

    function visibleControl(name) {
        let item
        tryVerify(() => !!(item = findVisibleItem(win.contentItem, child => child.objectName === name)), 5000, name)
        verify(waitForPolish(win), name)
        return item
    }

    function saveDraftWithShortcut() {
        verify(control("saveDraft").enabled, win.draftState)
        keyClick(Qt.Key_S, Qt.ControlModifier)
    }

    function newNotebookDialog(parentId) {
        const dialog = Array.from(win.contentData).find(item => item?.objectName === "newNotebookDialog")
        verify(dialog)
        tryCompare(dialog, "opened", true)
        compare(dialog.parentId, parentId)
        return dialog
    }

    function nameNewNotebook(dialog, title) {
        const field = findChild(dialog.contentItem, "newNotebookName")
        verify(field)
        tryCompare(field, "activeFocus", true)
        field.text = title
        return field
    }

    function verifyNewNotebook(path, title, parentId) {
        let book
        tryVerify(() => !!(book = win.books.rows().find(row => row.title === title)))
        compare(book.parent_id, parentId)
        compare(property(fixture.readSyncFile(path, book.id + ".md"), "parent_id"), parentId)
    }

    function openCreationParent(path) {
        openFolderWindow(path)
        tryVerify(() => win.hasBook(travel))
        win.openBook(win.bookById(travel))
        tryVerify(() => win.book?.id === travel && !win.pending)
    }

    function test_creationActionsTargetTheirNotebook() {
        const path = richFolder()
        const other = "eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee"
        fixture.writeSyncFile(path, other + ".md", notebook(other, "Other notebook", {}))
        openCreationParent(path)
        mouseClick(visibleControl("newNotebookAction"))
        const dialog = newNotebookDialog(travel)
        nameNewNotebook(dialog, "Toolbar child")
        keyClick(Qt.Key_Return)
        tryCompare(dialog, "visible", false)
        verifyNewNotebook(path, "Toolbar child", travel)
        // Under Fusion (macOS), a click on the tree menu's item sometimes closes the menu without
        // triggering it after earlier tests in the suite. The tree menu checks run only with the
        // KDE style.
        if (fixture.controlsStyle !== "org.kde.desktop")
            return

        const tree = control("notebookTree")
        const list = control("notebookTreeList")
        tryVerify(() => tree.visibleRows.some(row => row.id === other))
        const index = tree.visibleRows.findIndex(row => row.id === other)
        list.positionViewAtIndex(index, ListView.Contain)
        tryVerify(() => !!list.itemAtIndex(index))
        const entry = findChild(list.itemAtIndex(index), "notebookTreeEntry")
        verify(entry)
        verify(waitForPolish(win))
        mouseClick(entry, entry.width / 2, entry.height / 2, Qt.RightButton)
        const overlay = win.contentItem.Controls.Overlay.overlay
        let newNotebook
        tryVerify(() => !!(newNotebook = findChild(overlay, "treeNewNotebook")))
        const menu = newNotebook.menu
        tryCompare(menu, "opened", true)
        compare(menu.notebookId, other)
        verify(waitForPolish(win))
        mouseClick(newNotebook)
        nameNewNotebook(newNotebookDialog(other), "Mouse child")
        keyClick(Qt.Key_Return)
        tryCompare(dialog, "visible", false)
        verifyNewNotebook(path, "Mouse child", other)
        compare(win.book.id, travel)

        tryCompare(list, "activeFocus", true)
        compare(tree.visibleRows[list.currentIndex].id, other)
        keyClick(Qt.Key_F10, Qt.ShiftModifier)
        tryCompare(menu, "opened", true)
        compare(menu.notebookId, other)
        const newNote = Array.from({length: menu.count}, (_, i) => menu.itemAt(i))
            .find(item => item?.objectName === "treeNewNote")
        verify(newNote)
        keyClick(Qt.Key_Down)
        keyClick(Qt.Key_Down)
        tryCompare(newNote, "highlighted", true)
        keyClick(Qt.Key_Return)
        tryCompare(win, "editing", true)
        compare(win.book.id, other)
        const title = control("draftTitle")
        tryCompare(control("draftBody"), "activeFocus", true)
        title.text = "Keyboard note"
        control("draftBody").text = "Written through the tree."
        saveDraftWithShortcut()
        tryVerify(() => !win.editing && win.current?.title === "Keyboard note", 5000, win.problem)
        compare(property(fixture.readSyncFile(path, win.current.id + ".md"), "parent_id"), other)
    }

    function test_notebookWriteRefusalCanBeRetried() {
        const path = richFolder()
        openCreationParent(path)
        mouseClick(visibleControl("newNotebookAction"))
        const dialog = newNotebookDialog(travel)
        const title = "Retry child"
        const field = nameNewNotebook(dialog, title)
        const before = fixture.syncFolderSnapshot(path)
        const bookCount = win.books.count

        fixture.setSyncFolderWritable(path, false)
        try {
            keyClick(Qt.Key_Return)
            tryVerify(() => !dialog.busy && dialog.problem.length > 0)
            verify(dialog.opened)
            verify(dialog.problem.includes("Faristol could not save the notebook to the sync folder."), dialog.problem)
            compare(field.text, title)
            verify(!field.readOnly)
            compare(win.books.count, bookCount)
            compare(fixture.syncFolderSnapshot(path), before)
        } finally {
            fixture.setSyncFolderWritable(path, true)
        }

        const retry = findChild(dialog.footer, "createNotebookButton")
        verify(retry)
        verify(waitForPolish(win))
        mouseClick(retry)
        tryCompare(dialog, "visible", false)
        verifyNewNotebook(path, title, travel)
        compare(win.books.count, bookCount + 1)
    }

    function topLevelItemFile(path, title) {
        let book
        tryVerify(() => !!(book = win.books.rows().find(row => row.title === title)), 5000, title)
        compare(book.parent_id, "")
        const text = fixture.readSyncFile(path, book.id + ".md")
        verify(text.startsWith(title + "\n\nid: " + book.id + "\n"), text)
        compare(property(text, "type_"), "2")
        compare(property(text, "parent_id"), "")
        return book.id
    }

    // A library made from an empty folder has no notebooks, so its empty state offers the first
    // one. The new notebook is at the top level, and a note can then be made in it.
    function test_newEmptyLibraryCreatesATopLevelNotebook() {
        fixture.clearSettings()
        win = faristol.createObject(test)
        verify(win)
        win.requestActivate()
        tryCompare(win, "active", true)
        const path = fixture.makeEmptyFolder()
        verify(win.createSyncFolder("file://" + path), win.problem)
        compare(win.librarySource, LibrarySource.Folder)
        tryVerify(() => !win.pending)
        compare(win.books.count, 0)

        mouseClick(visibleControl("emptyNewNotebook"))
        const dialog = newNotebookDialog("")
        compare(findChild(dialog.contentItem, "newNotebookParent").text, "Create at the top level")
        nameNewNotebook(dialog, "First notebook")
        keyClick(Qt.Key_Return)
        tryCompare(dialog, "visible", false)
        compare(dialog.problem, "")
        const bookId = topLevelItemFile(path, "First notebook")

        lib.saveNote(bookId, {}, {title: "First note", body: "In the first notebook."})
        compare(failures.count, 0, failures.count ? failures.signalArguments[0][0] : "")
        compare(saves.count, 1)
        const created = saves.signalArguments[0][0]
        compare(created.parent_id, bookId)
        compare(property(fixture.readSyncFile(path, created.id + ".md"), "parent_id"), bookId)
        fixture.clearSettings()
    }

    // The shelf root offers a top-level notebook next to the existing ones; inside an open
    // notebook the same action still makes a child of it.
    function test_shelfRootCreatesATopLevelNotebook() {
        const path = richFolder()
        openFolderWindow(path)
        tryVerify(() => !win.pending)
        verify(!win.book)
        verify(!findVisibleItem(win.contentItem, child => child.objectName === "emptyNewNotebook"),
               "A library with notebooks shows no empty state")
        mouseClick(visibleControl("newNotebookAction"))
        const dialog = newNotebookDialog("")
        nameNewNotebook(dialog, "Root notebook")
        keyClick(Qt.Key_Return)
        tryCompare(dialog, "visible", false)
        topLevelItemFile(path, "Root notebook")
        compare(win.book, null)
        fixture.clearSettings()
    }

    // JOPL-0154: a writable sync folder library edits a note, creates one and offers Reload on a
    // conflict, all through the window. Each save is read back from the item file on disk.
    function test_folderEditCreateAndConflictThroughTheWindow() {
        const path = richFolder()
        const name = packing + ".md"
        openFolderWindow(path)
        verify(win.canSaveNotes)
        win.openNoteInNotebook(win.notes.rows().find(row => row.id === packing))
        tryVerify(() => win.current?.id === packing && !win.pending)
        verify(win.canEdit)

        // Edit and save.
        mouseClick(visibleControl("editNoteAction"))
        const body = control("draftBody")
        tryCompare(body, "activeFocus", true)
        const edited = win.current.body + "\n\nEdited in Faristol."
        body.text = edited
        saveDraftWithShortcut()
        tryVerify(() => !win.editing && !win.pending, 5000, win.problem)
        compare(win.problem, "")
        compare(win.current.body, edited)
        verify(fixture.readSyncFile(path, name).startsWith("Packing list\n\n" + edited + "\n\nid: " + packing + "\n"))
        compare(tempEntries(path), [])

        // Create a note with New note.
        mouseClick(visibleControl("newNoteAction"))
        const title = control("draftTitle")
        tryCompare(control("draftBody"), "activeFocus", true)
        title.text = "Ferry times"
        body.text = "Morning boat at 09:15."
        saveDraftWithShortcut()
        tryVerify(() => !win.editing && !win.pending, 5000, win.problem)
        compare(win.problem, "")
        const created = win.current
        verify(/^[0-9a-f]{32}$/.test(created.id), created.id)
        compare(created.parent_id, travel)
        const createdText = fixture.readSyncFile(path, created.id + ".md")
        verify(createdText.startsWith("Ferry times\n\nMorning boat at 09:15.\n\nid: " + created.id + "\n"), createdText)
        compare(property(createdText, "parent_id"), travel)
        verify(win.notes.rows().some(row => row.id === created.id))

        // Another writer changes the note while Faristol edits it: Reload shows the current version.
        win.openNoteInNotebook(win.notes.rows().find(row => row.id === packing))
        tryVerify(() => win.current?.id === packing && !win.pending)
        mouseClick(visibleControl("editNoteAction"))
        tryCompare(body, "activeFocus", true)
        body.text = "My draft"
        const outside = fixture.readSyncFile(path, name)
            .replace("Edited in Faristol.", "Changed by Joplin.")
            .replace(/^updated_time: .*$/m, "updated_time: 2030-01-01T00:00:00.000Z")
        fixture.writeSyncFile(path, name, outside)
        const before = fixture.syncFolderSnapshot(path)
        saveDraftWithShortcut()
        tryVerify(() => !win.pending && win.saveConflicted, 5000, win.problem)
        verify(/changed in the sync folder.*Reload/i.test(win.problem), win.problem)
        verify(win.editing)
        compare(body.text, "My draft")
        compare(fixture.syncFolderSnapshot(path), before, "A conflict writes nothing")
        const reload = findVisibleItem(win.contentItem, item => item.objectName === "problemBanner").actions[0]
        compare(reload.text, "Reload")
        verify(reload.visible && reload.enabled)
        reload.trigger()
        tryVerify(() => !win.pending && body.text.indexOf("Changed by Joplin.") >= 0, 5000, body.text)
        compare(win.problem, "")
        compare(win.current.updated_time, Date.parse("2030-01-01T00:00:00.000Z"))
        verify(control("reloadedDraftNotice").visible)

        // The reloaded version saves.
        body.text = body.text + "\n\nAfter reload."
        saveDraftWithShortcut()
        tryVerify(() => !win.editing && !win.pending, 5000, win.problem)
        compare(win.problem, "")
        verify(fixture.readSyncFile(path, name).indexOf("Changed by Joplin.\n\nAfter reload.") >= 0)
        verify(Date.parse(property(fixture.readSyncFile(path, name), "updated_time")) > Date.parse("2030-01-01T00:00:00.000Z"))
        fixture.clearSettings()
    }

    function test_apiUpdateSettlesBeforeDesktopSave() {
        const path = richFolder()
        const name = packing + ".md"
        fixture.writeSyncFile(path, archive + ".md", notebook(archive, "Archive", {}))
        openFolderWindow(path)
        win.openNoteInNotebook(win.notes.get(packing))
        tryVerify(() => win.current?.id === packing && !win.pending)
        const original = win.current
        win.edit(false)
        tryCompare(win, "editing", true)
        const body = control("draftBody")
        body.text = "My desktop draft"

        fixture.watchSyncCreations(path, "", true)
        const accepted = fixture.queueApiNoteUpdate(lib, original, {title: "API title"})
        win.save()
        const stale = fixture.queueApiNoteUpdate(lib, original, {title: "Stale API title"})
        verify(win.pending)
        compare(fixture.apiNoteResult(accepted).status, undefined)
        tryVerify(() => !win.pending && win.saveConflicted)
        tryVerify(() => fixture.apiNoteResult(stale).status === "StaleRevision")
        const confirmed = fixture.apiNoteResult(accepted)
        compare(confirmed.id, accepted)
        compare(confirmed.status, "Confirmed")
        compare(confirmed.note.title, "API title")
        compare(confirmed.note.body, original.body)
        verify(/^"[a-f0-9]{64}"$/.test(confirmed.etag))
        compare(fixture.apiNoteResult(stale).id, stale)
        compare(fixture.syncCreations(), [name])
        compare(tempEntries(path), [])
        compare(fixture.readSyncFile(path, name).split("\n")[0], "API title")
        compare(win.notes.get(packing).title, "API title")
        compare(body.text, "My desktop draft")
        win.reloadNote()
        tryVerify(() => !win.pending && !!win.reloadedDraft)
        win.reapplyDraft()
        const title = control("draftTitle")
        compare(title.text, original.title)
        title.text = confirmed.note.title
        win.save()
        tryVerify(() => !win.pending && !win.editing)
        compare(win.current.title, "API title")
        compare(win.current.body, "My desktop draft")

        // A separate writer changes the body without advancing the timestamp.
        const queued = fixture.queueApiNoteUpdate(lib, win.current, {title: "Reject this title"})
        const outside = fixture.readSyncFile(path, name).replace("My desktop draft", "Changed at the source")
        fixture.writeSyncFile(path, name, outside)
        tryVerify(() => fixture.apiNoteResult(queued).status === "StaleRevision")
        compare(fixture.readSyncFile(path, name), outside)
        compare(tempEntries(path), [])

        const moved = fixture.queueApiNoteUpdate(lib, loaded(packing), {parent_id: archive})
        tryVerify(() => fixture.apiNoteResult(moved).status === "Confirmed")
        compare(win.book.id, archive)
        compare(win.current.body, "Changed at the source")
        compare(property(fixture.readSyncFile(path, name), "parent_id"), archive)
        compare(property(fixture.readSyncFile(path, name), "plugin_future_key"), "kept value")

        win.startSearch()
        control("searchField").text = "Changed at the source"
        tryVerify(() => win.searchPreviewNote?.id === packing)
        const indexed = fixture.queueApiNoteUpdate(lib, win.current, {body: "Changed at the source again"})
        tryVerify(() => fixture.apiNoteResult(indexed).status === "Confirmed")
        tryVerify(() => win.searchPreviewNote?.body === "Changed at the source again")
        control("searchField").text = "source again"
        tryVerify(() => win.searchResults.notes.some(row => row.id === packing))
        win.closeSearch()

        const oldLibrary = fixture.queueApiNoteUpdate(lib, win.current, {title: "Wrong library"})
        compare(lib.openSyncFolder(richFolder()), "")
        tryVerify(() => fixture.apiNoteResult(oldLibrary).status === "LibraryChanged")
        compare(property(fixture.readSyncFile(path, name), "parent_id"), archive)
        compare(fixture.readSyncFile(path, name).split("\n")[0], "API title")
    }

    // Syncs the folder in the window as an automatic sync does, and returns the reason of a failure.
    function syncWindow() {
        synced.clear()
        lib.sync()
        tryCompare(synced, "count", 1)
        return synced.signalArguments[0][0]
    }

    function openWindowNote(id) {
        win.openNoteInNotebook(win.notes.get(id))
        tryVerify(() => win.current?.id === id && !win.pending)
        // The note's row takes the focus last.
        tryVerify(() => control("sidebarList").activeFocus)
    }

    function test_syncUpdatesTheOpenNote_data() {
        return [{tag: "short note", count: 120}, {tag: "long note in parts", count: 2000}]
    }

    // The open note takes the title, the body and the notebook that another program gave it. The
    // reader stays where it is, and the focus stays on another control.
    function test_syncUpdatesTheOpenNote(data) {
        failOnWarning(/TypeError|ReferenceError/)
        const body = Array.from({length: data.count}, (_, index) => "Paragraph " + index + " with some words to fill the line.").join("\n\n")
        const path = makeFolder({
            [travel + ".md"]: notebook(travel, "Travel", {}),
            [archive + ".md"]: notebook(archive, "Archive", {}),
            [packing + ".md"]: note(packing, travel, "Packing list", body, "2026-11-03T10:00:00.000Z", {})
        })
        openFolderWindow(path)
        openWindowNote(packing)
        const view = win.noteViews[0]
        tryVerify(() => view.contentHeight > 3 * view.height)
        view.contentY = view.originY + view.contentHeight / 2
        const inParts = data.count > 1000
        // The parts in view take their real heights over several frames.
        const settledPlace = () => {
            const place = () => inParts ? win.currentNotePositions()[0] : {part: 0, offset: view.contentY, fraction: false}
            tryVerify(() => !win.notePositions && (!inParts || !!place()?.fraction))
            wait(200)
            return place()
        }
        const before = settledPlace()
        const button = visibleControl("syncAction")
        button.forceActiveFocus(Qt.TabFocusReason)

        const changed = body + "\n\nAdded elsewhere."
        fixture.writeSyncFile(path, packing + ".md", note(packing, archive, "Packing plan", changed, "2026-11-04T10:00:00.000Z", {}))
        compare(syncWindow(), "")
        tryVerify(() => win.current?.body === changed && win.current.title === "Packing plan")
        compare(win.book.id, archive)
        const now = settledPlace()
        compare(now.part, before.part)
        fuzzyCompare(now.offset, before.offset, before.fraction ? .02 : 1)
        verify(button.activeFocus, "The focus stays: " + win.activeFocusItem)
        compare(win.problem, "")

        // The open notebook is a copy of its row.
        fixture.writeSyncFile(path, archive + ".md", notebook(archive, "Old trips", {updated_time: "2026-11-05T09:00:00.000Z"}))
        compare(syncWindow(), "")
        tryVerify(() => win.book.title === "Old trips")

        // A library that becomes encrypted is read-only, and so is the open note.
        for (const encrypted of [true, false]) {
            fixture.writeSyncFile(path, "info.json", JSON.stringify({version: 3, e2ee: {value: encrypted, updatedTime: 0}, appMinVersion: "3.7.0"}))
            compare(syncWindow(), "")
            compare(lib.syncFolderReadOnly, encrypted)
            tryVerify(() => win.canEdit !== encrypted)
        }
        fixture.clearSettings()
    }

    // A note that is gone closes and shows its notebook, or the shelf when that is gone too. The window
    // says why, and the focus moves only from what closed.
    function test_syncClosesWhatWasRemoved() {
        failOnWarning(/TypeError|ReferenceError/)
        const path = makeFolder({
            [travel + ".md"]: notebook(travel, "Travel", {}),
            [archive + ".md"]: notebook(archive, "Archive", {}),
            [trashedBook + ".md"]: notebook(trashedBook, "Plans", {}),
            [packing + ".md"]: note(packing, travel, "Packing list", "Passport", "2026-11-03T10:00:00.000Z", {}),
            [route + ".md"]: note(route, travel, "Route", "Coastal road", "2026-11-02T10:00:00.000Z", {}),
            [htmlNote + ".md"]: note(htmlNote, archive, "Ferry", "Harbour", "2026-11-02T10:00:00.000Z", {})
        })
        openFolderWindow(path)
        const banner = control("problemBanner")
        const button = visibleControl("syncAction")
        const syncWithout = ids => {
            for (const id of ids)
                fixture.removeSyncFile(path, id + ".md")
            compare(syncWindow(), "")
            tryVerify(() => banner.visible)
            verify(!win.current && !win.openingNote && !win.pending)
        }

        openWindowNote(packing)
        button.forceActiveFocus(Qt.TabFocusReason)
        fixture.recordAnnouncements(true)
        syncWithout([packing])
        compare(win.book.id, travel)
        compare(banner.text, "“Packing list” was removed outside Faristol, so the note closed.")
        // A focus move would come after the event.
        wait(100)
        verify(button.activeFocus, "The focus stays: " + win.activeFocusItem)
        tryVerify(() => fixture.announcements().some(entry => entry.message.includes("was removed outside Faristol")))
        fixture.recordAnnouncements(false)

        // The focus was in the note, so it goes to the notebook.
        openWindowNote(route)
        win.focusNote()
        syncWithout([route])
        tryVerify(() => win.shown(win.activeFocusItem) && win.activeFocusItem !== win.contentItem)

        openWindowNote(htmlNote)
        syncWithout([htmlNote, archive])
        verify(win.onShelf)
        compare(banner.text, "“Ferry” and its notebook were removed outside Faristol, so the note closed.")

        // An open notebook without a note.
        win.openBook(win.books.get(trashedBook))
        compare(win.problem, "")
        syncWithout([trashedBook])
        verify(win.onShelf)
        compare(banner.text, "The notebook “Plans” was removed outside Faristol, so it closed.")
        fixture.clearSettings()
    }

    function test_syncKeepsTheDraft() {
        failOnWarning(/TypeError|ReferenceError/)
        const name = packing + ".md"
        const path = makeFolder({
            [travel + ".md"]: notebook(travel, "Travel", {}),
            [packing + ".md"]: note(packing, travel, "Packing list", "Passport", "2026-11-03T10:00:00.000Z", {})
        })
        openFolderWindow(path)
        openWindowNote(packing)
        const banner = control("problemBanner")
        const reload = banner.actions[0]
        const body = control("draftBody")
        const version = win.current
        win.edit(false)
        body.text = "My draft"

        // A write of this window that a sync reports is not a conflict.
        opened.clear()
        lib.itemsChangedElsewhere([packing], [])
        tryCompare(opened, "count", 1)
        verify(!win.saveConflicted && !win.problem)

        fixture.writeSyncFile(path, name, note(packing, travel, "Packing list", "Changed elsewhere", "2030-01-01T00:00:00.000Z", {}))
        const outside = fixture.readSyncFile(path, name)
        compare(syncWindow(), "")
        tryVerify(() => win.saveConflicted)
        verify(banner.visible && /changed while you were editing.*Reload/.test(banner.text), banner.text)
        verify(reload.visible && win.editing)
        compare(body.text, "My draft")
        compare(win.current, version)
        saveDraftWithShortcut()
        tryVerify(() => !win.pending && /changed in the sync folder/.test(win.problem), 5000, win.problem)
        compare(fixture.readSyncFile(path, name), outside, "Save writes nothing")
        win.discardDraft()
        tryVerify(() => win.current.body === "Changed elsewhere")
        compare(win.problem, "")

        // The note goes away under the draft.
        win.edit(false)
        body.text = "My second draft"
        fixture.removeSyncFile(path, name)
        compare(syncWindow(), "")
        tryVerify(() => banner.visible)
        compare(banner.text, "This note was removed while you were editing, so Faristol cannot save it. Your draft stays available. Copy the text that you want to keep.")
        verify(!reload.visible, "There is no version to reload")
        saveDraftWithShortcut()
        tryVerify(() => !win.pending && banner.visible)
        verify(!reload.visible && win.editing)
        compare(body.text, "My second draft")
        compare(fixture.readSyncFile(path, name), "", "Save does not bring the note back")
        win.discardDraft()
        tryVerify(() => !win.current && win.problem.startsWith("“Packing list” was removed"))
        fixture.clearSettings()
    }

    // The rows that a sync inserts, moves and removes leave the sidebar where it is. The selection and
    // the focus stay on their note, not on its row number.
    function test_syncKeepsTheSidebar() {
        failOnWarning(/TypeError|ReferenceError/)
        const itemId = (prefix, index) => prefix + index.toString(16).padStart(31, "0")
        const time = minutes => new Date(Date.parse("2026-11-03T10:00:00.000Z") + minutes * 60000).toISOString()
        const files = {
            [travel + ".md"]: notebook(travel, "Travel", {}),
            [archive + ".md"]: notebook(archive, "Archive", {parent_id: travel})
        }
        for (let index = 0; index < 60; ++index)
            files[itemId("e", index) + ".md"] = note(itemId("e", index), travel, "Note " + index, "Body", time(-index), {})
        for (let index = 0; index < 40; ++index)
            files[itemId("f", index) + ".md"] = notebook(itemId("f", index), "Book " + String(index).padStart(2, "0"), {})
        const path = makeFolder(files)
        openFolderWindow(path)
        tryCompare(lib, "canSync", true)
        const open = itemId("e", 30)
        openWindowNote(open)
        const list = control("sidebarList")
        const tree = control("notebookTree")
        const branches = control("notebookTreeList")
        tree.setBranchExpanded(travel, true)
        verify(waitForPolish(win))
        branches.contentY = branches.originY + 6.5 * branches.itemAtIndex(0).height
        list.itemAtIndex(list.currentIndex).item.forceActiveFocus(Qt.TabFocusReason)
        verify(waitForPolish(win))
        list.contentY = list.itemAtIndex(list.currentIndex).y - list.height / 2
        // The first notebook in view, and the place of the open note's row in the list.
        const place = () => {
            const branch = branches.itemAtIndex(branches.indexAt(0, branches.contentY))
            const row = list.itemAtIndex(win.sidebarRows.indexOf(open))
            return [branches.contentY - branch.y, (row?.y ?? -1) - list.contentY, branch.modelData.label, Array.from(tree.expandedIds).join(),
                    row?.item.highlighted, list.currentIndex === win.sidebarRows.indexOf(open)]
        }
        // A list can round its position to a pixel.
        const same = (a, b) => a.every((value, index) => index < 2 ? Math.abs(value - b[index]) <= 1 : value === b[index])
        const before = place()

        // New notes above the view, a new notebook, and a note in view that goes.
        const below = list.itemAtIndex(list.currentIndex + 1).entry.note.id
        for (let index = 100; index < 105; ++index)
            fixture.writeSyncFile(path, itemId("e", index) + ".md", note(itemId("e", index), travel, "New " + index, "New", time(index), {}))
        fixture.writeSyncFile(path, itemId("f", 50) + ".md", notebook(itemId("f", 50), "Abbey", {}))
        fixture.removeSyncFile(path, below + ".md")
        const count = list.count
        compare(syncWindow(), "")
        tryCompare(list, "count", count + 4)
        tryVerify(() => same(place(), before), 5000, before + " " + place())
        verify(list.itemAtIndex(list.currentIndex).item.activeFocus, "The row keeps the focus: " + win.activeFocusItem)
        fixture.clearSettings()
    }

    function test_syncUpdatesTheSearch() {
        failOnWarning(/TypeError|ReferenceError/)
        const path = makeFolder({
            [archive + ".md"]: notebook(archive, "Archive", {}),
            [packing + ".md"]: note(packing, archive, "Packing list", "Passport", "2026-11-03T10:00:00.000Z", {})
        })
        openFolderWindow(path)
        tryCompare(win, "searchState", "complete")
        win.startSearch()
        control("searchField").text = "passport"
        tryVerify(() => win.searchPreviewNote?.id === packing)
        fixture.writeSyncFile(path, packing + ".md", note(packing, archive, "Packing list", "Passport and visa", "2026-11-04T10:00:00.000Z", {}))
        fixture.writeSyncFile(path, archive + ".md", notebook(archive, "Old trips", {updated_time: "2026-11-05T09:00:00.000Z"}))
        compare(syncWindow(), "")
        tryVerify(() => win.searchPreviewNote.body === "Passport and visa")
        tryVerify(() => win.searchHits[0]?.path === "Old trips", 5000, JSON.stringify(win.searchHits))
        fixture.clearSettings()
    }

    // A change that arrives while the window works waits until it ends. A trash of this window keeps its
    // own navigation and its own message.
    function test_syncWaitsForTheWindow() {
        failOnWarning(/TypeError|ReferenceError/)
        const path = makeFolder({
            [travel + ".md"]: notebook(travel, "Travel", {}),
            [packing + ".md"]: note(packing, travel, "Packing list", "Passport", "2026-11-03T10:00:00.000Z", {}),
            [route + ".md"]: note(route, travel, "Route", "Coastal road", "2026-11-02T10:00:00.000Z", {})
        })
        openFolderWindow(path)
        tryCompare(lib, "canSync", true)
        openWindowNote(packing)
        win.trashNote(win.current)
        verify(win.pending)
        lib.itemsChangedElsewhere([], [packing])
        tryVerify(() => win.current?.id === route && !win.pending, 10000, win.trashProblem)
        wait(100)
        compare(win.current.id, route)
        compare(win.problem, "")
        verify(control("trashUndo").visible)
        fixture.clearSettings()
    }

    // JOPL-0154: an end-to-end encrypted sync folder stays read-only and says why.
    function test_encryptedFolderStaysReadOnlyInTheWindow() {
        const files = {}
        files[travel + ".md"] = notebook(travel, "Travel", {})
        files[packing + ".md"] = note(packing, travel, "Packing list", "Body", "2026-11-03T10:00:00.000Z", {})
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: true, updatedTime: 0}, appMinVersion: "3.7.0"}))
        for (const file of Object.keys(files))
            fixture.writeSyncFile(path, file, files[file])
        const before = fixture.syncFolderSnapshot(path)
        openFolderWindow(path)
        verify(lib.syncFolderReadOnly)
        verify(!win.canSaveNotes)
        win.openNoteInNotebook(win.notes.rows().find(row => row.id === packing))
        tryVerify(() => win.current?.id === packing && !win.pending)
        verify(!win.canEdit)
        const text = "Faristol does not edit notes in this library."
        compare(win.readOnlyText, text)
        const notice = visibleControl("readOnlyNotice")
        compare(notice.text, text)
        verify(!control("editNoteAction").enabled)
        compare(control("editNoteAction").Accessible.description, text)
        verify(!control("newNoteAction").visible)
        win.edit(false)
        win.edit(true)
        verify(!win.editing)
        compare(fixture.syncFolderSnapshot(path), before)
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
        // The alert waits its turn behind the loading status in the shared queue (JOPL-0200).
        wait(AnnouncementQueue.gap + 50)
        const spoken = fixture.announcements().filter(entry => entry.message.indexOf(win.problem) >= 0)
        compare(spoken.map(entry => entry.assertive ? "assertive" : "polite"), ["assertive"])
        verify(fixture.announcements().every(entry => entry.message.indexOf(secret) < 0))
        fixture.clearSettings()
    }
    // JOPL-0128: a note's resource images load from .resource/<id>. They are never wider than the
    // reading column, and a resource that cannot load shows a placeholder with its name.
    function test_folderNoteImages() {
        const imaged = "a223456789abcdef0123456789abcdef"
        const map = "b223456789abcdef0123456789abcdef"
        const locked = "c223456789abcdef0123456789abcdef"
        const missing = "d223456789abcdef0123456789abcdef"
        const files = {}
        files[travel + ".md"] = notebook(travel, "Travel", {})
        files[imaged + ".md"] = note(imaged, travel, "Route map",
                                     "Before\n\n![Coast map](:/" + map + ")\n\n![](:/" + resource + ")\n\n" +
                                     "![Sealed](:/" + locked + ") ![Gone](:/" + missing + ")\n\nAfter",
                                     "2026-11-03T10:00:00.000Z", {})
        files[map + ".md"] = item("map.svg", "", {id: map, mime: "image/svg+xml", type_: 4})
        files[".resource/" + map] = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"4000\" height=\"1000\">" +
                                    "<rect width=\"4000\" height=\"1000\" fill=\"#3070b0\"/></svg>"
        // The resource item exists, but its file has not synced yet.
        files[resource + ".md"] = item("photo.jpg", "", {id: resource, mime: "image/jpeg", type_: 4})
        files[locked + ".md"] = item("sealed.png", "", {id: locked, mime: "image/png", type_: 4, encryption_blob_encrypted: 1})
        files[".resource/" + locked] = "JED01" + secret
        const path = makeFolder({})
        fixture.makeSyncDirectory(path, ".resource")
        for (const name of Object.keys(files))
            fixture.writeSyncFile(path, name, files[name])
        const before = fixture.syncFolderSnapshot(path)
        openFolderWindow(path)

        win.openNoteInNotebook(win.notes.rows().find(row => row.id === imaged))
        tryVerify(() => win.current?.id === imaged && !win.pending)
        const reader = control("readerScroll")
        const images = () => findVisibleItems(reader, child => child.objectName === "noteImage")
        tryCompare(images(), "length", 4)
        let picture
        tryVerify(() => !!(picture = findVisibleItem(reader, child => child.objectName === "noteImagePicture")), 5000,
                  "The SVG resource renders")
        compare(picture.status, Image.Ready)
        verify(waitForPolish(win))
        const column = control("readerColumn")
        verify(picture.width > 0 && picture.width <= column.width, picture.width + " fits in " + column.width)
        fuzzyCompare(picture.height, picture.width / 4, 1, "The image keeps its aspect ratio")

        const names = findVisibleItems(reader, child => child.objectName === "noteImagePlaceholderName").map(label => label.text)
        compare(names.sort(), ["Image not available: Gone", "Image not available: photo.jpg", "Image not available: sealed.png"])
        verify(JSON.stringify(findVisibleItems(reader, child => typeof child.text === "string").map(child => child.text))
               .indexOf(secret) < 0, "The encrypted file never reaches the reader")
        // The prose around the images still renders.
        const prose = findVisibleItems(reader, child => child.objectName === "noteBody").map(text => text.getText(0, text.length))
        compare(prose, ["Before", "After"])

        // IDs from QML never reach a path unless they are item IDs.
        compare(lib.resource("../" + map).state, "failed")
        compare(lib.resource("locks/" + map).state, "failed")
        compare(fixture.syncFolderSnapshot(path), before, "Showing images changes nothing in the folder")
        fixture.clearSettings()
    }

    // JOPL-0184: a video larger than 32 MiB in .resource/<id> plays from a session copy. Faristol
    // leaves the original file as it is. An image that large still shows the placeholder.
    function test_folderLargeAttachments() {
        const recorded = "a323456789abcdef0123456789abcdef"
        const video = "b323456789abcdef0123456789abcdef"
        const scan = "c323456789abcdef0123456789abcdef"
        const size = 48 * 1024 * 1024
        const files = {}
        files[travel + ".md"] = notebook(travel, "Travel", {})
        files[recorded + ".md"] = note(recorded, travel, "Screen recording",
                                       "Recording:\n\n![screen-recording.webm](:/" + video + ")\n\n![scan.png](:/" + scan + ")\n\nEnd.",
                                       "2026-11-03T10:00:00.000Z", {})
        files[video + ".md"] = item("screen-recording.webm", "", {id: video, mime: "video/webm", type_: 4})
        files[scan + ".md"] = item("scan.png", "", {id: scan, mime: "image/png", type_: 4})
        const path = makeFolder({})
        fixture.makeSyncDirectory(path, ".resource")
        for (const name of Object.keys(files))
            fixture.writeSyncFile(path, name, files[name])
        fixture.writeLargeSyncResource(path, video, "b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2", size)
        fixture.writeLargeSyncResource(path, scan, "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1", size)
        const original = fixture.attachmentFile("file://" + path + "/.resource/" + video)
        openFolderWindow(path)

        lib.resource(video)
        tryVerify(() => lib.resource(video).state !== "loading", 20000, "The video loads")
        const entry = lib.resource(video)
        compare(entry.state, "ready", entry.reason)
        compare(entry.size, size)
        compare(fixture.attachmentFile(entry.source), {exists: true, writable: false, size: size})
        verify(entry.source.indexOf(path) < 0, "The player gets a copy, never the sync folder's file")
        compare(fixture.attachmentFile("file://" + path + "/.resource/" + video), original, "The sync folder's file stays as it is")

        win.openNoteInNotebook(win.notes.rows().find(row => row.id === recorded))
        tryVerify(() => win.current?.id === recorded && !win.pending)
        const reader = control("readerScroll")
        let player
        tryVerify(() => !!(player = findVisibleItem(reader, child => child.objectName === "noteVideo")), 5000,
                  "The large video shows a player")
        tryVerify(() => player.player.duration > 0 && player.player.seekable, 10000, "The large video plays")
        tryVerify(() => lib.resource(scan).state === "failed", 5000, "The large image is refused")
        compare(lib.resource(scan).reason, "This attachment is too large to show.")
        tryVerify(() => !!findVisibleItem(reader, child => child.objectName === "noteImagePlaceholderName"
                                          && child.text === "Image not available: scan.png"), 5000, "The image shows its placeholder")
        fixture.clearSettings()
    }

    function findVisibleItems(item, matches) {
        if (!item.visible)
            return []
        const found = matches(item) ? [item] : []
        for (const child of item.children)
            found.push(...findVisibleItems(child, matches))
        return found
    }

    // JOPL-0133: drops a file from the file manager at the end of the editor text.
    function dropAtEnd(body, file) {
        // The drop point comes from the editor's layout.
        verify(waitForPolish(win))
        const area = findChild(body, "markdownEditorArea")
        const end = area.positionToRectangle(area.length)
        return fixture.dragFiles(area, end.x + 1, end.y + end.height / 2, [String(fixture.attachmentFileUrl(file))], true)
    }

    function linkedResource(text, file) {
        const match = new RegExp("\\[" + file.replace(".", "\\.") + "\\]\\(:/([0-9a-f]{32})\\)").exec(text)
        verify(match, file + " is linked in " + JSON.stringify(text))
        return match[1]
    }

    // JOPL-0133: files dropped on the editor become Joplin resources in the sync folder: the blob
    // .resource/<id> holds the file's bytes and <id>.md is a resource item as Joplin writes it. An
    // image shows in the editor and, after the save, in the reader; a document is a link.
    function test_dropAttachesFilesToTheFolder() {
        const path = richFolder()
        openFolderWindow(path)
        win.openNoteInNotebook(win.notes.rows().find(row => row.id === packing))
        tryVerify(() => win.current?.id === packing && !win.pending)
        mouseClick(visibleControl("editNoteAction"))
        const body = control("draftBody")
        tryCompare(body, "activeFocus", true)
        const original = body.text

        // A file dragged over the editor marks it, and leaving clears the mark.
        const area = findChild(body, "markdownEditorArea")
        verify(fixture.dragFiles(area, 20, 20, [String(fixture.attachmentFileUrl("whiteboard.png"))], false))
        verify(body.dropActive)
        fixture.leaveDrag(area)
        verify(!body.dropActive)

        verify(dropAtEnd(body, "whiteboard.png"))
        // The file is stored after the drop returns: the window shows progress and holds Save.
        verify(win.attaching)
        verify(control("attachStatus").visible)
        compare(control("attachStatusText").text, "Attaching “whiteboard.png”…")
        verify(!control("saveDraft").enabled)
        tryVerify(() => !win.attaching, 5000, win.problem)
        compare(win.problem, "")
        verify(!control("attachStatus").visible)
        const image = linkedResource(body.text, "whiteboard.png")
        verify(body.text.startsWith(original), "The draft text stays")
        verify(body.text.endsWith("\n\n![whiteboard.png](:/" + image + ")"), body.text)
        // The editor draws the picture, not its source.
        verify(findChild(body, "markdownEditorArea").text.indexOf("￼") >= 0)

        verify(dropAtEnd(body, "inventory.odt"))
        tryVerify(() => !win.attaching, 5000, win.problem)
        compare(win.problem, "")
        const document = linkedResource(body.text, "inventory.odt")
        // A link dropped after the image gets a paragraph of its own, so the image line stays an image.
        verify(body.text.endsWith("![whiteboard.png](:/" + image + ")\n\n[inventory.odt](:/" + document + ")"), body.text)

        // Each resource is a blob and an item file, written through temp/ and left in no temp file.
        const snapshot = fixture.syncFolderSnapshot(path)
        compare(snapshot[".resource/" + image].split(":")[2], fixture.attachmentHash("whiteboard.png"))
        compare(snapshot[".resource/" + document].split(":")[2], fixture.attachmentHash("inventory.odt"))
        compare(tempEntries(path), [])
        const item = fixture.readSyncFile(path, image + ".md")
        verify(item.startsWith("whiteboard.png\n\nid: " + image + "\nmime: image/png\n"), item)
        verify(item.endsWith("type_: 4"), "No final newline")
        compare(property(item, "file_extension"), "png")
        compare(property(item, "size"), String(snapshot[".resource/" + image].split(":")[1]))
        compare(property(item, "encryption_applied"), "0")
        compare(properties(item).map(line => line.slice(0, line.indexOf(":"))),
                ["id", "mime", "filename", "created_time", "updated_time", "user_created_time", "user_updated_time",
                 "file_extension", "encryption_cipher_text", "encryption_applied", "encryption_blob_encrypted", "size",
                 "is_shared", "share_id", "master_key_id", "user_data", "blob_updated_time", "ocr_text", "ocr_details",
                 "ocr_status", "ocr_error", "ocr_driver_id", "is_locked", "type_"])
        compare(property(fixture.readSyncFile(path, document + ".md"), "mime"), "application/vnd.oasis.opendocument.text")

        // After the save, the note links both resources and the reader shows the image.
        const saved = body.text
        saveDraftWithShortcut()
        tryVerify(() => !win.editing && !win.pending, 5000, win.problem)
        compare(win.current.body, saved)
        verify(fixture.readSyncFile(path, packing + ".md").startsWith("Packing list\n\n" + saved + "\n\nid: " + packing + "\n"))
        const reader = control("readerScroll")
        let picture
        tryVerify(() => !!(picture = findVisibleItems(reader, child => child.objectName === "noteImagePicture")
                           .find(child => child.status === Image.Ready && child.sourceSize.width === 96)), 5000,
                  "The dropped image renders in the reader")
        // The dropped document is a paragraph of its own, so the reader shows its card (JOPL-0191).
        let card
        tryVerify(() => !!(card = findVisibleItems(reader, item => item.objectName === "noteAttachment")
                           .find(item => item.name === "inventory.odt")), 5000, "The dropped document shows as a card")
        tryVerify(() => card.resource?.mime === "application/vnd.oasis.opendocument.text", 5000, JSON.stringify(card.resource))
        compare(card.resource.size, Number(snapshot[".resource/" + document].split(":")[1]))
        fixture.clearSettings()
    }

    // JOPL-0133: a file that cannot be stored keeps the draft as it was and shows why.
    function test_failedDropKeepsTheDraft() {
        const path = richFolder()
        openFolderWindow(path)
        win.openNoteInNotebook(win.notes.rows().find(row => row.id === packing))
        tryVerify(() => win.current?.id === packing && !win.pending)
        mouseClick(visibleControl("editNoteAction"))
        const body = control("draftBody")
        tryCompare(body, "activeFocus", true)
        body.text = "My draft"
        const before = fixture.syncFolderSnapshot(path)
        fixture.setSyncFolderWritable(path, false)
        try {
            verify(dropAtEnd(body, "warranty.pdf"))
            tryVerify(() => !win.attaching, 5000)
        } finally {
            fixture.setSyncFolderWritable(path, true)
        }
        verify(win.problem.length > 0, "The failure shows")
        verify(findVisibleItem(win.contentItem, item => item.objectName === "problemBanner"), "The error banner shows")
        verify(win.editing)
        compare(body.text, "My draft")
        compare(fixture.syncFolderSnapshot(path), before, "Nothing is left in the folder")

        // A later drop works, and its link replaces nothing. It goes in a paragraph of its own (JOPL-0191).
        verify(dropAtEnd(body, "warranty.pdf"))
        tryVerify(() => !win.attaching, 5000, win.problem)
        compare(win.problem, "")
        verify(/^My draft\n\n\[warranty\.pdf\]\(:\/[0-9a-f]{32}\)$/.test(body.text), body.text)
        fixture.clearSettings()
    }

    // JOPL-0133: an end-to-end encrypted folder refuses attachments and writes nothing.
    function test_encryptedFolderRefusesAttachments() {
        const files = {}
        files[travel + ".md"] = notebook(travel, "Travel", {})
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: true, updatedTime: 0}, appMinVersion: "3.7.0"}))
        for (const name of Object.keys(files))
            fixture.writeSyncFile(path, name, files[name])
        const before = fixture.syncFolderSnapshot(path)
        load(path)
        createFailures.clear()
        lib.attachFile(fixture.attachmentFileUrl("whiteboard.png"), 7, "")
        compare(createFailures.count, 0, "The answer waits for the event loop")
        tryCompare(createFailures, "count", 1)
        compare(createFailures.signalArguments[0][0], 7)
        verify(createFailures.signalArguments[0][1].indexOf("end-to-end encryption") >= 0, createFailures.signalArguments[0][1])
        compare(fixture.syncFolderSnapshot(path), before)
    }

    // JOPL-0133: only regular local files are attached, and each refusal names its cause.
    function test_attachRefusalsNameTheCause() {
        const path = richFolder()
        load(path)
        const before = fixture.syncFolderSnapshot(path)
        createFailures.clear()
        lib.attachFile("https://example.com/whiteboard.png", 1, "")
        lib.attachFile(Qt.resolvedUrl("data/attachments"), 2, "")
        lib.attachFile(Qt.resolvedUrl("data/attachments/missing-file.pdf"), 3, "")
        tryCompare(createFailures, "count", 3)
        const reasons = {}
        for (const args of createFailures.signalArguments)
            reasons[args[0]] = args[1]
        verify(reasons[1].indexOf("Web links cannot be attached") >= 0, reasons[1])
        verify(reasons[2].indexOf("“attachments” is a folder") >= 0, reasons[2])
        verify(reasons[3].indexOf("“missing-file.pdf” does not exist") >= 0, reasons[3])
        compare(fixture.syncFolderSnapshot(path), before)
    }

    function localPath(url) {
        return decodeURIComponent(String(url).replace(/^file:\/\//, ""))
    }

    // Issue #43: the FileTransfer portal resolves a drag with a key in the Flatpak, or natively only
    // when a dropped path is missing, and a portal that gives no usable path leaves the drop as it was.
    function test_resolveDroppedFilesAsksThePortalForMissingPaths() {
        const present = fixture.attachmentFileUrl("whiteboard.png")
        const missing = Qt.resolvedUrl("data/attachments/missing-file.pdf")
        const resolved = localPath(fixture.attachmentFileUrl("warranty.pdf"))
        fixture.fakePortal(lib, "test-key", ["relative/warranty.pdf", ":/warranty.pdf", resolved])

        // Files that this process can read keep their paths, and the portal is not asked.
        compare(lib.resolveDroppedFiles([present], "test-key").map(String), [String(present)])
        compare(fixture.portalCalls(), 0)

        // A missing path takes the portal's absolute paths. The key loses the NUL that ends it.
        compare(lib.resolveDroppedFiles([missing], "test-key\u0000").map(String), [String(fixture.attachmentFileUrl("warranty.pdf"))])
        compare(fixture.portalCalls(), 1)

        // A portal that gives no paths for the key leaves the drop as it was.
        compare(lib.resolveDroppedFiles([missing], "other-key").map(String), [String(missing)])
        compare(fixture.portalCalls(), 2)

        // A drag without a key is not a portal transfer.
        compare(lib.resolveDroppedFiles([missing], " \n").map(String), [String(missing)])
        compare(fixture.portalCalls(), 2)

        // In the Flatpak sandbox a host path can name a different file of the sandbox, such as one
        // in /usr, so a drag with a key always asks the portal.
        fixture.setFlatpakId(true)
        compare(lib.resolveDroppedFiles([present], "test-key").map(String), [String(fixture.attachmentFileUrl("warranty.pdf"))])
        compare(fixture.portalCalls(), 3)
        compare(lib.resolveDroppedFiles([present], " \n").map(String), [String(present)])
        compare(fixture.portalCalls(), 3)
    }

    // Issue #43: in the Flatpak sandbox the dropped host path does not exist, and the file is
    // attached from the path that the FileTransfer portal gives for the drag's key.
    function test_portalDropAttachesTheTransferredFile() {
        const path = richFolder()
        openFolderWindow(path)
        fixture.fakePortal(lib, "test-key", [localPath(fixture.attachmentFileUrl("whiteboard.png"))])
        win.openNoteInNotebook(win.notes.rows().find(row => row.id === packing))
        tryVerify(() => win.current?.id === packing && !win.pending)
        mouseClick(visibleControl("editNoteAction"))
        const body = control("draftBody")
        tryCompare(body, "activeFocus", true)
        const original = body.text

        verify(waitForPolish(win))
        const area = findChild(body, "markdownEditorArea")
        const end = area.positionToRectangle(area.length)
        verify(fixture.dragMimeData(area, end.x + 1, end.y + end.height / 2, {
            "text/uri-list": "file:///host/only/whiteboard.png\r\n",
            "application/vnd.portal.filetransfer": "test-key"
        }, true), "The editor takes the portal drop")
        compare(fixture.portalCalls(), 1)
        tryVerify(() => !win.attaching, 5000, win.problem)
        compare(win.problem, "")
        const image = linkedResource(body.text, "whiteboard.png")
        verify(body.text.startsWith(original), "The draft text stays")
        verify(body.text.endsWith("\n\n![whiteboard.png](:/" + image + ")"), body.text)
        compare(fixture.syncFolderSnapshot(path)[".resource/" + image].split(":")[2], fixture.attachmentHash("whiteboard.png"))
        fixture.clearSettings()
    }
}
