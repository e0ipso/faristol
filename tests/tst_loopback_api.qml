import QtQml
import QtTest
import com.canpicasoft.faristol.library

TestCase {
    id: test
    name: "LoopbackApi"

    // connectedtest.cpp exposes the harness objects as context properties.
    // Holding them here lets the tests reach them through the TestCase.
    // qmllint disable unqualified
    readonly property var service: harnessService
    readonly property var fixture: harnessFixture
    readonly property var lib: library
    // qmllint enable unqualified

    readonly property string noteId: "11111111111111111111111111111111"
    readonly property string folderId: "22222222222222222222222222222222"
    readonly property string otherFolderId: "33333333333333333333333333333333"
    readonly property string otherNoteId: "44444444444444444444444444444444"
    readonly property string notePath: "/notes/" + noteId
    readonly property double detailTime: 1711972800000
    readonly property string originalTitle: "  Original title\t "
    readonly property string originalBody: " First line  \r\n\r\n\tLast line \r\n"
    readonly property var draft: ({title: "New note", body: "New note body"})
    readonly property var metadata: ({
        is_todo: 1, todo_due: 1712059200000,
        source_url: "https://example.test/fixture", user_created_time: 1700000000000
    })

    property var pageStats: null

    // The service sends the notebooks with the first page of notes, then the other pages
    // (JOPL-0213).
    SignalSpy { id: started; target: test.service; signalName: "libraryStarted" }
    SignalSpy { id: changed; target: test.pageStats === null ? test.service : null; signalName: "libraryChanged" }
    SignalSpy { id: listed; target: test.service; signalName: "libraryListed" }
    SignalSpy { id: search; target: test.service; signalName: "searchLoadFinished" }
    SignalSpy { id: bodies; target: test.service; signalName: "searchBodiesReady" }
    SignalSpy { id: results; target: test.lib.searchIndex; signalName: "resultsReady" }
    SignalSpy { id: opened; target: test.service; signalName: "noteReady" }
    SignalSpy { id: saved; target: test.service; signalName: "saved" }
    SignalSpy { id: failed; target: test.service; signalName: "failed" }
    SignalSpy { id: conflict; target: test.service; signalName: "saveConflict" }

    // Keep only counts and IDs as the 100,000-note library loads (JOPL-0238).
    Connections {
        target: test.service
        enabled: test.pageStats !== null

        function onLibraryChanged(folders, notes, removed) {
            const stats = test.pageStats
            ++stats.pages
            stats.folders += folders.length
            stats.notes += notes.length
            stats.removed += removed.length
            for (const note of notes)
                stats.ids[note.id] = true
        }

        function onLoadProgress(loading, loaded) {
            const stats = test.pageStats
            stats.lastLoading = loading
            if (loading) {
                if (stats.progressUpdates === 0)
                    stats.firstLoaded = loaded
                ++stats.progressUpdates
                stats.lastLoaded = loaded
            }
        }
    }

    function waitForSignal(spy) {
        tryCompare(spy, "count", 1)
        return spy.signalArguments[0]
    }

    function init() {
        fixture.reset(Object.assign({
            id: noteId, parent_id: folderId, title: originalTitle, body: originalBody,
            updated_time: detailTime, markup_language: 1, encryption_applied: 0,
            is_locked: 0, deleted_time: 0, share_id: ""
        }, metadata), {}, [], false)
        service.discardCreateDraft()
        for (const spy of [started, changed, listed, search, bodies, opened, saved, failed, conflict, results])
            spy.clear()
    }

    function cleanup() {
        pageStats = null
    }

    // The notebooks and every note, once the last page of notes has arrived.
    function connectFixture() {
        service.connectLibrary("fixture", fixture.port)
        const [folders, first] = waitForSignal(started)
        tryCompare(listed, "count", 1, 120000)
        waitForSignal(search)
        compare(failed.count, 0)
        let notes = first
        for (const args of changed.signalArguments)
            notes = notes.concat(args[1])
        return [folders, notes]
    }

    function loadDetail(id) {
        const requestId = 1
        service.loadNote(id, requestId)
        const [responseRequestId, note] = waitForSignal(opened)
        compare(responseRequestId, requestId)
        return note
    }

    function loadOriginal() {
        const note = loadDetail(noteId)
        compare(note.body, originalBody)
        compare(note.updated_time, detailTime)
        return note
    }

    function requests(method, path) {
        return fixture.requests.filter(request => request.method === method && request.path === path)
    }

    function test_pagingAndFieldSelection() {
        fixture.setSecondNote(Object.assign(fixture.storedNote(), {
            id: otherNoteId, parent_id: otherFolderId, title: "Later note", body: "Later body"
        }))
        fixture.paginate()

        const [folders, notes] = connectFixture()
        compare(folders.map(folder => folder.id), [folderId, otherFolderId])
        // The note pages load a few at a time, so the notes can arrive in either order.
        compare(notes.map(note => note.id).sort(), [noteId, otherNoteId].sort())
        const later = notes.find(note => note.id === otherNoteId)
        compare(later.parent_id, otherFolderId)
        compare(later.body, undefined)
        compare(requests("GET", "/folders").map(request => request.page), ["1", "2"])
        // The note pages load a few at a time, so at most one page past the last is asked for.
        const notePages = requests("GET", "/notes").map(request => request.page).sort()
        compare(notePages.slice(0, 2), ["1", "2"])
        verify(notePages.length <= 3, notePages.join())
        // The sort orders need the times of every listed notebook and note (JOPL-0156).
        for (const request of requests("GET", "/folders"))
            verify(["created_time", "updated_time"].every(field => request.fields.split(",").includes(field)), request.fields)
        for (const request of requests("GET", "/notes"))
            verify(["created_time", "updated_time"].every(field => request.fields.split(",").includes(field)), request.fields)

        const detail = loadDetail(otherNoteId)
        compare(detail.id, otherNoteId)
        compare(detail.body, "Later body")
        compare(detail.updated_time, detailTime)
        verify(detail.editable)
        const detailRequests = requests("GET", "/notes/" + otherNoteId)
        verify(detailRequests[detailRequests.length - 1].fields.split(",").includes("body"))
        compare(fixture.unexpectedConnections, 0)
    }

    // JOPL-0213: loading the library never reads a note body, and search needs none either.
    function test_loadReadsNoBodies() {
        fixture.setSecondNote(Object.assign(fixture.storedNote(), {id: otherNoteId, title: "Later note", body: "Later body"}))
        const [, notes] = connectFixture()
        compare(notes.map(note => note.id).sort(), [noteId, otherNoteId].sort())
        compare(search.signalArguments[0][0], true)
        compare(bodies.count, 0)
        compare(fixture.bodiesSent, 0)
        compare(fixture.requests.filter(request => request.path.startsWith("/notes/")).length, 0)
    }

    // JOPL-0213: a 100,000-note library shows its notebooks with the first page of notes, within
    // the first-paint budget (JOPL-0207), then gets the other pages as they arrive, with progress.
    function test_progressiveNotePages() {
        const notebookCount = 200, noteCount = 100000
        fixture.useLargeLibrary(notebookCount, noteCount)
        // Key by ID to avoid the cost of inserting 100,000 strings into a QML Set.
        const stats = {
            pages: 0, folders: 0, notes: 0, removed: 0, ids: Object.create(null),
            progressUpdates: 0, firstLoaded: 0, lastLoaded: 0, lastLoading: undefined
        }
        pageStats = stats
        const begin = Date.now()
        service.connectLibrary("fixture", fixture.port)
        const [folders, first] = waitForSignal(started)
        const shown = Date.now() - begin
        verify(shown < 1000, "The notebooks showed after " + shown + " ms")
        compare(folders.length, notebookCount)
        verify(first.length > 0 && first.length <= 100, first.length)
        compare(listed.count, 0, "The notebooks show before the last page")

        tryCompare(listed, "count", 1, 300000)
        for (const note of first)
            stats.ids[note.id] = true
        compare(stats.folders, 0)
        compare(stats.removed, 0)
        compare(first.length + stats.notes, noteCount)
        compare(Object.keys(stats.ids).length, noteCount)
        verify(stats.pages > 100, "The pages arrived one by one: " + stats.pages)
        // Progress counts the notes as they arrive, and ends after the last page.
        verify(stats.progressUpdates > 100 && stats.lastLoaded > stats.firstLoaded, stats.progressUpdates)
        compare(stats.lastLoading, false)
        // Faristol never held a body.
        compare(first[0].body, undefined)
        compare(fixture.bodiesSent, 0)
        compare(bodies.count, 0)
        compare(failed.count, 0)
    }

    // JOPL-0236: a disconnect while the notes load ends the loading state.
    function test_disconnectEndsLoading() {
        fixture.useLargeLibrary(20, 20000)
        // Slow replies keep the load running when the service disconnects.
        fixture.delayReplies(20)
        lib.connectService("fixture", fixture.port)
        tryCompare(started, "count", 1, 20000)
        tryVerify(() => lib.loading, 5000, "The notes load after the notebooks show")
        lib.disconnectService()
        compare(lib.sourceKind, LibrarySource.None)
        compare(lib.loading, false, "Loading ends with the disconnect")
        compare(lib.loadedItems, 0)
        wait(500)
        compare(lib.loading, false, "No page of the dropped load starts it again")
        compare(listed.count, 0)
    }

    // JOPL-0213: at most Api.maxRequests requests wait for the service at once.
    function test_requestsStayWithinTheLimit() {
        fixture.useLargeLibrary(10, 3000)
        connectFixture()
        // Each reply waits long enough for all maxRequests requests to arrive first, also on a busy
        // runner. With a short wait, the first reply can go before the last request arrives.
        fixture.delayReplies(500)
        for (let index = 0; index < 12; ++index)
            service.loadNote(fixture.largeNoteId(index), index + 1)
        tryCompare(opened, "count", 12, 20000)
        compare(fixture.maxPendingReplies, 4)
        const answered = opened.signalArguments.map(args => args[1].id).sort()
        compare(answered, Array.from({length: 12}, (_, index) => fixture.largeNoteId(index)).sort())
    }

    function lighthouseId(match) {
        return fixture.largeNoteId(match * 1000 + 7)
    }

    // JOPL-0213: search runs on the service through /search, a page at a time, and fetches only the
    // bodies of the results it shows.
    function test_searchPagesThroughTheService() {
        fixture.useLargeLibrary(20, 100000)
        lib.connectService("fixture", fixture.port)
        // A library that starts stops the searches of the one before it.
        tryCompare(started, "count", 1, 20000)
        compare(lib.sourceKind, LibrarySource.Service)
        verify(lib.searchIndex.remote)
        const generation = lib.searchIndex.search("lighthouse", 50)
        tryCompare(results, "count", 1, 20000)
        let [resultGeneration, term, notes, offset, total, titlesOnly] = results.signalArguments[0]
        compare(resultGeneration, generation)
        compare(term, "lighthouse")
        compare(offset, 0)
        compare(notes.length, 50)
        compare(total, 51, "More results follow")
        verify(!titlesOnly)
        compare(notes.map(note => note.id), Array.from({length: 50}, (_, match) => lighthouseId(match)))
        compare(notes[0].title, "Note 7")
        compare(notes[0].notebookId, fixture.largeNotebookId(7 % 20))
        verify(notes[0].excerpt.includes("lighthouse"), notes[0].excerpt)
        verify(notes[0].matchRanges.excerpt.length > 0)
        const queries = requests("GET", "/search")
        verify(queries.every(request => request.fields.split(",").includes("body")))
        compare(fixture.bodiesSent, 50, "Only the shown page's bodies")

        lib.searchIndex.more(generation, 50, 50)
        tryCompare(results, "count", 2, 20000)
        ;[resultGeneration, term, notes, offset, total] = results.signalArguments[1]
        compare(offset, 50)
        compare(notes.map(note => note.id), Array.from({length: 50}, (_, match) => lighthouseId(match + 50)))
        compare(total, 100, "The last page ends the results")
        verify(fixture.bodiesSent <= 100, fixture.bodiesSent)
        lib.disconnectService()
    }

    // JOPL-0213: a newer search stops the older one on the service, and only its results arrive.
    function test_searchCancelsStaleQueries() {
        fixture.useLargeLibrary(20, 2000)
        lib.connectService("fixture", fixture.port)
        // A library that starts stops the searches of the one before it.
        tryCompare(started, "count", 1, 20000)
        compare(lib.sourceKind, LibrarySource.Service)
        fixture.holdSearches(true)
        const stale = lib.searchIndex.search("lighthouse", 50)
        tryCompare(fixture, "heldSearchCount", 1)
        fixture.holdSearches(false)
        const current = lib.searchIndex.search("Note 1999", 50)
        tryCompare(fixture, "abortedSearches", 1, 5000)
        tryCompare(results, "count", 1, 20000)
        compare(results.signalArguments[0][0], current)
        compare(results.signalArguments[0][2].map(note => note.id), [fixture.largeNoteId(1999)])

        // Cancel stops a running search the same way.
        fixture.holdSearches(true)
        lib.searchIndex.search("lighthouse", 50)
        tryCompare(fixture, "heldSearchCount", 1)
        lib.searchIndex.cancel(0)
        tryCompare(fixture, "abortedSearches", 2, 5000)
        fixture.releaseSearches()
        wait(100)
        compare(results.count, 1)
        verify(stale !== current)
        lib.disconnectService()
    }

    // JOPL-0237: Joplin reads "+" in a query as a space, so a search for C++ sends each plus
    // percent-encoded.
    function test_searchEncodesPlusSigns() {
        fixture.reset({
            id: noteId, parent_id: folderId, title: "C++ notes", body: "Templates",
            updated_time: detailTime, markup_language: 1, encryption_applied: 0,
            is_locked: 0, deleted_time: 0, share_id: ""
        }, {}, [], false)
        lib.connectService("fixture", fixture.port)
        tryCompare(started, "count", 1, 20000)
        compare(lib.sourceKind, LibrarySource.Service)
        const generation = lib.searchIndex.search("C++", 50)
        tryCompare(results, "count", 1, 20000)
        const [resultGeneration, term, notes] = results.signalArguments[0]
        compare(resultGeneration, generation)
        compare(term, "C++")
        compare(notes.map(note => note.id), [noteId])
        const targets = requests("GET", "/search").map(request => request.target)
        verify(targets.length > 0 && targets.every(target => target.includes("C%2B%2B")), targets)
        lib.disconnectService()
    }

    function test_serviceQuery_data() {
        return [
            {tag: "word", term: "light", query: "light*"},
            {tag: "phrase", term: " ferry  times ", query: "\"ferry times\""},
            {tag: "quotes", term: "say \"hi\"", query: "\"say hi\""},
            {tag: "filter-like", term: "tag:work", query: "\"tag:work\""},
            {tag: "tag", term: "#work", query: "tag:\"work\""},
            {tag: "empty", term: "  ", query: ""}
        ]
    }

    function test_serviceQuery(data) {
        compare(service.serviceQuery(data.term), data.query)
    }

    function test_rejectedToken() {
        service.connectLibrary("rejected", fixture.port)
        verify(/rejected.*token/i.test(waitForSignal(failed)[0]))
        compare(started.count, 0)
        compare(requests("GET", "/folders").length, 1)
        compare(requests("GET", "/notes").length, 0)
    }

    function test_serviceUnavailable_data() {
        return [{tag: "closed port", foreign: false}, {tag: "not Joplin", foreign: true}]
    }

    function test_serviceUnavailable(data) {
        service.connectLibrary("fixture", data.foreign ? fixture.foreignPort : fixture.closedPort)
        compare(waitForSignal(failed)[0], "Joplin’s Web Clipper service did not answer on this port.")
        compare(started.count, 0)
        compare(fixture.foreignConnections, data.foreign ? 1 : 0)
        compare(fixture.requests.length, 0)

        failed.clear()
        const [folders, notes] = connectFixture()
        compare(folders[0].id, folderId)
        compare(notes.map(note => note.id), [noteId])
        compare(fixture.foreignConnections, data.foreign ? 1 : 0)
    }

    readonly property string missingDraftProblem:
        "The draft’s original note or notebook is missing from this Joplin library. Open the original profile in Joplin and try again."

    function test_reconnectGuardsKeepDraftTarget_data() {
        return [
            {tag: "different port", missing: "", problem: "Use the original Joplin port while this draft is open."},
            {tag: "missing notebook", missing: "notebook", problem: missingDraftProblem},
            {tag: "missing note", missing: "note", problem: missingDraftProblem}
        ]
    }

    function test_reconnectGuardsKeepDraftTarget(data) {
        connectFixture()
        const original = loadOriginal()
        const draftEdit = {body: "Draft kept through the refused reconnect"}

        if (data.missing) {
            // The other library answers to another token, so an accepted reconnect would replace the credentials.
            fixture.setToken("other-library")
            if (data.missing === "notebook")
                fixture.setNotebookList([{id: otherFolderId, title: "Unused notebook", parent_id: ""}])
            else {
                fixture.listStoredNote(false)
                fixture.setDetailReply(noteId, 404, '{"error":"Note not found"}')
            }
            service.connectLibrary("other-library", fixture.port, folderId, noteId)
        } else {
            service.connectLibrary("fixture", fixture.foreignPort, folderId, noteId)
        }
        compare(waitForSignal(failed)[0], data.problem)
        compare(started.count, 1)
        compare(fixture.foreignConnections, 0)
        compare(requests("PUT", notePath).length, 0)
        compare(fixture.storedNote().body, originalBody)

        // Restore the original library and token, then save the draft through the unchanged connection.
        fixture.setToken("fixture")
        fixture.setNotebookList([])
        fixture.listStoredNote(true)
        fixture.clearDetailReplies()
        failed.clear()
        service.saveNote(folderId, original, draftEdit)
        const note = waitForSignal(saved)[0]
        compare(note.id, noteId)
        compare(note.parent_id, folderId)
        compare(note.body, draftEdit.body)
        compare(requests("PUT", notePath).map(request => request.body), [draftEdit])
        compare(fixture.storedNote().body, draftEdit.body)
        compare(failed.count, 0)
    }

    function test_redirect_data() {
        return [{tag: "ping", path: "/ping"}, {tag: "library", path: "/folders"}]
    }

    function test_redirect(data) {
        fixture.redirect(data.path)
        service.connectLibrary("fixture", fixture.port)
        waitForSignal(failed)
        compare(started.count, 0)
        compare(requests("GET", data.path).length, 1)
        compare(fixture.unexpectedConnections, 0)
    }

    function test_create() {
        connectFixture()
        service.saveNote(folderId, {}, draft)
        const note = waitForSignal(saved)[0]
        verify(/^[a-f0-9]{32}$/.test(note.id))
        compare(note.parent_id, folderId)
        compare(note.title, draft.title)
        compare(note.body, draft.body)
        compare(requests("POST", "/notes").map(request => request.body.id), [note.id])
        compare(fixture.createdNoteCount, 1)
        compare(failed.count, 0)
    }

    function test_editPreservesUntouchedFields() {
        connectFixture()
        const original = loadOriginal()
        const title = "  Revised title\t "
        const body = " Changed line \r\n\tAnother line  \r\n"
        const edits = [{title: title}, {body: body}]

        service.saveNote(folderId, original, edits[0])
        const titleSaved = waitForSignal(saved)[0]
        compare(titleSaved.title, title)
        compare(titleSaved.body, originalBody)
        compare(fixture.storedNote().body, originalBody)
        for (const field in metadata)
            compare(fixture.storedNote()[field], metadata[field], field)

        saved.clear()
        service.saveNote(folderId, titleSaved, edits[1])
        const bodySaved = waitForSignal(saved)[0]
        compare(bodySaved.title, title)
        compare(bodySaved.body, body)
        compare(fixture.storedNote().title, title)
        for (const field in metadata)
            compare(fixture.storedNote()[field], metadata[field], field)
        compare(fixture.storedNote().id, noteId)
        compare(fixture.storedNote().parent_id, folderId)
        compare(requests("PUT", notePath).map(request => request.body), edits)
        compare(failed.count, 0)
    }

    // A newer version blocks the save as a conflict, and a reload reads that version (JOPL-0136).
    function test_newerVersionAtPreflight() {
        connectFixture()
        const original = loadOriginal()
        fixture.editStoredNote({body: "Changed in Joplin"})
        service.saveNote(folderId, original, {body: "Draft"})
        verify(/changed in Joplin.*Reload/i.test(waitForSignal(conflict)[0]))
        compare(failed.count, 0)
        compare(saved.count, 0)
        compare(requests("PUT", notePath).length, 0)
        compare(fixture.storedNote().body, "Changed in Joplin")

        opened.clear()
        const reloaded = loadDetail(noteId)
        compare(reloaded.body, "Changed in Joplin")
        compare(reloaded.updated_time, detailTime + 1)
        compare(requests("PUT", notePath).length, 0)

        service.saveNote(folderId, reloaded, {body: "Draft"})
        compare(waitForSignal(saved)[0].body, "Draft")
        compare(conflict.count, 1)
        compare(requests("PUT", notePath).length, 1)
    }

    function test_uncertainEdit_data() {
        const cases = []
        for (const reply of ["interrupted", "malformed", "mismatched", "summary"]) {
            cases.push({tag: reply + " uncommitted", reply: reply, committed: false})
            cases.push({tag: reply + " committed", reply: reply, committed: true})
        }
        return cases
    }

    function test_uncertainEdit(data) {
        connectFixture()
        const original = loadOriginal()
        const priorReads = requests("GET", notePath).length
        const title = "Maybe saved"
        fixture.setWriteReply(data.reply, data.committed)
        service.saveNote(folderId, original, {title: title})

        if (data.committed) {
            const note = waitForSignal(saved)[0]
            compare(note.title, title)
            compare(note.updated_time, detailTime + 1)
            compare(failed.count, 0)
        } else {
            verify(/did not confirm the save/i.test(waitForSignal(failed)[0]))
            compare(saved.count, 0)
        }
        const reads = requests("GET", notePath).slice(priorReads)
        compare(reads.length, 2)
        verify(reads[0].fields.split(",").includes("body"))
        verify(reads[1].fields.split(",").includes("body"))
        compare(requests("PUT", notePath).length, 1)
        compare(fixture.storedNote().title, data.committed ? title : originalTitle)
    }

    function test_retryLostCreate() {
        connectFixture()
        fixture.setWriteReply("interrupted", true)
        service.saveNote(folderId, {}, draft)

        verify(/did not confirm the new note/i.test(waitForSignal(failed)[0]))
        compare(saved.count, 0)
        const attempted = requests("POST", "/notes")
        compare(attempted.length, 1)
        const id = attempted[0].body.id
        verify(/^[a-f0-9]{32}$/.test(id))
        compare(requests("GET", "/notes/" + id).length, 0)

        failed.clear()
        service.saveNote(folderId, {}, draft)
        const note = waitForSignal(saved)[0]
        compare(note.id, id)
        compare(note.body, draft.body)
        compare(requests("GET", "/notes/" + id).length, 1)
        compare(requests("POST", "/notes").length, 1)
        compare(fixture.createdNoteCount, 1)
        compare(failed.count, 0)
    }

    function test_connectRejectsInvalidInput_data() {
        return [
            {tag: "port 0", token: "fixture", port: 0, problem: "Enter a Joplin port from 1 to 65535."},
            {tag: "port 65536", token: "fixture", port: 65536, problem: "Enter a Joplin port from 1 to 65535."},
            {tag: "negative port", token: "fixture", port: -1, problem: "Enter a Joplin port from 1 to 65535."},
            {tag: "empty token", token: "", port: -2, problem: "Enter the Web Clipper authorization token."},
            {tag: "blank token", token: " \t ", port: -2, problem: "Enter the Web Clipper authorization token."},
            {tag: "secret with bad port", token: "secret-token", port: 70000, problem: "Enter a Joplin port from 1 to 65535."}
        ]
    }

    function test_connectRejectsInvalidInput(data) {
        // -2 stands for the fixture port, which is only known at run time.
        service.connectLibrary(data.token, data.port === -2 ? fixture.port : data.port)
        compare(failed.count, 1)
        compare(failed.signalArguments[0][0], data.problem)
        if (data.token.trim())
            verify(!failed.signalArguments[0][0].includes(data.token.trim()))
        compare(started.count, 0)
        compare(fixture.requests.length, 0)
        compare(fixture.unexpectedConnections, 0)

        // A valid connect afterwards is the first traffic the fixture sees.
        failed.clear()
        connectFixture()
        compare(fixture.requests[0].path, "/ping")
        compare(requests("GET", "/ping").length, 1)
    }
}
