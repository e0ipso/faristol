import QtQuick
import QtTest
import "../src" as Faristol

// Move to Trash in the window (issue #18): the trash and Undo flow, the notebook dialog, the
// navigation and cleanup after a trash, and Ctrl+Z. Each library is a disposable sync folder
// that the harness creates in a temporary directory, never a Joplin profile.
TestCase {
    id: test
    name: "Trash"
    when: windowShown

    // qmllint disable unqualified
    readonly property var lib: library
    readonly property var fixture: harnessFixture
    // qmllint enable unqualified

    property var win
    Component { id: faristol; Faristol.Main {} }

    readonly property string travel: "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
    readonly property string archive: "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
    readonly property string packing: "0123456789abcdef0123456789abcdef"
    readonly property string route: "1123456789abcdef0123456789abcdef"
    readonly property string tickets: "2123456789abcdef0123456789abcdef"
    readonly property string visa: "3123456789abcdef0123456789abcdef"

    function cleanup() {
        fixture.recordAnnouncements(false)
        if (win)
            win.destroy()
        win = null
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
    function note(id, parent, title, body, updated) {
        return item(title, body, {
            id: id, parent_id: parent, created_time: "2026-11-01T09:00:00.000Z", updated_time: updated ?? "2026-11-02T09:00:00.000Z",
            is_conflict: 0, latitude: "0.00000000", author: "", source_url: "", is_todo: 0, todo_due: 0,
            todo_completed: 0, source: "joplin-desktop", markup_language: 1, encryption_cipher_text: "",
            encryption_applied: 0, is_shared: 0, share_id: "", conflict_original_id: "", deleted_time: 0, type_: 1
        })
    }
    function folder() {
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"}))
        fixture.writeSyncFile(path, travel + ".md", notebook(travel, "Travel", {}))
        fixture.writeSyncFile(path, archive + ".md", notebook(archive, "Archive", {parent_id: travel}))
        fixture.writeSyncFile(path, packing + ".md", note(packing, travel, "Packing list", "Passport"))
        fixture.writeSyncFile(path, route + ".md", note(route, archive, "Route", "Coastal road"))
        return path
    }
    // The folder with two more notes in Travel, each updated at another time.
    function largerFolder() {
        const path = folder()
        fixture.writeSyncFile(path, tickets + ".md", note(tickets, travel, "Tickets", "Train", "2026-11-03T09:00:00.000Z"))
        fixture.writeSyncFile(path, visa + ".md", note(visa, travel, "Visa", "Embassy", "2026-11-04T09:00:00.000Z"))
        return path
    }
    function deletedTime(path, id) {
        const line = fixture.readSyncFile(path, id + ".md").split("\n").find(entry => entry.startsWith("deleted_time:"))
        return Number(line.slice("deleted_time:".length).trim())
    }
    function openWindow(path, settings) {
        fixture.clearSettings()
        fixture.setSetting("Connection/syncFolder", path)
        for (const key of Object.keys(settings ?? {}))
            fixture.setSetting(key, settings[key])
        win = faristol.createObject(test)
        verify(win)
        win.requestActivate()
        tryCompare(win, "active", true)
        tryVerify(() => win.books.count > 0 && win.notes.has(packing), 20000)
        compare(win.librarySource, "folder")
    }
    function control(name) {
        const found = findChild(win.contentItem, name)
        verify(found, "Missing control: " + name)
        return found
    }
    function dialog() {
        const found = Array.from(win.contentData).find(entry => entry?.objectName === "trashNotebookDialog")
        verify(found)
        return found
    }
    function pendingTrashSettings() {
        const values = fixture.settingsValues()
        return Object.keys(values).filter(key => key.startsWith("PendingTrash/") && values[key])
    }
    function spoken(text) {
        return fixture.announcements().some(entry => entry.message.includes(text))
    }
    // Opens the note `id` in its notebook and waits until the reader shows it.
    function openNote(id) {
        win.openNoteInNotebook(win.notes.get(id))
        tryVerify(() => win.current?.id === id && !win.pending && win.current.body !== undefined, 10000)
    }
    // The note IDs of the open notebook, in the order that its lists show them.
    function contentIds() {
        const ids = []
        for (let index = 0; index < win.contents.count; ++index)
            ids.push(win.contents.at(index).id)
        return ids
    }
    function resumeSetting() {
        return String(fixture.settingsValues()["Resume/" + win.resumeKey] ?? "")
    }
    function confirmNotebookTrash(id) {
        const d = dialog()
        win.trashNotebook(win.bookById(id))
        tryCompare(d, "opened", true)
        tryCompare(d, "inspecting", false)
        verify(waitForPolish(win))
        mouseClick(findChild(d.footer, "trashNotebookConfirm"))
        tryVerify(() => control("trashUndo").visible, 10000, win.trashProblem)
    }
    function undoButton() {
        const undo = control("trashUndo")
        return findItem(undo, entry => entry.visible && entry.action?.objectName === "trashUndoAction")
    }
    function findItem(root, matches) {
        for (const child of root.children) {
            if (matches(child))
                return child
            const found = findItem(child, matches)
            if (found)
                return found
        }
        return null
    }

    function test_keyFormat() {
        openWindow(folder())
        const key = win.newTrashKey()
        verify(/^[0-9a-f]{32}$/.test(key), key)
        verify(win.canTrash)
    }

    function test_noteTrashAndUndo() {
        const path = folder()
        openWindow(path)
        win.openBook(win.bookById(travel))
        tryVerify(() => win.book?.id === travel && !win.pending)
        win.readNote(win.notes.get(packing))
        tryVerify(() => win.current?.id === packing)
        fixture.recordAnnouncements(true)
        win.trashNote(win.notes.get(packing))
        const undo = control("trashUndo")
        tryVerify(() => undo.visible, 10000, win.trashProblem)
        compare(undo.text, "Moved “Packing list” to Trash")
        verify(deletedTime(path, packing) > 0)
        compare(win.trashOperation.origin.noteId, packing)
        compare(win.trashOperation.origin.bookId, travel)
        compare(pendingTrashSettings(), [])
        tryVerify(() => spoken("Moved “Packing list” to Trash"), 5000, JSON.stringify(fixture.announcements()))
        // The Undo message does not take the focus; Tab reaches its button.
        verify(!win.contains(undo, win.activeFocusItem), String(win.activeFocusItem))
        tryVerify(() => !!undoButton())
        const button = undoButton()
        verify(button.activeFocusOnTab || button.focusPolicy & Qt.TabFocus, "Tab reaches the Undo button")
        let reached = false
        for (let next = win.activeFocusItem, step = 0; next && step < 500 && !reached; ++step) {
            next = next.nextItemInFocusChain(true)
            reached = next === button
        }
        verify(reached, "The Undo button is in the Tab focus chain")
        button.forceActiveFocus(Qt.TabFocusReason)
        verify(win.trashUndoHeld)
        keyClick(Qt.Key_Space)
        tryVerify(() => deletedTime(path, packing) === 0, 10000, win.trashProblem)
        tryCompare(undo, "text", "Restored “Packing list”")
        tryVerify(() => spoken("Restored “Packing list”"), 5000, JSON.stringify(fixture.announcements()))
        compare(pendingTrashSettings(), [])
        verify(!win.pending)
    }

    function test_notebookDialogCountsAndUndo() {
        const path = folder()
        openWindow(path)
        const d = dialog()
        win.trashNotebook(win.bookById(travel))
        tryCompare(d, "opened", true)
        compare(d.title, "Move “Travel” to Trash?")
        const confirm = findChild(d.footer, "trashNotebookConfirm")
        const cancel = findChild(d.footer, "trashNotebookCancel")
        tryCompare(cancel, "activeFocus", true)
        tryCompare(d, "inspecting", false)
        compare(d.bodyText, "Its 1 notebook and 2 notes move to the Trash with it. You can restore them from Joplin's Trash.")
        verify(confirm.enabled)
        // Escape closes the dialog and nothing moves.
        keyClick(Qt.Key_Escape)
        tryCompare(d, "visible", false)
        compare(deletedTime(path, travel), 0)

        fixture.recordAnnouncements(true)
        win.trashNotebook(win.bookById(travel))
        tryCompare(d, "opened", true)
        tryCompare(d, "inspecting", false)
        verify(waitForPolish(win))
        mouseClick(confirm)
        const undo = control("trashUndo")
        tryVerify(() => undo.visible, 10000, win.trashProblem)
        compare(undo.text, "Moved “Travel” to Trash")
        for (const id of [travel, archive, packing, route])
            verify(deletedTime(path, id) > 0, id)
        tryVerify(() => spoken("Moved “Travel” and 3 items to Trash"), 5000, JSON.stringify(fixture.announcements()))
        win.undoTrash()
        tryVerify(() => [travel, archive, packing, route].every(id => deletedTime(path, id) === 0), 10000, win.trashProblem)
        tryCompare(undo, "text", "Restored “Travel”")
    }

    function test_emptyNotebookOmitsCounts() {
        const path = folder()
        const empty = "cccccccccccccccccccccccccccccccc"
        fixture.writeSyncFile(path, empty + ".md", notebook(empty, "Empty", {}))
        openWindow(path)
        tryVerify(() => win.hasBook(empty))
        const d = dialog()
        win.trashNotebook(win.bookById(empty))
        tryCompare(d, "opened", true)
        tryCompare(d, "inspecting", false)
        compare(d.bodyText, "You can restore it from Joplin's Trash.")
        d.close()
    }

    function test_editingAsksBeforeTrash() {
        const path = folder()
        openWindow(path)
        win.openNoteInNotebook(win.notes.get(packing))
        tryVerify(() => win.current?.id === packing && !win.pending && win.current.body !== undefined)
        win.edit(false)
        tryCompare(win, "editing", true)
        control("draftBody").text = "Changed"
        tryCompare(win, "draftChanged", true)
        win.trashNote(win.current)
        const discard = Array.from(win.contentData).find(entry => entry?.title === "Discard this draft?")
        tryCompare(discard, "visible", true)
        compare(win.trashingNote.id, packing)
        compare(deletedTime(path, packing), 0)
        discard.discarded()
        tryVerify(() => deletedTime(path, packing) > 0, 10000, win.trashProblem)
        compare(win.editing, false)
        tryCompare(win, "trashingNote", null)
    }

    function test_failureShowsError() {
        const path = folder()
        openWindow(path)
        fixture.setSyncFolderWritable(path, false)
        try {
            win.trashNote(win.notes.get(packing))
            const error = control("trashError")
            tryVerify(() => error.visible, 10000)
            verify(error.text.startsWith("Faristol could not move “Packing list” to the Trash."), error.text)
            verify(!win.pending)
        } finally {
            fixture.setSyncFolderWritable(path, true)
        }
    }

    function test_resumesAPendingTrash() {
        const path = folder()
        const key = "folder-" + encodeURIComponent(path)
        const entry = {notebook: false, id: packing, retryKey: "0000000000000000000000000000abcd", restore: false, revision: "", etag: ""}
        const settings = {}
        settings["PendingTrash/" + key] = JSON.stringify([entry])
        openWindow(path, settings)
        const undo = control("trashUndo")
        tryVerify(() => undo.visible, 10000, win.trashProblem)
        compare(undo.text, "Moved “Packing list” to Trash")
        verify(deletedTime(path, packing) > 0)
        compare(pendingTrashSettings(), [])
    }
    function test_unconfirmedRetriesOnceWithTheSameKey() {
        const path = folder()
        openWindow(path)
        const key = "0000000000000000000000000000beef"
        const operation = {notebook: false, id: packing, title: "Packing list", retryKey: key, restore: false, etag: "", revision: "",
                           count: 0, prefsKey: win.resumeKey, retried: false, resumed: false, origin: null}
        win.storePendingTrash(operation)
        const requests = {}
        requests[key] = operation
        win.trashRequests = requests
        win.finishTrash(key, {ok: false, unconfirmed: true, status: "WriteUnconfirmed", reason: "unconfirmed"})
        verify(key in win.trashRequests)
        verify(win.trashRequests[key].retried)
        const undo = control("trashUndo")
        tryVerify(() => undo.visible, 10000, win.trashProblem)
        verify(deletedTime(path, packing) > 0)
        compare(pendingTrashSettings(), [])

        // A second unconfirmed result shows the error and keeps the entry for the next start.
        const second = Object.assign({}, operation, {retryKey: "0000000000000000000000000000cafe", retried: true})
        win.storePendingTrash(second)
        const again = {}
        again[second.retryKey] = second
        win.trashRequests = again
        win.finishTrash(second.retryKey, {ok: false, unconfirmed: true, status: "WriteUnconfirmed", reason: "Faristol could not confirm that the change finished."})
        tryVerify(() => control("trashError").visible)
        verify(control("trashError").text.includes("could not confirm"))
        compare(pendingTrashSettings().length, 1)
        compare(win.pendingTrash(win.resumeKey).map(entry => entry.retryKey), [second.retryKey])
    }
    function test_blockedNotebookDisablesMove() {
        const path = folder()
        const locked = "5123456789abcdef0123456789abcdef"
        fixture.writeSyncFile(path, locked + ".md", item("Locked", "x", {id: locked, parent_id: travel, updated_time: "2026-11-01T08:00:00.000Z",
                                                                            deleted_time: 0, type_: 1, is_shared: 1, share_id: "s", markup_language: 1}))
        openWindow(path)
        const d = dialog()
        win.trashNotebook(win.bookById(travel))
        tryCompare(d, "opened", true)
        tryCompare(d, "inspecting", false)
        verify(d.blockedReason.length > 0)
        verify(!findChild(d.footer, "trashNotebookConfirm").enabled)
        verify(findChild(d.contentItem, "trashNotebookBlocked").visible)
        d.close()
    }

    // Trashing the open note opens the next note of its list. The window never shows the trashed
    // row, although Library reports the trashed note before the result arrives.
    function test_trashOpenNoteOpensNext() {
        const path = largerFolder()
        openWindow(path)
        win.openBook(win.bookById(travel))
        tryVerify(() => win.book?.id === travel && win.contents.count === 3 && !win.pending)
        const ids = contentIds()
        openNote(ids[1])
        const shown = []
        const record = () => {
            if (win.current)
                shown.push(win.current)
        }
        win.currentChanged.connect(record)
        try {
            win.trashNote(win.current)
            tryVerify(() => control("trashUndo").visible, 10000, win.trashProblem)
            verify(deletedTime(path, ids[1]) > 0)
            tryVerify(() => win.current?.id === ids[2] && !win.pending, 10000, JSON.stringify(win.current))
        } finally {
            win.currentChanged.disconnect(record)
        }
        compare(win.book.id, travel)
        verify(shown.every(entry => !entry.deleted_time && entry.id !== ids[1]), JSON.stringify(shown.map(entry => entry.id)))
    }

    // The last note of the list opens the note before it, and the only note leaves the notebook's
    // overview.
    function test_trashLastNoteOpensPreviousThenOverview() {
        const path = largerFolder()
        openWindow(path)
        win.openBook(win.bookById(travel))
        tryVerify(() => win.book?.id === travel && win.contents.count === 3 && !win.pending)
        let ids = contentIds()
        openNote(ids[2])
        win.trashNote(win.current)
        tryVerify(() => win.current?.id === ids[1] && !win.pending, 10000, win.trashProblem)

        for (const id of [ids[1], ids[0]]) {
            openNote(id)
            win.trashNote(win.current)
            tryVerify(() => deletedTime(path, id) > 0, 10000, win.trashProblem)
            tryVerify(() => !win.pending && win.trashOperation?.id === id)
        }
        tryCompare(win, "current", null)
        compare(win.book.id, travel)
        compare(win.contents.count, 0)
    }

    // Trashing the open notebook shows its parent; trashing a top notebook shows the shelf.
    function test_trashOpenNotebookShowsParentThenShelf() {
        const path = folder()
        openWindow(path)
        win.openBook(win.bookById(archive))
        tryVerify(() => win.book?.id === archive && !win.pending)
        openNote(route)
        confirmNotebookTrash(archive)
        tryVerify(() => win.book?.id === travel, 10000)
        verify(win.current?.id !== route)
        verify(deletedTime(path, route) > 0)

        tryVerify(() => !win.pending)
        confirmNotebookTrash(travel)
        tryCompare(win, "book", null, 10000)
        compare(win.current, null)
        verify(deletedTime(path, packing) > 0)
    }

    // A trashed notebook that holds the open note leaves the nearest live ancestor.
    function test_trashAncestorOfOpenNoteShowsShelf() {
        const path = folder()
        openWindow(path)
        openNote(route)
        compare(win.book.id, archive)
        confirmNotebookTrash(travel)
        tryCompare(win, "book", null, 10000)
        compare(win.current, null)
    }

    // Resume forgets a trashed note in the window and in the settings.
    function test_trashClearsResume() {
        const path = folder()
        openWindow(path)
        openNote(packing)
        compare(win.lastReadId, packing)
        compare(resumeSetting(), packing)
        win.trashNote(win.current)
        tryVerify(() => control("trashUndo").visible, 10000, win.trashProblem)
        compare(win.lastReadId, "")
        compare(resumeSetting(), "")
        compare(win.resumeNote, null)

        // A note inside a trashed notebook too.
        win.undoTrash()
        tryVerify(() => deletedTime(path, packing) === 0 && !win.pending, 10000, win.trashProblem)
        openNote(route)
        compare(resumeSetting(), route)
        win.home()
        confirmNotebookTrash(travel)
        compare(win.lastReadId, "")
        compare(resumeSetting(), "")
    }

    // Search results lose a trashed note at once.
    function test_trashRemovesSearchResults() {
        const path = folder()
        openWindow(path)
        tryCompare(win, "searchState", "complete", 20000)
        win.startSearch()
        control("searchField").text = "Packing"
        tryVerify(() => win.searchResults.notes.some(result => result.id === packing), 10000)
        win.trashNote(win.notes.get(packing))
        tryVerify(() => control("trashUndo").visible, 10000, win.trashProblem)
        verify(!win.searchResults.notes.some(result => result.id === packing), JSON.stringify(win.searchResults.notes))
        verify(win.searchActive)
    }

    // The focus goes back to the sidebar row at the same position, so Delete can trash the next
    // row, and the Undo message leaves the focus there.
    function test_focusReturnsToSidebarRow() {
        const path = largerFolder()
        openWindow(path)
        win.openBook(win.bookById(travel))
        tryVerify(() => win.book?.id === travel && win.contents.count === 3 && !win.pending)
        const ids = contentIds()
        openNote(ids[0])
        const list = control("sidebarList")
        const index = win.sidebarIndex(ids[1])
        verify(win.focusSidebarRow(index))
        tryVerify(() => win.focusedList === "sidebar")
        win.trashNote(win.notes.get(ids[1]))
        tryVerify(() => control("trashUndo").visible, 10000, win.trashProblem)
        tryVerify(() => list.currentIndex === index && win.contains(list, win.activeFocusItem), 5000, String(win.activeFocusItem))
        compare(win.sidebarRows.entry(index).note.id, ids[2])
        // The open note stays open: only the trashed note leaves the view.
        compare(win.current.id, ids[0])

        // The last row: the focus moves to the row before it.
        verify(win.focusSidebarRow(win.sidebarIndex(ids[2])))
        win.trashNote(win.notes.get(ids[2]))
        tryVerify(() => deletedTime(path, ids[2]) > 0 && !win.pending, 10000, win.trashProblem)
        tryVerify(() => list.currentIndex === win.sidebarIndex(ids[0]) && win.contains(list, win.activeFocusItem), 5000,
                  String(win.activeFocusItem))
    }

    // The tree keeps the focus at the same row after a notebook trash.
    function test_focusReturnsToTreeRow() {
        const path = folder()
        const spare = "cccccccccccccccccccccccccccccccc"
        fixture.writeSyncFile(path, spare + ".md", notebook(spare, "Spare", {}))
        openWindow(path)
        win.openBook(win.bookById(spare))
        tryVerify(() => win.book?.id === spare && !win.pending)
        // The empty notebook gives its first action the focus after the event.
        tryCompare(control("writeFirstNote"), "activeFocus", true)
        const tree = control("notebookTree")
        tryVerify(() => tree.visibleRows.some(row => row.id === travel))
        const index = tree.visibleRows.findIndex(row => row.id === travel)
        verify(tree.focusRow(index))
        tryVerify(() => tree.navigationFocus && win.focusedList === "tree")
        confirmNotebookTrash(travel)
        tryVerify(() => tree.navigationFocus && tree.cursorIndex === Math.min(index, tree.visibleRows.length - 1), 5000,
                  String(win.activeFocusItem))
        compare(win.book.id, spare)
    }

    // Ctrl+Z undoes the trash while the Undo message shows.
    function test_ctrlZUndoesTrash() {
        const path = folder()
        openWindow(path)
        win.openBook(win.bookById(travel))
        tryVerify(() => win.book?.id === travel && !win.pending)
        verify(win.focusSidebarRow(win.sidebarIndex(packing)))
        win.trashNote(win.notes.get(packing))
        const undo = control("trashUndo")
        tryVerify(() => undo.visible && !win.pending, 10000, win.trashProblem)
        verify(deletedTime(path, packing) > 0)
        keySequence(StandardKey.Undo)
        tryVerify(() => deletedTime(path, packing) === 0, 10000, win.trashProblem)
        tryCompare(undo, "text", "Restored “Packing list”")
        // Undo restores the note without opening it.
        tryVerify(() => win.notes.has(packing) && !win.pending)
        compare(win.current, null)
        compare(win.book.id, travel)
        verify(undo.visible)
        // Only an undoable message offers Ctrl+Z.
        const shortcut = Array.from(win.contentData).find(entry => entry?.objectName === "undoTrashShortcut")
        verify(shortcut)
        verify(!shortcut.enabled)
    }

    // Ctrl+Z in the editor undoes the typing and leaves the trash alone.
    function test_ctrlZInEditorKeepsTrash() {
        const path = largerFolder()
        openWindow(path)
        openNote(tickets)
        win.trashNote(win.notes.get(visa))
        tryVerify(() => control("trashUndo").visible && !win.pending, 10000, win.trashProblem)
        compare(win.current.id, tickets)
        keyClick(Qt.Key_F2)
        const editor = control("draftBody")
        tryCompare(editor, "activeFocus", true)
        const original = editor.text
        keyClick(Qt.Key_End, Qt.ControlModifier)
        wait(0)
        keyClick(Qt.Key_X)
        wait(0)
        tryVerify(() => editor.text !== original)
        keySequence(StandardKey.Undo)
        tryCompare(editor, "text", original)
        // Ctrl+Z on another control of the draft does not undo the trash either.
        const cancel = control("cancelDraft")
        cancel.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(cancel, "activeFocus", true)
        keySequence(StandardKey.Undo)
        wait(200)
        verify(deletedTime(path, visa) > 0)
        verify(control("trashUndo").visible)
        verify(!!win.trashOperation)
        verify(win.editing)
    }
}
