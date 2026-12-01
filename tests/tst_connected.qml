import QtQuick
import QtTest
import "../src" as Folio

TestCase {
    id: test
    name: "ConnectedReader"
    when: windowShown

    property var win
    readonly property string noteId: "11111111111111111111111111111111"
    readonly property string folderId: "22222222222222222222222222222222"
    readonly property double detailTime: 1711972800000

    Component { id: folio; Folio.Main {} }

    function cleanup() {
        win.destroy()
    }

    function resetFixture(body, overrides = {}, omitted = [], forbidden = false) {
        fixture.reset({
            id: noteId, parent_id: folderId, title: "Known title", body: body,
            updated_time: detailTime, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        }, overrides, omitted, forbidden)
    }

    function connectFixture() {
        win = folio.createObject(test)
        verify(win)
        service.connectLibrary("fixture", fixture.port)
        tryCompare(win, "online", true)
    }

    function open(body, overrides = {}, omitted = [], forbidden = false) {
        resetFixture(body, overrides, omitted, forbidden)
        connectFixture()
        win.openBook(win.books.find(book => book.id === folderId))
        tryCompare(win, "pending", false)
        compare(win.current.id, noteId)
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

    function findVisibleText(item, text) {
        return findVisibleItem(item, child => child.text === text)
    }

    function clickVisibleText(text, propertyName = "text") {
        let item
        tryVerify(() => !!(item = findVisibleItem(win.contentItem, child =>
            child[propertyName] === text)), 5000, text)
        verify(waitForPolish(win), text)
        mouseClick(item)
    }

    function checkHandoff() {
        const handoff = findChild(win.contentItem, "noteHandoff")
        verify(handoff.visible)
        handoff.clicked()
        compare(fixture.handoff, "joplin://x-callback-url/openNote?id=" + noteId)
    }

    function editAndSave(body) {
        verify(win.canEdit)
        win.edit(false)
        verify(win.editing)
        findChild(win.contentItem, "draftBody").text = body
        win.save()
        tryCompare(win, "editing", false)
        compare(win.current.body, body)
        compare(fixture.lastWrite.body, body)
        compare(win.current.updated_time, detailTime + 1)
    }

    function test_detailsAndPreflight() {
        open("**Fixture Markdown**")
        compare(win.current.updated_time, detailTime)
        compare(findChild(win.contentItem, "noteDate").text, Qt.formatDate(new Date(detailTime), "d MMMM yyyy"))
        tryVerify(() => !!findChild(win.contentItem, "noteBody"))
        const reader = findChild(win.contentItem, "noteBody")
        reader.selectAll()
        compare(reader.selectedText, "Fixture Markdown")
        editAndSave("Edited Markdown")
    }

    function test_emptyBody() {
        open("")
        compare(win.current.body, "")
        editAndSave("Added to an empty note")
    }

    function visibleArtwork(title) {
        let jacket
        tryVerify(() => !!(jacket = findVisibleItem(win.contentItem, item =>
            item instanceof Folio.Jacket && !!findVisibleText(item.parent, title))), 5000, title)
        return [jacket.motif, String(jacket.paper), String(jacket.ink), String(jacket.spot)]
    }

    function test_notebookArtworkFollowsId() {
        const title = "Fixture notebook"
        const renamed = "Zebra notebook"
        resetFixture("Notebook content")
        connectFixture()

        compare(win.books[0].id, folderId)
        const artwork = visibleArtwork(title)
        verify(artwork[0] !== visibleArtwork("Unused notebook")[0])
        clickVisibleText(title)
        tryCompare(win, "pending", false)
        compare(win.book.id, folderId)
        verify(!win.onShelf)
        compare(visibleArtwork(title), artwork)

        fixture.renameNotebook(renamed)
        service.connectLibrary("fixture", fixture.port)
        tryVerify(() => win.onShelf && win.books[1]?.title === renamed)
        compare(win.books[1].id, folderId)
        compare(visibleArtwork(renamed), artwork)
        clickVisibleText(renamed)
        tryCompare(win, "pending", false)
        compare(win.book.id, folderId)
        verify(!win.onShelf)
        compare(visibleArtwork(renamed), artwork)
    }

    function test_resumeUsesLastReadNote() {
        const newerId = "44444444444444444444444444444444"
        const olderBody = "Text of the older note"
        resetFixture(olderBody)
        fixture.setSecondNote({
            id: newerId, parent_id: folderId, title: "Newer note", body: "Text of the newer note",
            updated_time: detailTime + 1, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        })
        connectFixture()

        compare(win.notes.map(note => note.id), [newerId, noteId])
        compare(win.resumeNote, null)
        verify(!findVisibleItem(win.contentItem, item => item.resumeLabel !== undefined))

        clickVisibleText("Fixture notebook")
        tryCompare(win, "pending", false)
        compare(win.current.id, newerId)
        clickVisibleText("Known title")
        tryCompare(win, "pending", false)
        compare(win.current.id, noteId)
        clickVisibleText("Library", "parentLabel")
        tryCompare(win, "onShelf", true)
        clickVisibleText("Resume · Known title", "resumeLabel")
        tryCompare(win, "pending", false)
        compare(win.book.id, folderId)
        compare(win.current.id, noteId)
        compare(win.current.body, olderBody)
    }

    function test_noteOpenRetry() {
        const body = "Recovered fixture content"
        resetFixture(body, {}, [], true)
        connectFixture()
        clickVisibleText("Fixture notebook")

        const retry = findChild(win.contentItem, "noteOpenRetry")
        tryCompare(retry, "activeFocus", true)
        verify(findVisibleText(retry.parent, "Known title"))
        verify(!findVisibleText(retry.parent, "Empty notebook"))
        verify(!findVisibleText(retry.parent, "Write the first note"))

        resetFixture(body)
        keyClick(Qt.Key_Space)
        tryCompare(retry, "visible", false)
        tryVerify(() => !!findChild(win.contentItem, "noteBody")?.visible)
        const reader = findChild(win.contentItem, "noteBody")
        reader.selectAll()
        compare(reader.selectedText, body)

        clickVisibleText("Library")
        tryCompare(win, "onShelf", true)
        resetFixture(body, {}, [], true)
        clickVisibleText("Fixture notebook")
        tryCompare(retry, "visible", true)
        clickVisibleText("Library")
        tryCompare(win, "onShelf", true)
        verify(!retry.visible)
        verify(!win.noteOpenFailed)

        clickVisibleText("Unused notebook")
        verify(findVisibleText(retry.parent, "Empty notebook"))
        clickVisibleText("Write the first note")
        tryCompare(findChild(win.contentItem, "draftTitle"), "visible", true)
    }

    function test_invalid_data() {
        const cases = [{tag: "wrong ID", field: "id", value: folderId}]
        const fields = {
            id: 1, parent_id: 1, title: false, body: {}, updated_time: "1711972800000",
            markup_language: "1", encryption_applied: false, is_locked: "0", deleted_time: 0.1, share_id: 1
        }
        for (const field in fields) {
            cases.push({tag: "missing " + field, field: field, missing: true})
            cases.push({tag: "wrong type " + field, field: field, value: fields[field]})
        }
        return cases
    }

    function test_invalid(data) {
        const overrides = data.missing ? {} : {[data.field]: data.value}
        open("Must not be shown", overrides, data.missing ? [data.field] : [])
        compare(win.current.title, "Known title")
        verify(!!win.problem)
        verify(!win.canEdit)
        compare(win.current.body, undefined)
        checkHandoff()
    }

    function test_restricted_data() {
        return [
            {tag: "locked body refused", overrides: {is_locked: 1}, forbidden: true, hidden: true},
            {tag: "locked body returned", overrides: {is_locked: 1}, hidden: true},
            {tag: "encrypted", overrides: {encryption_applied: 1}, hidden: true},
            {tag: "unsupported markup", overrides: {markup_language: 3}, hidden: true},
            {tag: "HTML", overrides: {markup_language: 2}, hidden: false},
            {tag: "shared", overrides: {share_id: "shared-notebook"}, hidden: false},
            {tag: "deleted", overrides: {deleted_time: detailTime}, hidden: false}
        ]
    }

    function test_restricted(data) {
        open("Fixture content", data.overrides, [], !!data.forbidden)
        verify(!win.canEdit)
        compare(win.current.body, data.hidden ? undefined : "Fixture content")
        win.edit(false)
        verify(!win.editing)
        checkHandoff()
    }
}
