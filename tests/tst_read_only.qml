import QtQuick
import QtQuick.Controls as Controls
import QtTest
import "../src" as Faristol
import "../src/Sample.js" as Sample

// A note that Faristol cannot edit says why, and offers Open in Joplin where the handoff works (JOPL-0137).
TestCase {
    id: test
    name: "ReadOnly"
    when: windowShown

    // connectedtest.cpp exposes the harness objects as context properties.
    // qmllint disable unqualified
    readonly property var service: harnessService
    readonly property var fixture: harnessFixture
    // qmllint enable unqualified

    property var win
    readonly property string noteId: "11111111111111111111111111111111"
    readonly property string folderId: "22222222222222222222222222222222"

    Component { id: faristol; Faristol.Main {} }

    function init() {
        fixture.clearSettings()
        fixture.handoff = ""
    }

    function cleanup() {
        if (win) {
            win.destroy()
            win = null
        }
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

    // Opens the fixture service's only note with these field overrides.
    function openServiceNote(overrides) {
        fixture.reset({
            id: noteId, parent_id: folderId, title: "Known title", body: "Body",
            updated_time: 1711972800000, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        }, overrides, [], false)
        win = faristol.createObject(test)
        verify(win)
        service.connectLibrary("fixture", fixture.port)
        tryCompare(win, "serviceLibrary", true)
        win.openBook(win.books.rows().find(book => book.id === folderId))
        tryVerify(() => !win.pending && win.current?.id === noteId)
    }

    function test_serviceReasons_data() {
        return [
            {tag: "html", overrides: {markup_language: 2}, reason: "html",
             text: "This is an HTML note. Faristol edits Markdown notes only."},
            {tag: "shared", overrides: {share_id: "share-1"}, reason: "shared",
             text: "This note is shared. Faristol does not edit shared notes."},
            {tag: "trash", overrides: {deleted_time: 1711972900000}, reason: "trash",
             text: "This note is in the trash. Restore it in Joplin to edit it."},
            {tag: "encrypted", overrides: {encryption_applied: 1}, reason: "encrypted",
             text: "This note is encrypted or locked, so Faristol cannot show or edit it."},
            {tag: "locked", overrides: {is_locked: 1}, reason: "encrypted",
             text: "This note is encrypted or locked, so Faristol cannot show or edit it."}
        ]
    }

    function test_serviceReasons(data) {
        openServiceNote(data.overrides)
        compare(win.current.read_only_reason, data.reason)
        verify(!win.canEdit)
        compare(win.readOnlyText, data.text)

        const notice = control("readOnlyNotice")
        verify(notice.visible)
        compare(notice.text, data.text)
        const action = notice.actions[0]
        compare(action.text, "Open in Joplin")
        verify(action.visible, "The service offers the Joplin handoff")
        action.trigger()
        compare(fixture.handoff, "joplin://x-callback-url/openNote?id=" + noteId)

        const edit = control("editNoteAction")
        verify(edit.visible)
        verify(!edit.enabled)
        compare(edit.Controls.ToolTip.text, data.text)
        compare(edit.Accessible.description, data.text)
    }

    function test_editableNoteHasNoNotice() {
        openServiceNote({})
        compare(win.current.read_only_reason, "")
        verify(win.canEdit)
        compare(win.readOnlyText, "")
        verify(!control("readOnlyNotice").visible)
        const edit = control("editNoteAction")
        verify(edit.enabled)
        verify(edit.Controls.ToolTip.text.startsWith("Edit note"), edit.Controls.ToolTip.text)
    }

    function test_sampleLibraryHasNoHandoff() {
        const html = {id: "html-sample", parent_id: "foss", title: "Clipped page", body: "<p>Ferry</p>",
                      updated_time: 1716897780000, markup_language: 2}
        win = faristol.createObject(test, {fixtureBooks: Sample.books, fixtureNotes: [html].concat(Sample.notes())})
        verify(win)
        win.openNoteInNotebook(win.notes.rows().find(note => note.id === "html-sample"))
        tryVerify(() => win.current?.id === "html-sample")
        compare(win.current.read_only_reason, "html")
        const notice = control("readOnlyNotice")
        verify(notice.visible)
        compare(notice.text, "This is an HTML note. Faristol edits Markdown notes only.")
        verify(!notice.actions[0].visible, "The sample library has no Joplin handoff")
    }
}
