import QtQuick
import QtQuick.Controls as Controls
import QtTest
import com.canpicasoft.faristol.library
import "../src" as Faristol

// Rename… in the notebook actions: the sidebar header, the shelf card and the tree menu share one
// dialog. Each library is a disposable sync folder that the harness creates in a temporary
// directory, never a Joplin profile. The Web Clipper path is in librarymovetest.cpp.
TestCase {
    id: test
    name: "RenameNotebook"
    when: windowShown

    // qmllint disable unqualified
    readonly property var fixture: harnessFixture
    // qmllint enable unqualified

    property var win
    Component { id: faristol; Faristol.Main {} }

    readonly property string travel: "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
    readonly property string archive: "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
    readonly property string shared: "cccccccccccccccccccccccccccccccc"
    readonly property string packing: "0123456789abcdef0123456789abcdef"

    function cleanup() {
        fixture.recordAnnouncements(false)
        if (win)
            win.destroy()
        win = null
        wait(0)
        fixture.clearSettings()
    }

    function item(title, body, props) {
        const lines = [title, ""]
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
    function note(id, parent, title, body) {
        return item(title, body, {
            id: id, parent_id: parent, created_time: "2026-11-01T09:00:00.000Z", updated_time: "2026-11-02T09:00:00.000Z",
            is_conflict: 0, latitude: "0.00000000", author: "", source_url: "", is_todo: 0, todo_due: 0,
            todo_completed: 0, source: "joplin-desktop", markup_language: 1, encryption_cipher_text: "",
            encryption_applied: 0, is_shared: 0, share_id: "", conflict_original_id: "", deleted_time: 0, type_: 1
        })
    }
    // Travel holds Archive and a note; Shared is a shared notebook that Faristol must not rename.
    function folder() {
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"}))
        fixture.writeSyncFile(path, travel + ".md", notebook(travel, "Travel", {}))
        fixture.writeSyncFile(path, archive + ".md", notebook(archive, "Archive", {parent_id: travel}))
        fixture.writeSyncFile(path, shared + ".md", notebook(shared, "Shared", {share_id: "abc", is_shared: 1}))
        fixture.writeSyncFile(path, packing + ".md", note(packing, travel, "Packing list", "Passport"))
        return path
    }
    function property(text, key) {
        const line = text.split("\n").find(entry => entry.startsWith(key + ":"))
        return line ? line.slice(key.length + 1).trim() : ""
    }
    function openWindow(path) {
        fixture.clearSettings()
        fixture.setSetting("Connection/syncFolder", path)
        win = faristol.createObject(test)
        verify(win)
        win.requestActivate()
        tryCompare(win, "active", true)
        tryVerify(() => win.books.count > 0 && win.notes.has(packing), 20000)
        compare(win.librarySource, LibrarySource.Folder)
    }
    function openBook(id) {
        win.openBook(win.bookById(id))
        tryVerify(() => win.book?.id === id && !win.pending && !win.notebookSidebarDeferred)
        // The opened notebook moves the focus to its view after the event; let it land first.
        wait(50)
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
    function menuItem(menu, name) {
        const found = Array.from({length: menu.count}, (_, index) => menu.itemAt(index)).find(entry => entry?.objectName === name)
        verify(found, "Missing menu item: " + name)
        return found
    }
    function clickMenuItem(menu, entry) {
        verify(entry.visible && entry.enabled, entry.objectName)
        verify(waitForPolish(win))
        mouseClick(entry)
        tryCompare(menu, "visible", false)
    }
    function spoken(text) {
        return fixture.announcements().some(entry => entry.message.includes(text))
    }
    // Opens the notebook actions of the open notebook from the sidebar header.
    function headerMenu() {
        const gear = control("configureNotebook")
        tryVerify(() => gear.visible && gear.enabled)
        verify(waitForPolish(win))
        mouseClick(gear)
        const menu = windowObject("coverMenu")
        tryCompare(menu, "opened", true)
        return menu
    }
    function renameDialog() {
        const dialog = windowObject("renameNotebookDialog")
        tryCompare(dialog, "opened", true)
        return dialog
    }

    // The header's Rename… opens the dialog with the title selected. Enter saves the trimmed title
    // the way Joplin does, and the window title, the headers, the breadcrumbs and the tree follow.
    function test_renameFromHeader() {
        const path = folder()
        openWindow(path)
        openBook(archive)
        fixture.recordAnnouncements(true)
        const before = fixture.readSyncFile(path, archive + ".md")

        const menu = headerMenu()
        const rename = menuItem(menu, "renameNotebookCover")
        compare(rename.text, "Rename…")
        compare(rename.icon.name, "edit-rename")
        clickMenuItem(menu, rename)
        const dialog = renameDialog()
        compare(dialog.notebookId, archive)
        const field = findChild(dialog.contentItem, "renameNotebookTitle")
        verify(field)
        tryCompare(field, "activeFocus", true)
        compare(field.text, "Archive")
        compare(field.selectedText, "Archive")
        const button = findChild(dialog.footer, "renameNotebookButton")
        verify(!button.enabled, "An unchanged title has nothing to save")

        field.text = "Old trips  "
        verify(button.enabled)
        keyClick(Qt.Key_Return)
        tryCompare(dialog, "visible", false, 10000)
        compare(dialog.problem, "")

        const text = fixture.readSyncFile(path, archive + ".md")
        verify(text.startsWith("Old trips\n\nid: " + archive + "\n"), text)
        compare(property(text, "parent_id"), travel)
        compare(property(text, "type_"), "2")
        verify(property(text, "updated_time") > property(before, "updated_time"), property(text, "updated_time"))
        compare(property(text, "user_updated_time"), property(text, "updated_time"))

        compare(win.bookById(archive).title, "Old trips")
        tryVerify(() => win.book?.title === "Old trips")
        verify(win.title.startsWith("Old trips"), win.title)
        compare(win.lineage(win.book).map(part => part.label), ["Travel", "Old trips"])
        tryCompare(control("sidebarTitle"), "fullText", "Old trips")
        const tree = control("notebookTree")
        tryVerify(() => tree.notebooks.some(row => row.id === archive && row.label === "Old trips"))
        tryVerify(() => spoken("Renamed “Archive” to “Old trips”"))
        // The focus goes back to the header button.
        tryCompare(control("configureNotebook"), "activeFocus", true)
    }

    // Escape cancels without a write; an empty title cannot be saved.
    function test_cancelAndEmptyTitle() {
        const path = folder()
        openWindow(path)
        openBook(travel)
        const before = fixture.syncFolderSnapshot(path)

        clickMenuItem(headerMenu(), menuItem(windowObject("coverMenu"), "renameNotebookCover"))
        let dialog = renameDialog()
        const field = findChild(dialog.contentItem, "renameNotebookTitle")
        const button = findChild(dialog.footer, "renameNotebookButton")
        tryCompare(field, "activeFocus", true)
        field.text = "   "
        verify(!button.enabled)
        keyClick(Qt.Key_Return)
        verify(dialog.opened)
        compare(dialog.requestId, "")
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(fixture.syncFolderSnapshot(path), before)
        compare(win.book.title, "Travel")
    }

    // A write that fails shows the reason in the dialog, keeps the title, and a retry saves it.
    function test_writeFailureCanBeRetried() {
        const path = folder()
        openWindow(path)
        openBook(travel)
        clickMenuItem(headerMenu(), menuItem(windowObject("coverMenu"), "renameNotebookCover"))
        const dialog = renameDialog()
        const field = findChild(dialog.contentItem, "renameNotebookTitle")
        tryCompare(field, "activeFocus", true)
        field.text = "Journeys"
        const before = fixture.syncFolderSnapshot(path)

        fixture.setSyncFolderWritable(path, false)
        try {
            keyClick(Qt.Key_Return)
            tryVerify(() => !dialog.busy && dialog.problem.length > 0, 10000)
            verify(dialog.opened)
            compare(field.text, "Journeys")
            compare(win.bookById(travel).title, "Travel")
            compare(win.book.title, "Travel")
            compare(fixture.syncFolderSnapshot(path), before)
        } finally {
            fixture.setSyncFolderWritable(path, true)
        }

        const retry = findChild(dialog.footer, "renameNotebookButton")
        tryVerify(() => retry.enabled)
        verify(waitForPolish(win))
        mouseClick(retry)
        tryCompare(dialog, "visible", false, 10000)
        verify(fixture.readSyncFile(path, travel + ".md").startsWith("Journeys\n\n"))
        tryVerify(() => win.book?.title === "Journeys")
    }

    // The tree menu renames the right-clicked notebook, and refuses a shared one with a reason.
    function test_treeMenuRenamesRightClickedNotebook() {
        const path = folder()
        openWindow(path)
        openBook(travel)
        const tree = control("notebookTree")
        const list = control("notebookTreeList")
        tryVerify(() => tree.visibleRows.some(row => row.id === shared))
        const open = id => {
            const index = tree.visibleRows.findIndex(row => row.id === id)
            tryVerify(() => !!list.itemAtIndex(index))
            const entry = findChild(list.itemAtIndex(index), "notebookTreeEntry")
            verify(entry)
            verify(waitForPolish(win))
            mouseClick(entry, entry.width / 2, entry.height / 2, Qt.RightButton)
            let rename
            tryVerify(() => !!(rename = findChild(win.contentItem.Controls.Overlay.overlay, "treeRenameNotebook")))
            tryCompare(rename.menu, "opened", true)
            compare(rename.menu.notebookId, id)
            return rename
        }

        const refused = open(shared)
        verify(refused.visible)
        verify(!refused.enabled)
        verify(refused.Accessible.description.length > 0)
        refused.menu.close()
        tryCompare(refused.menu, "visible", false)

        const rename = open(archive)
        verify(rename.enabled)
        mouseClick(rename)
        const dialog = renameDialog()
        compare(dialog.notebookId, archive)
        const field = findChild(dialog.contentItem, "renameNotebookTitle")
        tryCompare(field, "activeFocus", true)
        field.text = "Stored"
        keyClick(Qt.Key_Return)
        tryCompare(dialog, "visible", false, 10000)
        verify(fixture.readSyncFile(path, archive + ".md").startsWith("Stored\n\n"))
        // The open notebook stays open.
        compare(win.book.id, travel)
        compare(win.bookById(archive).title, "Stored")
        tryVerify(() => tree.notebooks.some(row => row.id === archive && row.label === "Stored"))
    }

    // A read-only (encrypted) sync folder offers no Rename….
    function test_readOnlyFolderHidesRename() {
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: true, updatedTime: 0}, appMinVersion: "3.7.0"}))
        fixture.writeSyncFile(path, travel + ".md", notebook(travel, "Travel", {}))
        fixture.writeSyncFile(path, packing + ".md", note(packing, travel, "Packing list", "Passport"))
        openWindow(path)
        openBook(travel)
        verify(!win.canRenameNotebooks)
        const menu = headerMenu()
        verify(!menuItem(menu, "renameNotebookCover").visible)
        keyClick(Qt.Key_Escape)
        tryCompare(menu, "visible", false)
    }
}
