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

    // Move to Trash (issue #18): a library that cannot trash hides every trash item.
    function windowObject(name) {
        const found = Array.from(win.contentData).find(entry => entry?.objectName === name)
        verify(found, "Missing window object: " + name)
        return found
    }
    function menuItem(menu, name) {
        const found = Array.from({length: menu.count}, (_, index) => menu.itemAt(index)).find(entry => entry?.objectName === name)
        verify(found, "Missing menu item: " + name)
        return found
    }
    function syncItem(title, props) {
        return [title, ""].concat(Object.keys(props).map(key => key + ": " + props[key])).join("\n")
    }
    // Checks that no trash or Move… item shows for the open note and notebook.
    function verifyTrashHidden() {
        verify(!win.canTrash)
        verify(!control("toolbarOverflow").visible, "The toolbar has no Move to Trash")
        verify(!win.trashNoteFromKey(win.current), "Delete does not trash a note")
        verify(!win.trashNotebookFromKey(win.book), "Delete does not trash a notebook")
        win.chooseNoteMove(win.current)
        verify(!windowObject("moveNoteDialog").visible, "A note cannot move")
        // A menu item reads as visible only while its menu is open.
        const covers = windowObject("coverMenu")
        covers.show(win.book, control("readerScroll"), 0, 0)
        tryCompare(covers, "opened", true)
        verify(menuItem(covers, "changeCover").visible)
        verify(!menuItem(covers, "trashNotebookCover").visible)
        covers.close()
        tryCompare(covers, "visible", false)
        const tree = control("notebookTree")
        verify(!tree.canTrash)
        const notes = windowObject("noteMenu")
        if (notes.show(win.current, control("readerScroll"), 0, 0)) {
            tryCompare(notes, "opened", true)
            verify(menuItem(notes, "noteMenuOpenInJoplin").visible)
            verify(!menuItem(notes, "noteMenuTrash").visible)
            verify(!menuItem(notes, "noteMenuMove").visible, "Move… hides with Move to Trash")
            notes.close()
            tryCompare(notes, "visible", false)
        }
    }

    function test_readOnlySyncFolderHidesTrash() {
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: true, updatedTime: 1}, appMinVersion: "3.7.0"}))
        fixture.writeSyncFile(path, folderId + ".md", syncItem("Travel", {
            id: folderId, created_time: "2026-11-01T09:00:00.000Z", updated_time: "2026-11-01T09:00:00.000Z",
            encryption_applied: 0, parent_id: "", is_shared: 0, share_id: "", deleted_time: 0, type_: 2}))
        fixture.writeSyncFile(path, noteId + ".md", syncItem("Packing list", {
            id: noteId, parent_id: folderId, created_time: "2026-11-01T09:00:00.000Z", updated_time: "2026-11-02T09:00:00.000Z",
            is_conflict: 0, markup_language: 1, encryption_applied: 0, is_shared: 0, share_id: "", deleted_time: 0, type_: 1}))
        fixture.setSetting("Connection/syncFolder", path)
        win = faristol.createObject(test)
        verify(win)
        tryVerify(() => win.librarySource === "folder" && win.books.count > 0, 20000)
        verify(win.viewLibrary.syncFolderReadOnly)
        win.openNoteInNotebook(win.notes.get(noteId))
        tryVerify(() => win.current?.id === noteId && !win.pending, 10000)
        verifyTrashHidden()
        // The note menu still offers Open in Joplin.
        verify(windowObject("noteMenu").show(win.current, control("readerScroll"), 0, 0))
    }

    function test_sampleLibraryHidesTrash() {
        win = faristol.createObject(test, {fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        verify(win)
        const first = win.notes.rows()[0]
        win.openNoteInNotebook(first)
        tryVerify(() => win.current?.id === first.id && !win.pending)
        verifyTrashHidden()
        verify(!windowObject("noteMenu").show(win.current, control("readerScroll"), 0, 0), "No note action to show")
    }

    // The Web Clipper service moves notes to the Trash, but refuses notebooks, so the notebook
    // item stays shown and disabled with the reason. A note that cannot move says why too.
    function test_serviceTrashReasons() {
        openServiceNote({markup_language: 2})
        verify(win.canTrash)
        const covers = windowObject("coverMenu")
        covers.show(win.book, control("readerScroll"), 0, 0)
        tryCompare(covers, "opened", true)
        const cover = menuItem(covers, "trashNotebookCover")
        verify(cover.visible)
        verify(!cover.enabled)
        verify(cover.Accessible.description.startsWith("Joplin's Web Clipper service"), cover.Accessible.description)
        compare(cover.Controls.ToolTip.text, cover.Accessible.description)
        covers.close()
        tryCompare(covers, "visible", false)
        const tree = control("notebookTree")
        compare(tree.trashReason, cover.Accessible.description)
        verify(!win.trashNotebookFromKey(win.book))

        const reason = "Faristol moves only Markdown notes to the Trash. Move this note in Joplin."
        const notes = windowObject("noteMenu")
        const trash = menuItem(notes, "noteMenuTrash")
        verify(notes.show(win.current, control("readerScroll"), 0, 0))
        tryCompare(notes, "opened", true)
        verify(trash.visible)
        verify(!trash.enabled)
        compare(trash.Accessible.description, reason)
        compare(trash.Controls.ToolTip.text, reason)
        // Move… shows and is disabled with Move to Trash, with its own reason.
        const move = menuItem(notes, "noteMenuMove")
        const moveReason = "Faristol moves only Markdown notes. Move this note in Joplin."
        verify(move.visible)
        verify(!move.enabled)
        compare(move.Accessible.description, moveReason)
        compare(move.Controls.ToolTip.text, moveReason)
        notes.close()
        verify(control("toolbarOverflow").visible)
        verify(!win.trashNoteFromKey(win.current))
    }
}
