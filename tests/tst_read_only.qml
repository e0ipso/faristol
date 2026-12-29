import QtQuick
import QtQuick.Controls as Controls
import QtTest
import com.canpicasoft.faristol.library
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
    // Reads the clipboard: a paste here inserts what the clipboard holds.
    TextEdit { id: pasteTarget; visible: false }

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
        const list = control("sidebarList")
        let row
        tryVerify(() => !!(row = list.itemAtIndex(win.sidebarIndex(noteId))?.item))
        compare(row.Accessible.description, "Note")
        verify(!findChild(row, "noteRowStatus").visible, "An editable note has no status icon")
        // The default order is by update time, so the row shows the date after the title.
        compare(findChild(row, "noteRowDate").text, "Updated " + Qt.formatDate(new Date(1711972800000), "d MMM yyyy"))
        const edit = control("editNoteAction")
        verify(edit.enabled)
        verify(edit.Controls.ToolTip.text.startsWith("Edit note"), edit.Controls.ToolTip.text)
    }

    // A note row marks a note that Faristol cannot edit before it opens: an icon with a tooltip,
    // and the same status for assistive technology.
    function test_noteRowsMarkNotesThatCannotBeEdited_data() {
        return [
            {tag: "conflict", fields: {is_conflict: 1}, text: "Conflict copy"},
            {tag: "locked", fields: {encryption_applied: 1}, text: "Encrypted or locked"},
            {tag: "shared", fields: {share_id: "share-1"}, text: "Shared"},
            {tag: "html", fields: {markup_language: 2}, text: "Not Markdown"}
        ]
    }
    function test_noteRowsMarkNotesThatCannotBeEdited(data) {
        const marked = Object.assign({id: "marked-sample", parent_id: "foss", title: "Marked note", body: "Body",
                                      updated_time: 1716897780000, markup_language: 1}, data.fields)
        win = faristol.createObject(test, {fixtureBooks: Sample.books, fixtureNotes: [marked].concat(Sample.notes())})
        verify(win)
        win.openBook(win.bookById("foss"))
        tryVerify(() => win.book?.id === "foss" && !win.pending)
        const list = control("sidebarList")
        const index = win.sidebarIndex("marked-sample")
        verify(index >= 0)
        list.positionViewAtIndex(index, ListView.Contain)
        let row
        tryVerify(() => !!(row = list.itemAtIndex(index)?.item))
        compare(row.Accessible.description, "Note, " + data.text)
        const status = findChild(row, "noteRowStatus")
        verify(status.visible, "The row shows the status icon")
        compare(status.Controls.ToolTip.text, data.text)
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
    function menuItems(menu) {
        return Array.from({length: menu.count}, (_, index) => menu.itemAt(index))
    }
    // A separator shows only between two shown items: never first, last or next to another one.
    // A menu item reads as visible only while its menu is open.
    function verifySeparators(menu) {
        const shown = menuItems(menu).filter(item => item?.visible)
        const names = shown.map(item => item instanceof Controls.MenuSeparator ? "|" : item.objectName).join(" ")
        shown.forEach((item, index) => {
            if (item instanceof Controls.MenuSeparator)
                verify(index > 0 && index < shown.length - 1 && !(shown[index + 1] instanceof Controls.MenuSeparator), names)
        })
    }
    // Opens the toolbar More actions menu for the open note.
    function openToolbarMenu() {
        const overflow = control("toolbarOverflow")
        verify(overflow.visible, "More actions shows for the open note")
        const menu = findChild(overflow, "toolbarOverflowMenu")
        verify(menu, "Missing menu: toolbarOverflowMenu")
        overflow.clicked()
        tryCompare(menu, "opened", true)
        return menu
    }
    function openNoteMenu() {
        const menu = windowObject("noteMenu")
        verify(menu.show(win.current, control("readerScroll"), 0, 0), "The note menu opens for the note actions")
        tryCompare(menu, "opened", true)
        return menu
    }
    function closeMenu(menu) {
        menu.close()
        tryCompare(menu, "visible", false)
    }
    // Checks that no trash or Move… item shows for the open note and notebook. More actions and
    // the note menu still open for the actions that change nothing.
    function verifyTrashHidden() {
        verify(!win.canTrash)
        verify(!win.trashNoteFromKey(win.current), "Delete does not trash a note")
        verify(!win.trashNotebookFromKey(win.book), "Delete does not trash a notebook")
        win.chooseNoteMove(win.current)
        verify(!windowObject("moveNoteDialog").visible, "A note cannot move")
        const covers = windowObject("coverMenu")
        covers.show(win.book, control("readerScroll"), 0, 0)
        tryCompare(covers, "opened", true)
        verify(menuItem(covers, "changeCover").visible)
        verify(!menuItem(covers, "trashNotebookCover").visible)
        verify(!menuItem(covers, "moveNotebookCover").visible, "Move… hides with Move Notebook to Trash…")
        closeMenu(covers)
        const tree = control("notebookTree")
        verify(!tree.canTrash)
        const treeMenu = openTreeMenu(win.book.id)
        verify(!menuItem(treeMenu, "treeTrashNotebook").visible)
        verify(!menuItem(treeMenu, "treeMoveNotebook").visible, "The tree hides Move… with Move to Trash…")
        closeMenu(treeMenu)
        verify(!win.moveNotebook(win.book, ""), "A notebook cannot move")
        const toolbar = openToolbarMenu()
        verify(!menuItem(toolbar, "toolbarMoveNote").visible, "The toolbar has no Move…")
        verify(!menuItem(toolbar, "toolbarTrashNote").visible, "The toolbar has no Move to Trash")
        verify(menuItem(toolbar, "toolbarShowInFileManager").visible)
        verify(menuItem(toolbar, "toolbarExportMarkdown").visible)
        verifySeparators(toolbar)
        closeMenu(toolbar)
        const notes = openNoteMenu()
        compare(menuItem(notes, "noteMenuOpenInJoplin").visible, win.canOpenInJoplin)
        verify(!menuItem(notes, "noteMenuTrash").visible)
        verify(!menuItem(notes, "noteMenuMove").visible, "Move… hides with Move to Trash")
        verify(menuItem(notes, "noteMenuShowInFileManager").visible)
        verify(menuItem(notes, "noteMenuExportMarkdown").visible)
        verifySeparators(notes)
        closeMenu(notes)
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
        tryVerify(() => win.librarySource === LibrarySource.Folder && win.books.count > 0, 20000)
        verify(win.viewLibrary.syncFolderReadOnly)
        win.openNoteInNotebook(win.notes.get(noteId))
        tryVerify(() => win.current?.id === noteId && !win.pending, 10000)
        // The note menu still offers Open in Joplin.
        verify(win.canOpenInJoplin)
        verifyTrashHidden()
        // A read-only folder still shows and exports its notes.
        const notes = openNoteMenu()
        verify(menuItem(notes, "noteMenuShowInFileManager").enabled)
        verify(menuItem(notes, "noteMenuExportMarkdown").enabled)
        closeMenu(notes)
        // The tree menu opens for Copy Notebook ID alone, which changes nothing (issue #93).
        const tree = openTreeMenu(folderId)
        compare(menuItems(tree).filter(item => item?.visible).map(item => item.objectName), ["treeCopyNotebookId"])
        verifyCopyId(tree, "treeCopyNotebookId", folderId, "Copied the notebook ID of “" + win.label(win.book) + "”")
    }

    function test_sampleLibraryHidesTrash() {
        win = faristol.createObject(test, {fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        verify(win)
        const first = win.notes.rows()[0]
        win.openNoteInNotebook(first)
        tryVerify(() => win.current?.id === first.id && !win.pending)
        verify(!win.canOpenInJoplin)
        verifyTrashHidden()
    }

    // Right-clicks the sidebar tree row of the notebook `notebookId` and returns its open menu.
    function openTreeMenu(notebookId) {
        const tree = control("notebookTree")
        const list = control("notebookTreeList")
        tryVerify(() => tree.visibleRows.some(row => row.id === notebookId))
        const index = tree.visibleRows.findIndex(row => row.id === notebookId)
        tryVerify(() => !!list.itemAtIndex(index))
        const entry = findChild(list.itemAtIndex(index), "notebookTreeEntry")
        verify(waitForPolish(win))
        mouseClick(entry, entry.width / 2, entry.height / 2, Qt.RightButton)
        let item
        tryVerify(() => !!(item = findChild(overlayOf(win.contentItem), "treeCopyNotebookId")))
        const menu = item.menu
        tryCompare(menu, "opened", true)
        compare(menu.notebookId, notebookId)
        return menu
    }
    function overlayOf(content: Item): Item {
        return content.Controls.Overlay.overlay
    }
    // The text that a paste would insert now.
    function clipboardText() {
        pasteTarget.clear()
        pasteTarget.paste()
        return pasteTarget.text
    }
    // Triggers the Copy ID item `name` of the open `menu`, then checks that the clipboard holds
    // `id` alone and that the status message names `title`.
    function verifyCopyId(menu, name, id, message) {
        const item = menuItem(menu, name)
        verify(item.visible && item.enabled, name)
        item.click()
        tryCompare(menu, "visible", false)
        // The tree menu sends its request after it closes.
        tryVerify(() => clipboardText() === id, 5000, clipboardText())
        tryCompare(win, "trashNotice", {text: message, spoken: message, undoable: false})
        tryCompare(control("trashUndo"), "visible", true)
    }

    // Copy Note ID and Copy Notebook ID (issue #93) put the bare ID on the clipboard from every
    // menu that acts on one note or notebook, also in a library that Faristol cannot change.
    function test_copyIds() {
        win = faristol.createObject(test, {fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        verify(win)
        const note = win.notes.rows()[0]
        win.openNoteInNotebook(note)
        tryVerify(() => win.current?.id === note.id && !win.pending)
        const noteMessage = "Copied the note ID of “" + (note.title || "Untitled note") + "”"
        const bookMessage = "Copied the notebook ID of “" + win.label(win.book) + "”"

        const toolbar = openToolbarMenu()
        verifySeparators(toolbar)
        verifyCopyId(toolbar, "toolbarCopyNoteId", note.id, noteMessage)

        const notes = openNoteMenu()
        verifySeparators(notes)
        verifyCopyId(notes, "noteMenuCopyId", note.id, noteMessage)

        const covers = windowObject("coverMenu")
        covers.show(win.book, control("readerScroll"), 0, 0)
        tryCompare(covers, "opened", true)
        verifySeparators(covers)
        verifyCopyId(covers, "copyNotebookIdCover", win.book.id, bookMessage)

        const tree = openTreeMenu(win.book.id)
        verifySeparators(tree)
        verifyCopyId(tree, "treeCopyNotebookId", win.book.id, bookMessage)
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
        // The service moves notebooks to other notebooks, so Move… does not take the Trash reason.
        const moveCover = menuItem(covers, "moveNotebookCover")
        verify(moveCover.visible && moveCover.enabled, moveCover.Accessible.description)
        covers.close()
        tryCompare(covers, "visible", false)
        const tree = control("notebookTree")
        compare(tree.trashReason, cover.Accessible.description)
        const treeMenu = openTreeMenu(win.book.id)
        const treeTrash = menuItem(treeMenu, "treeTrashNotebook"), treeMove = menuItem(treeMenu, "treeMoveNotebook")
        verify(treeTrash.visible && !treeTrash.enabled)
        verify(treeMove.visible && treeMove.enabled, treeMove.Accessible.description)
        closeMenu(treeMenu)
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
        // The service keeps notes in Joplin's database, and an HTML note is not Markdown.
        const file = menuItem(notes, "noteMenuShowInFileManager")
        verify(file.visible)
        verify(!file.enabled)
        compare(file.Accessible.description, "Joplin keeps the notes of its Web Clipper service in its database, not in files.")
        compare(file.Controls.ToolTip.text, file.Accessible.description)
        const exporter = menuItem(notes, "noteMenuExportMarkdown")
        verify(exporter.visible)
        verify(!exporter.enabled)
        compare(exporter.Accessible.description, "Faristol exports only Markdown notes.")
        verifySeparators(notes)
        notes.close()
        verify(control("toolbarOverflow").visible)
        verify(!win.trashNoteFromKey(win.current))
    }
}
