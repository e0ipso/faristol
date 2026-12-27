import QtQuick
import QtQuick.Controls as Controls
import QtTest
import com.canpicasoft.faristol.library
import "../src" as Faristol

// Show in File Manager and Export as Markdown… (issue #45) in the note menu and the toolbar More
// actions menu, for a read-only sync folder, the Scratchpad and the Web Clipper service. The
// fixture records Show in File Manager requests, so no test starts the desktop file manager.
// Exports go to disposable folders of the fixture, through the dialog's accepted() signal: the
// tests never accept the dialog itself, which can write to the real documents folder.
TestCase {
    id: test
    name: "NoteActions"
    when: windowShown

    // qmllint disable unqualified
    readonly property var lib: library
    readonly property var service: harnessService
    readonly property var fixture: harnessFixture
    readonly property var scratchFixture: harnessScratchpad
    // qmllint enable unqualified

    property var win
    Component { id: faristol; Faristol.Main {} }

    readonly property string travel: "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
    readonly property string packing: "0123456789abcdef0123456789abcdef"
    readonly property string tickets: "2123456789abcdef0123456789abcdef"
    readonly property string locked: "4123456789abcdef0123456789abcdef"
    // A body with an attachment link and trailing white space, which the export keeps as it is.
    readonly property string packingBody: "Passport  \n\n![](:/0123456789abcdef0123456789abcdee)\n\n- [ ] Charger"
    readonly property string encrypted: "This note is encrypted or locked, so Faristol cannot show or edit it."

    // Set by a test that writes Scratchpad notes, so cleanup removes them.
    property bool usedScratchpad: false

    function init() {
        // Before any window opens, so no Show in File Manager reaches the desktop.
        fixture.recordFileManagerRequests(lib)
    }

    function cleanup() {
        if (win)
            win.destroy()
        win = null
        wait(0)
        fixture.clearSettings()
        if (usedScratchpad)
            verify(scratchFixture.restartScratchpadFixture(true))
        usedScratchpad = false
    }

    function item(title, body, props) {
        const lines = [title, ""]
        if (body)
            lines.push(body, "")
        for (const key of Object.keys(props))
            lines.push(key + ": " + props[key])
        return lines.join("\n")
    }
    function note(id, title, body, extra) {
        return item(title, body, Object.assign({
            id: id, parent_id: travel, created_time: "2026-11-01T09:00:00.000Z", updated_time: "2026-11-02T09:00:00.000Z",
            is_conflict: 0, markup_language: 1, encryption_applied: 0, is_shared: 0, share_id: "", deleted_time: 0, type_: 1
        }, extra ?? {}))
    }
    // A sync folder with Travel and three notes. With `readOnly`, the folder uses end-to-end
    // encryption, so Faristol opens it read-only.
    function folder(readOnly) {
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: readOnly, updatedTime: readOnly ? 1 : 0}, appMinVersion: "3.7.0"}))
        fixture.writeSyncFile(path, travel + ".md", item("Travel", "", {
            id: travel, created_time: "2026-11-01T09:00:00.000Z", updated_time: "2026-11-01T09:00:00.000Z",
            encryption_applied: 0, parent_id: "", is_shared: 0, share_id: "", deleted_time: 0, type_: 2}))
        fixture.writeSyncFile(path, packing + ".md", note(packing, "Packing: list", packingBody))
        fixture.writeSyncFile(path, tickets + ".md", note(tickets, "Tickets", "Train"))
        fixture.writeSyncFile(path, locked + ".md", note(locked, "Secret", "", {encryption_applied: 1}))
        return path
    }
    function openWindow(path) {
        fixture.setSetting("Connection/syncFolder", path)
        win = faristol.createObject(test)
        verify(win)
        win.requestActivate()
        tryCompare(win, "active", true)
        tryVerify(() => win.books.count > 0 && win.notes.has(packing), 20000)
        compare(win.librarySource, LibrarySource.Folder)
    }
    function openNote(id) {
        win.openNoteInNotebook(win.notes.get(id))
        tryVerify(() => win.current?.id === id && !win.pending && win.current.body !== undefined, 10000)
    }
    function control(name) {
        const found = findChild(win.contentItem, name)
        verify(found, "Missing control: " + name)
        return found
    }
    function windowObject(name) {
        const found = Array.from(win.contentData).find(entry => entry?.objectName === name)
        verify(found, "Missing window object: " + name)
        return found
    }
    // A menu item reads as visible only while its menu is open.
    function menuItem(menu, name) {
        const found = Array.from({length: menu.count}, (_, index) => menu.itemAt(index)).find(entry => entry?.objectName === name)
        verify(found, "Missing menu item: " + name)
        return found
    }
    function openToolbarMenu() {
        const overflow = control("toolbarOverflow")
        verify(overflow.visible, "More actions shows for the open note")
        const menu = findChild(overflow, "toolbarOverflowMenu")
        verify(menu, "Missing menu: toolbarOverflowMenu")
        overflow.clicked()
        tryCompare(menu, "opened", true)
        return menu
    }
    function openNoteMenu(target) {
        const menu = windowObject("noteMenu")
        verify(menu.show(target, control("readerScroll"), 0, 0), "The note menu opens for " + target.id)
        tryCompare(menu, "opened", true)
        return menu
    }
    function closeMenu(menu) {
        menu.close()
        tryCompare(menu, "visible", false)
    }
    function clickMenuItem(menu, entry) {
        verify(entry.visible && entry.enabled, entry.objectName)
        verify(waitForPolish(win))
        mouseClick(entry)
        tryCompare(menu, "visible", false)
    }
    // Moves the menu's keyboard highlight to `entry` with the arrow keys and triggers it.
    function chooseWithKeys(menu, entry) {
        for (let step = 0; step <= menu.count && menu.itemAt(menu.currentIndex) !== entry; ++step)
            keyClick(Qt.Key_Down)
        compare(menu.itemAt(menu.currentIndex), entry, entry.objectName + " is reachable with the arrow keys")
        keyClick(Qt.Key_Return)
        tryCompare(menu, "visible", false)
    }
    function focusSidebarNote(id) {
        const index = win.sidebarIndex(id)
        verify(index >= 0, id)
        tryVerify(() => win.focusSidebarRow(index))
        const row = control("sidebarList").itemAtIndex(index).item
        tryCompare(row, "activeFocus", true)
        return row
    }
    // Checks the visibility of the note actions in an open menu. `prefix` is "noteMenu" or
    // "toolbar"; Move… and Move to Trash show only where notes can move to the Trash.
    function verifyActions(menu, prefix, canTrash) {
        verify(menuItem(menu, prefix + "ShowInFileManager").visible, prefix + " shows Show in File Manager")
        verify(menuItem(menu, prefix + "ExportMarkdown").visible, prefix + " shows Export as Markdown…")
        const move = prefix === "toolbar" ? "toolbarMoveNote" : "noteMenuMove"
        const trash = prefix === "toolbar" ? "toolbarTrashNote" : "noteMenuTrash"
        compare(menuItem(menu, move).visible, canTrash, move)
        compare(menuItem(menu, trash).visible, canTrash, trash)
    }
    // Exports through the open save dialog to `name` in the disposable folder `out`, and returns
    // the file's text. The dialog closes with reject(), so it writes nothing itself.
    function exportTo(out, name) {
        const dialog = windowObject("exportMarkdownDialog")
        tryCompare(dialog, "visible", true)
        dialog.selectedFile = "file://" + out + "/" + name
        dialog.accepted()
        dialog.reject()
        tryCompare(dialog, "visible", false)
        // The dialog is a separate window. On the offscreen platform no window manager gives
        // the activation back to the main window when it closes, so the test does.
        win.requestActivate()
        tryVerify(() => !!win.activeFocusItem)
        return fixture.readSyncFile(out, name)
    }
    function verifyExportNotice(title) {
        const notice = control("trashUndo")
        tryVerify(() => notice.visible)
        compare(notice.text, "Exported “" + title + "” as Markdown")
        compare(notice.Accessible.name, notice.text)
    }

    // A read-only sync folder shows both actions in both menus and hides Move… and Move to Trash.
    // Show in File Manager passes the note's file. Export writes the saved body from the reader
    // and, through the Menu key on a sidebar row, from a note that is not open. An encrypted note
    // keeps Export disabled with its reason.
    function test_readOnlyFolder() {
        const path = folder(true)
        const out = fixture.makeSyncFolder("")
        openWindow(path)
        verify(win.viewLibrary.syncFolderReadOnly)
        verify(!win.canTrash)
        win.openBook(win.bookById(travel))
        tryVerify(() => win.book?.id === travel && !win.pending && !win.notebookSidebarDeferred)
        openNote(packing)

        const toolbar = openToolbarMenu()
        verifyActions(toolbar, "toolbar", false)
        verify(menuItem(toolbar, "toolbarShowInFileManager").enabled)
        verify(menuItem(toolbar, "toolbarExportMarkdown").enabled)
        closeMenu(toolbar)

        let menu = openNoteMenu(win.current)
        verifyActions(menu, "noteMenu", false)
        clickMenuItem(menu, menuItem(menu, "noteMenuShowInFileManager"))
        tryVerify(() => fixture.fileManagerRequests().length === 1)
        compare(fixture.fileManagerRequests(), [path + "/" + packing + ".md"])

        // Export from the reader: the note has its body, so nothing loads.
        const reader = openToolbarMenu()
        clickMenuItem(reader, menuItem(reader, "toolbarExportMarkdown"))
        tryCompare(windowObject("exportMarkdownDialog"), "visible", true)
        compare(win.exportRequestId, 0)
        compare(windowObject("exportMarkdownDialog").body, packingBody)
        compare(exportTo(out, "reader.md"), packingBody)
        verifyExportNotice("Packing: list")

        // The encrypted note shows Export disabled with the reason.
        menu = openNoteMenu(win.notes.get(locked))
        const exporter = menuItem(menu, "noteMenuExportMarkdown")
        verify(exporter.visible)
        verify(!exporter.enabled)
        compare(exporter.Accessible.description, encrypted)
        compare(exporter.Controls.ToolTip.text, encrypted)
        closeMenu(menu)

        // The Menu key on a focused sidebar row opens the note menu for that row. Its note is not
        // open, so Export loads it first and writes its body; the reader keeps its note.
        verify(win.notes.get(tickets).body === undefined, "A row has no body")
        focusSidebarNote(tickets)
        keyClick(Qt.Key_Menu)
        menu = windowObject("noteMenu")
        tryVerify(() => menu.opened && menu.activeFocus)
        compare(menu.note.id, tickets)
        verifyActions(menu, "noteMenu", false)
        chooseWithKeys(menu, menuItem(menu, "noteMenuExportMarkdown"))
        tryCompare(windowObject("exportMarkdownDialog"), "visible", true)
        compare(win.exportRequestId, 0)
        compare(exportTo(out, "row.md"), "Train")
        verifyExportNotice("Tickets")
        compare(win.current.id, packing, "The reader keeps its note")
        compare(fixture.fileManagerRequests().length, 1, "Export never shows the file manager")

        // A row export that is still loading is dropped by a newer export, so its late note never
        // replaces the note in the open dialog.
        win.exportNote(win.notes.get(tickets))
        verify(win.exportRequestId !== 0, "The row's note loads")
        win.exportNote(win.current)
        compare(win.exportRequestId, 0)
        const dialog = windowObject("exportMarkdownDialog")
        tryCompare(dialog, "visible", true)
        wait(200)
        compare(dialog.body, packingBody)
        compare(dialog.noteTitle, "Packing: list")
        compare(exportTo(out, "latest.md"), packingBody)

        // A note file that goes away after the menu opened is reported, not opened.
        const late = openToolbarMenu()
        const show = menuItem(late, "toolbarShowInFileManager")
        verify(show.enabled)
        fixture.removeSyncFile(path, packing + ".md")
        clickMenuItem(late, show)
        tryVerify(() => control("trashError").visible)
        verify(win.trashProblem.indexOf("This note has no file on this computer.") >= 0, win.trashProblem)
        compare(fixture.fileManagerRequests().length, 1, "A missing file is not opened")
    }

    // While a draft is open, the toolbar More actions menu hides, the note menu shows no new
    // item, and Export does nothing. The Scratchpad shows both actions, and Show in File Manager
    // passes its note-<id>.json file.
    function test_editingAndScratchpad() {
        openWindow(folder(false))
        openNote(packing)
        verify(win.canTrash)
        win.edit(false)
        tryCompare(win, "editing", true)
        verify(!control("toolbarOverflow").visible)
        let menu = openNoteMenu(win.notes.get(tickets))
        verify(!menuItem(menu, "noteMenuShowInFileManager").visible)
        verify(!menuItem(menu, "noteMenuExportMarkdown").visible)
        verify(menuItem(menu, "noteMenuMove").visible)
        closeMenu(menu)
        win.exportNote(win.notes.get(tickets))
        compare(win.exportRequestId, 0, "No export while editing")
        verify(!windowObject("exportMarkdownDialog").visible)
        win.cancelEdit()
        tryCompare(win, "editing", false)

        usedScratchpad = true
        win.openScratchpad()
        tryVerify(() => win.inScratchpad)
        tryVerify(() => control("writeFirstNote").visible)
        win.edit(true)
        tryCompare(win, "editing", true)
        control("draftTitle").text = "Scratch"
        control("draftBody").text = "Draft body"
        win.save()
        tryVerify(() => !win.editing && win.current?.title === "Scratch", 5000, win.problem)
        const id = win.current.id
        verify(!win.canTrash)

        const toolbar = openToolbarMenu()
        verifyActions(toolbar, "toolbar", false)
        closeMenu(toolbar)
        menu = openNoteMenu(win.current)
        verifyActions(menu, "noteMenu", false)
        verify(menuItem(menu, "noteMenuExportMarkdown").enabled)
        clickMenuItem(menu, menuItem(menu, "noteMenuShowInFileManager"))
        tryVerify(() => fixture.fileManagerRequests().length === 1)
        const file = fixture.fileManagerRequests()[0]
        verify(file.startsWith("/") && file.endsWith("/note-" + id + ".json"), file)
        verify(fixture.pathExists(file), file)
    }

    // The Web Clipper service has no note files: Show in File Manager is disabled with a reason
    // and does nothing. Export is enabled and writes the note body.
    function test_webClipperService() {
        const out = fixture.makeSyncFolder("")
        fixture.reset({
            id: packing, parent_id: travel, title: "Known title", body: "Service body\n",
            updated_time: 1711972800000, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        }, {}, [], false)
        win = faristol.createObject(test)
        verify(win)
        service.connectLibrary("fixture", fixture.port)
        tryCompare(win, "serviceLibrary", true)
        win.openBook(win.books.rows().find(book => book.id === travel))
        tryVerify(() => !win.pending && win.current?.id === packing && win.current.body !== undefined)

        const reason = "Joplin keeps the notes of its Web Clipper service in its database, not in files."
        const toolbar = openToolbarMenu()
        verifyActions(toolbar, "toolbar", true)
        const show = menuItem(toolbar, "toolbarShowInFileManager")
        verify(!show.enabled)
        compare(show.Accessible.description, reason)
        verify(menuItem(toolbar, "toolbarExportMarkdown").enabled)
        closeMenu(toolbar)

        const menu = openNoteMenu(win.current)
        verifyActions(menu, "noteMenu", true)
        const file = menuItem(menu, "noteMenuShowInFileManager")
        verify(!file.enabled)
        compare(file.Accessible.description, reason)
        compare(file.Controls.ToolTip.text, reason)
        const exporter = menuItem(menu, "noteMenuExportMarkdown")
        verify(exporter.enabled)
        compare(exporter.Accessible.description, "")
        clickMenuItem(menu, exporter)
        compare(exportTo(out, "service.md"), "Service body\n")
        verifyExportNotice("Known title")

        win.showNoteInFileManager(win.current)
        compare(fixture.fileManagerRequests(), [], "The service never calls the file manager opener")
    }
}
