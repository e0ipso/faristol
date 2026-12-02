import QtTest

TestCase {
    id: test
    name: "LoopbackApi"

    // connectedtest.cpp exposes the harness objects as context properties.
    // Holding them here lets the tests reach them through the TestCase.
    // qmllint disable unqualified
    readonly property var service: harnessService
    readonly property var fixture: harnessFixture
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

    SignalSpy { id: library; target: test.service; signalName: "libraryReady" }
    SignalSpy { id: search; target: test.service; signalName: "searchLoadFinished" }
    SignalSpy { id: reconciled; target: test.service; signalName: "searchNotesReconciled" }
    SignalSpy { id: bodies; target: test.service; signalName: "searchBodiesReady" }
    SignalSpy { id: opened; target: test.service; signalName: "noteReady" }
    SignalSpy { id: saved; target: test.service; signalName: "saved" }
    SignalSpy { id: failed; target: test.service; signalName: "failed" }
    SignalSpy { id: conflict; target: test.service; signalName: "saveConflict" }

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
        for (const spy of [library, search, reconciled, bodies, opened, saved, failed, conflict])
            spy.clear()
    }

    function connectFixture() {
        service.connectLibrary("fixture", fixture.port)
        const rows = waitForSignal(library)
        waitForSignal(search)
        compare(failed.count, 0)
        return rows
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
        compare(notes.map(note => note.id), [noteId, otherNoteId])
        compare(notes[1].parent_id, otherFolderId)
        compare(notes[1].body, undefined)
        for (const path of ["/folders", "/notes"])
            compare(requests("GET", path).map(request => request.page), ["1", "2"])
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

    // Each batch maps a note ID to {body, markup_language}; this returns the bodies by ID.
    function searchedBodies() {
        const batches = Object.assign({}, ...bodies.signalArguments.map(args => args[0]))
        for (const id of Object.keys(batches)) {
            compare(batches[id].markup_language, 1, id)
            batches[id] = batches[id].body
        }
        return batches
    }

    function test_searchReconcilesMovedNote() {
        fixture.reset(fixture.storedNote(), {parent_id: otherFolderId, title: "Renamed"}, [], false)
        const [, notes] = connectFixture()
        compare(notes[0].parent_id, folderId)
        compare(search.signalArguments[0][0], true)
        compare(reconciled.count, 1)
        const [updated, removed] = reconciled.signalArguments[0]
        compare(removed, [])
        compare(updated.length, 1)
        compare(updated[0].id, noteId)
        compare(updated[0].parent_id, otherFolderId)
        compare(updated[0].title, "Renamed")
        compare(updated[0].updated_time, detailTime)
        compare(updated[0].body, undefined)
        compare(searchedBodies()[noteId], originalBody)
    }

    function test_searchDropsDeletedNote() {
        fixture.setSecondNote(Object.assign(fixture.storedNote(), {id: otherNoteId, title: "Deleted later"}))
        fixture.setDetailReply(otherNoteId, 404, '{"error":"Note not found"}')
        const [, notes] = connectFixture()
        compare(notes.map(note => note.id), [noteId, otherNoteId])
        compare(search.signalArguments[0][0], true)
        compare(reconciled.count, 1)
        compare(reconciled.signalArguments[0][0], [])
        compare(reconciled.signalArguments[0][1], [otherNoteId])
        compare(Object.keys(searchedBodies()), [noteId])
    }

    function test_searchRetriesFailedDetail_data() {
        return [
            {tag: "transient", status: 503, body: '{"error":"Temporary fixture failure"}'},
            {tag: "malformed", status: 200, body: "{"}
        ]
    }

    function test_searchRetriesFailedDetail(data) {
        fixture.setDetailReply(noteId, data.status, data.body)
        connectFixture()
        compare(search.signalArguments[0][0], false)
        compare(reconciled.count, 0)
        compare(bodies.count, 0)

        search.clear()
        service.retrySearchLoad()
        compare(waitForSignal(search)[0], false)
        compare(reconciled.count, 0)

        fixture.clearDetailReplies()
        search.clear()
        service.retrySearchLoad()
        compare(waitForSignal(search)[0], true)
        compare(reconciled.count, 0)
        compare(searchedBodies()[noteId], originalBody)
    }

    function test_rejectedToken() {
        service.connectLibrary("rejected", fixture.port)
        verify(/rejected.*token/i.test(waitForSignal(failed)[0]))
        compare(library.count, 0)
        compare(requests("GET", "/folders").length, 1)
        compare(requests("GET", "/notes").length, 0)
    }

    function test_serviceUnavailable_data() {
        return [{tag: "closed port", foreign: false}, {tag: "not Joplin", foreign: true}]
    }

    function test_serviceUnavailable(data) {
        service.connectLibrary("fixture", data.foreign ? fixture.foreignPort : fixture.closedPort)
        compare(waitForSignal(failed)[0], "Joplin’s Web Clipper service did not answer on this port.")
        compare(library.count, 0)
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
            else
                fixture.listStoredNote(false)
            service.connectLibrary("other-library", fixture.port, folderId, noteId)
        } else {
            service.connectLibrary("fixture", fixture.foreignPort, folderId, noteId)
        }
        compare(waitForSignal(failed)[0], data.problem)
        compare(library.count, 1)
        compare(fixture.foreignConnections, 0)
        compare(requests("PUT", notePath).length, 0)
        compare(fixture.storedNote().body, originalBody)

        // Restore the original library and token, then save the draft through the unchanged connection.
        fixture.setToken("fixture")
        fixture.setNotebookList([])
        fixture.listStoredNote(true)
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
        compare(library.count, 0)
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
        verify(!reads[0].fields.split(",").includes("body"))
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
        compare(library.count, 0)
        compare(fixture.requests.length, 0)
        compare(fixture.unexpectedConnections, 0)

        // A valid connect afterwards is the first traffic the fixture sees.
        failed.clear()
        connectFixture()
        compare(fixture.requests[0].path, "/ping")
        compare(requests("GET", "/ping").length, 1)
    }
}
