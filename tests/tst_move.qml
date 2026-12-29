import QtQuick
import QtQuick.Controls as Controls
import QtTest
import com.canpicasoft.faristol.library
import "../src" as Faristol

// Move a note to another notebook (issue #19): the Move… menu items, the Move dialog, drops on the
// notebook tree, and failures. Move a notebook (issue #100): its Move… menu items and Move dialog,
// and drops on the notebook tree. Each library is a disposable sync folder that the harness creates
// in a temporary directory, never a Joplin profile.
TestCase {
    id: test
    name: "Move"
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
    readonly property string route: "1123456789abcdef0123456789abcdef"
    readonly property string tickets: "2123456789abcdef0123456789abcdef"
    readonly property string visa: "3123456789abcdef0123456789abcdef"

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
    function note(id, parent, title, body, updated) {
        return item(title, body, {
            id: id, parent_id: parent, created_time: "2026-11-01T09:00:00.000Z", updated_time: updated,
            is_conflict: 0, latitude: "0.00000000", author: "", source_url: "", is_todo: 0, todo_due: 0,
            todo_completed: 0, source: "joplin-desktop", markup_language: 1, encryption_cipher_text: "",
            encryption_applied: 0, is_shared: 0, share_id: "", conflict_original_id: "", deleted_time: 0, type_: 1
        })
    }
    // Travel holds Archive and three notes, Archive holds one note, and Shared is a shared notebook
    // that refuses notes.
    function folder() {
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"}))
        fixture.writeSyncFile(path, travel + ".md", notebook(travel, "Travel", {}))
        fixture.writeSyncFile(path, archive + ".md", notebook(archive, "Archive", {parent_id: travel}))
        fixture.writeSyncFile(path, shared + ".md", notebook(shared, "Shared", {share_id: "abc", is_shared: 1}))
        fixture.writeSyncFile(path, packing + ".md", note(packing, travel, "Packing list", "Passport", "2026-11-02T09:00:00.000Z"))
        fixture.writeSyncFile(path, route + ".md", note(route, archive, "Route", "Coastal road", "2026-11-02T09:00:00.000Z"))
        fixture.writeSyncFile(path, tickets + ".md", note(tickets, travel, "Tickets", "Train", "2026-11-03T09:00:00.000Z"))
        fixture.writeSyncFile(path, visa + ".md", note(visa, travel, "Visa", "Embassy", "2026-11-04T09:00:00.000Z"))
        return path
    }
    function parentOf(path, id) {
        const line = fixture.readSyncFile(path, id + ".md").split("\n").find(entry => entry.startsWith("parent_id:"))
        return line.slice("parent_id:".length).trim()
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
    function openTravel(path) {
        openWindow(path)
        win.openBook(win.bookById(travel))
        tryVerify(() => win.book?.id === travel && !win.pending && !win.notebookSidebarDeferred)
        // The opened notebook moves the focus to its view after the event; let it land first.
        wait(50)
    }
    // Opens the note `id` in its notebook and waits until the reader shows it.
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
    function overlayOf(content: Item): Item {
        return content.Controls.Overlay.overlay
    }
    function spoken(text) {
        return fixture.announcements().some(entry => entry.message.includes(text))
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

    // Menus.

    function menuItem(menu, name) {
        const found = Array.from({length: menu.count}, (_, index) => menu.itemAt(index)).find(entry => entry?.objectName === name)
        verify(found, "Missing menu item: " + name)
        return found
    }
    function menuIndex(menu, entry) {
        return Array.from({length: menu.count}, (_, index) => menu.itemAt(index)).indexOf(entry)
    }
    // Checks that the menu shows Move… directly before Move to Trash, and returns Move….
    function moveBeforeTrash(menu, moveName, trashName) {
        const move = menuItem(menu, moveName)
        compare(move.text, "Move…")
        compare(move.icon.name, "edit-move")
        verify(move.visible && move.enabled, moveName)
        compare(menuIndex(menu, move) + 1, menuIndex(menu, menuItem(menu, trashName)), "Move… is directly before Move to Trash")
        return move
    }
    // Moves the menu's keyboard highlight to `item` with the arrow keys and triggers it.
    function chooseWithKeys(menu, item) {
        for (let step = 0; step <= menu.count && menu.itemAt(menu.currentIndex) !== item; ++step)
            keyClick(Qt.Key_Down)
        compare(menu.itemAt(menu.currentIndex), item, item.objectName + " is reachable with the arrow keys")
        keyClick(Qt.Key_Return)
        tryCompare(menu, "visible", false)
    }
    function clickMenuItem(menu, item) {
        verify(waitForPolish(win))
        mouseClick(item)
        tryCompare(menu, "visible", false)
    }
    // The sidebar row of the note `id`, focused.
    function focusSidebarNote(id) {
        const index = win.sidebarIndex(id)
        verify(index >= 0, id)
        tryVerify(() => win.focusSidebarRow(index))
        const row = control("sidebarList").itemAtIndex(index).item
        tryCompare(row, "activeFocus", true)
        return row
    }

    // The Move dialog.

    function moveDialog() {
        return windowObject("moveNoteDialog")
    }
    function picker(d) {
        const found = findChild(d.contentItem, "moveNotePicker")
        verify(found)
        return found
    }
    // Waits until the Move dialog is open for the note `id`, with its notebook preselected.
    function openedDialog(id) {
        const d = moveDialog()
        tryCompare(d, "opened", true)
        compare(d.note.id, id)
        compare(picker(d).selectedId, win.notes.get(id).parent_id)
        tryVerify(() => picker(d).activeFocus)
        return d
    }

    // The notebook tree.

    function dragSource(id) {
        let source
        tryVerify(() => !!(source = findItem(win.contentItem, entry =>
            entry.objectName === "sidebarNoteDrag" && entry.noteId === id && entry.visible)), 5000, "The sidebar lists note " + id)
        return source
    }
    function treeRow(id) {
        const tree = control("notebookTree")
        const list = control("notebookTreeList")
        tree.setBranchExpanded(travel, true)
        let row
        tryVerify(() => {
            const index = tree.visibleRows.findIndex(entry => entry.id === id)
            row = index >= 0 ? list.itemAtIndex(index) : null
            return !!row
        }, 5000, "Tree row " + id)
        verify(waitForPolish(win))
        return row
    }
    function highlighted(row) {
        return findChild(row, "notebookTreeDropHighlight").visible
    }
    function hover(row, source) {
        return fixture.dragMimeData(row, row.width / 2, row.height / 2, source.mimeData, false)
    }
    function drop(row, source) {
        return fixture.dropMimeData(row, row.width / 2, row.height / 2, source.mimeData)
    }

    // The sidebar note menu opens the dialog. Move stays disabled with a reason on the current
    // notebook and on a shared one, and moves the note to another notebook. The open note stays.
    function test_dialogMovesNote() {
        const path = folder()
        openTravel(path)
        openNote(packing)
        focusSidebarNote(tickets)
        keyClick(Qt.Key_Menu)
        const menu = windowObject("noteMenu")
        tryVerify(() => menu.opened && menu.activeFocus)
        compare(menu.note.id, tickets)
        chooseWithKeys(menu, moveBeforeTrash(menu, "noteMenuMove", "noteMenuTrash"))
        const d = openedDialog(tickets)
        const p = picker(d)
        compare(d.title, "Move “Tickets”")
        compare(p.Accessible.name, "Destination notebook")
        verify(!p.allowAll)
        const ok = findChild(d.footer, "moveNoteConfirm")
        const blocked = findChild(d.contentItem, "moveNoteBlocked")
        verify(!ok.enabled)
        verify(blocked.visible)
        compare(blocked.text, "The note is already in this notebook.")
        compare(ok.Accessible.description, blocked.text)
        p.choose(shared)
        verify(!ok.enabled)
        compare(blocked.text, "Faristol cannot move notes into a shared, encrypted or locked notebook.")
        p.choose(archive)
        tryVerify(() => ok.enabled)
        verify(!blocked.visible)

        fixture.recordAnnouncements(true)
        verify(waitForPolish(win))
        mouseClick(ok)
        tryVerify(() => parentOf(path, tickets) === archive && !win.pending, 10000, win.trashProblem)
        tryVerify(() => win.notes.get(tickets).parent_id === archive && win.sidebarIndex(tickets) < 0)
        const notice = control("trashUndo")
        tryVerify(() => notice.visible)
        compare(notice.text, "Moved “Tickets” to “Archive”")
        tryVerify(() => spoken("Moved “Tickets” to “Archive”"), 5000, JSON.stringify(fixture.announcements()))
        compare(win.current.id, packing)
        compare(win.book.id, travel)
        verify(!win.saveConflicted)
        // The moved row left the sidebar, so the focus goes to another of its rows.
        tryVerify(() => win.contains(control("sidebarList"), win.activeFocusItem), 5000, String(win.activeFocusItem))
    }

    // The shelf and reader note menus open the dialog for their note. Cancel and Escape close it
    // and nothing moves.
    function test_otherNoteMenusAndCancel() {
        const path = folder()
        const before = fixture.readSyncFile(path, packing + ".md")
        openTravel(path)
        tryVerify(() => win.onShelf && win.contents.count === 3)
        const position = win.shelfRows.count
        tryVerify(() => win.focusShelfEntry(position))
        const row = win.shelfEntry(position)
        const shelfNote = row.record.id
        tryCompare(row, "activeFocus", true)
        keyClick(Qt.Key_F10, Qt.ShiftModifier)
        const menu = windowObject("noteMenu")
        tryVerify(() => menu.opened && menu.activeFocus)
        compare(menu.note.id, shelfNote)
        chooseWithKeys(menu, moveBeforeTrash(menu, "noteMenuMove", "noteMenuTrash"))
        let d = openedDialog(shelfNote)
        picker(d).choose(archive)
        keyClick(Qt.Key_Escape)
        tryCompare(d, "visible", false)
        compare(parentOf(path, shelfNote), travel)

        openNote(packing)
        const body = findChild(control("readerScroll"), "noteBody")
        tryVerify(() => body.visible && body.length > 0)
        verify(waitForPolish(win))
        mouseClick(body, body.width / 4, body.height / 2, Qt.RightButton)
        tryCompare(menu, "opened", true)
        compare(menu.note.id, packing)
        clickMenuItem(menu, moveBeforeTrash(menu, "noteMenuMove", "noteMenuTrash"))
        d = openedDialog(packing)
        picker(d).choose(archive)
        verify(waitForPolish(win))
        mouseClick(findChild(d.footer, "moveNoteCancel"))
        tryCompare(d, "visible", false)
        wait(200)
        verify(!win.pending)
        compare(fixture.readSyncFile(path, packing + ".md"), before)
        compare(win.book.id, travel)
        compare(win.current.id, packing)
    }

    // The toolbar menu moves the open note, chosen with the keyboard, and the note stays open in its
    // new notebook.
    function test_toolbarMovesOpenNote() {
        const path = folder()
        openTravel(path)
        openNote(tickets)
        const overflow = control("toolbarOverflow")
        tryVerify(() => overflow.visible && overflow.enabled)
        overflow.forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_Space)
        let move
        tryVerify(() => !!(move = findChild(overlayOf(win.contentItem), "toolbarMoveNote")))
        const menu = move.menu
        tryCompare(menu, "opened", true)
        chooseWithKeys(menu, moveBeforeTrash(menu, "toolbarMoveNote", "toolbarTrashNote"))
        const d = openedDialog(tickets)
        // Right expands Travel, and Right again goes to its first child, Archive.
        keyClick(Qt.Key_Right)
        keyClick(Qt.Key_Right)
        tryCompare(picker(d), "selectedId", archive)
        keyClick(Qt.Key_Return)
        tryCompare(d, "visible", false)
        tryVerify(() => parentOf(path, tickets) === archive && !win.pending, 10000, win.trashProblem)
        tryVerify(() => win.book?.id === archive && win.current?.id === tickets, 5000)
        verify(win.sidebarIndex(tickets) >= 0)
        verify(!win.saveConflicted)
        compare(win.problem, "")
    }

    // A moved open note keeps the focus on its sidebar row in the new notebook.
    function test_movedOpenNoteKeepsSidebarFocus() {
        const path = folder()
        openTravel(path)
        openNote(tickets)
        focusSidebarNote(tickets)
        win.chooseNoteMove(win.current)
        const d = openedDialog(tickets)
        picker(d).choose(archive)
        d.confirm()
        tryVerify(() => win.book?.id === archive && win.current?.id === tickets && !win.pending, 10000, win.trashProblem)
        const list = control("sidebarList")
        tryVerify(() => list.currentIndex === win.sidebarIndex(tickets) && win.contains(list, win.activeFocusItem), 5000,
                  String(win.activeFocusItem))
    }

    // A sidebar note dropped on another notebook row moves there. The row highlights only while the
    // drag is over it.
    function test_treeDropMovesNote() {
        const path = folder()
        openTravel(path)
        openNote(packing)
        const source = dragSource(tickets)
        // The editor and other programs take the proposed copy.
        compare(source.Drag.proposedAction, Qt.CopyAction)
        const row = treeRow(archive)
        compare(win.noteCount(win.bookById(archive)), 1)
        verify(!highlighted(row))
        verify(hover(row, source), "The row takes the drag")
        verify(highlighted(row))
        fixture.leaveDrag(row)
        verify(!highlighted(row), "Leaving the row clears the highlight")
        compare(parentOf(path, tickets), travel)

        compare(drop(row, source), Qt.MoveAction)
        verify(!highlighted(row), "The drop clears the highlight")
        tryVerify(() => parentOf(path, tickets) === archive && !win.pending, 10000, win.trashProblem)
        tryVerify(() => win.sidebarIndex(tickets) < 0 && win.noteCount(win.bookById(archive)) === 2)
        compare(win.current.id, packing)
        verify(!win.saveConflicted)
    }

    // The note's own notebook and a shared notebook refuse the drop and show no highlight.
    function test_treeDropRefusesCurrentAndSharedNotebook() {
        const path = folder()
        openTravel(path)
        const source = dragSource(tickets)
        for (const id of [travel, shared]) {
            const row = treeRow(id)
            verify(!hover(row, source), "Row " + id + " refuses the drag")
            verify(!highlighted(row))
            fixture.leaveDrag(row)
            compare(drop(row, source), Qt.IgnoreAction)
            verify(!highlighted(row))
        }
        wait(200)
        verify(!win.pending)
        compare(parentOf(path, tickets), travel)
    }

    // While a draft is open, the menu item says why it is disabled, and moves and drops are refused.
    function test_editingRefusesMove() {
        const path = folder()
        openTravel(path)
        openNote(packing)
        win.edit(false)
        tryVerify(() => win.editing)
        const reason = "Save or cancel the draft before you move a note."
        compare(win.noteMoveReason(win.current), reason)
        const menu = windowObject("noteMenu")
        verify(menu.show(win.current, control("readerScroll"), 0, 0))
        tryCompare(menu, "opened", true)
        const move = menuItem(menu, "noteMenuMove")
        verify(move.visible)
        verify(!move.enabled)
        compare(move.Accessible.description, reason)
        menu.close()
        tryCompare(menu, "visible", false)
        verify(!win.moveNote(win.current, archive))

        const source = dragSource(tickets)
        const row = treeRow(archive)
        verify(!hover(row, source), "The row refuses the drag while editing")
        verify(!highlighted(row))
        fixture.leaveDrag(row)
        compare(drop(row, source), Qt.IgnoreAction)
        wait(200)
        compare(parentOf(path, tickets), travel)
        compare(parentOf(path, packing), travel)
        verify(win.editing)
        win.cancelEdit()
        tryVerify(() => !win.editing)
        compare(win.noteMoveReason(win.current), "")
    }

    // Scrolling pools tree rows and reuses them for other notebooks. A reused row does not keep the
    // highlight of the note or notebook drag that its last notebook showed.
    function test_reusedTreeRowDropsHighlight_data() {
        return [{tag: "note", source: () => dragSource(tickets)},
                {tag: "notebook", source: () => notebookDrag("d01".padEnd(32, "0"))}]
    }
    function test_reusedTreeRowDropsHighlight(data) {
        const path = folder()
        for (let i = 0; i < 40; ++i) {
            const id = ("d" + String(i).padStart(2, "0")).padEnd(32, "0")
            fixture.writeSyncFile(path, id + ".md", notebook(id, "Extra " + String(i).padStart(2, "0"), {}))
        }
        openTravel(path)
        const tree = control("notebookTree")
        const list = control("notebookTreeList")
        tryVerify(() => tree.visibleRows.length > 40)
        verify(waitForPolish(win))
        verify(list.reuseItems)
        const first = tree.visibleRows.findIndex(row => row.label === "Extra 00")
        verify(first >= 0)
        list.positionViewAtBeginning()
        let row
        tryVerify(() => !!(row = list.itemAtIndex(first)))
        verify(list.height < list.contentHeight, "The tree scrolls: " + list.height + " < " + list.contentHeight)
        verify(hover(row, data.source()))
        verify(highlighted(row))
        const rowId = row.modelData.id
        // The view hands out its oldest pooled row first. How many rows an earlier layout left in
        // the pool depends on the style's row height, and with Fusion they would take every
        // reuse below. Turning reuse off and on again empties the pool, so this row is reused next.
        list.reuseItems = false
        list.reuseItems = true
        let reused = false, shown = 0
        const end = list.originY + list.contentHeight - list.height
        for (let step = 0; step < 200 && list.contentY < end; ++step) {
            list.contentY = Math.min(list.contentY + row.height / 2, end)
            wait(0)
            if (row.visible && row.modelData?.id !== rowId)
                reused = true
            for (let i = 0; i < list.count; ++i) {
                const entry = list.itemAtIndex(i)
                // The row under the pointer keeps its own highlight until the drag moves or leaves.
                if (entry && entry.modelData.id !== rowId && highlighted(entry))
                    ++shown
            }
        }
        fixture.leaveDrag(list)
        verify(reused, "The highlighted row was reused for another notebook")
        compare(shown, 0, "No other row shows the highlight")
    }

    // A failed write shows the error, which the Announcer speaks, and the note stays.
    function test_failureShowsErrorAndKeepsNote() {
        const path = folder()
        openTravel(path)
        openNote(packing)
        fixture.recordAnnouncements(true)
        fixture.setSyncFolderWritable(path, false)
        try {
            verify(win.moveNote(win.current, archive))
            tryVerify(() => !win.pending, 10000)
        } finally {
            fixture.setSyncFolderWritable(path, true)
        }
        const error = control("trashError")
        tryVerify(() => error.visible, 5000, win.trashProblem)
        verify(error.text.startsWith("Faristol could not move “Packing list”."), error.text)
        tryVerify(() => spoken("Faristol could not move “Packing list”."), 5000, JSON.stringify(fixture.announcements()))
        compare(parentOf(path, packing), travel)
        compare(win.notes.get(packing).parent_id, travel)
        compare(win.current.id, packing)
        compare(win.book.id, travel)
    }

    // Move a notebook (issue #100).

    // folder() with Work, an unshared notebook at the top level.
    readonly property string work: "dddddddddddddddddddddddddddddddd"
    function notebookFolder() {
        const path = folder()
        fixture.writeSyncFile(path, work + ".md", notebook(work, "Work", {}))
        return path
    }
    // Waits until the notebook Move dialog is open for the notebook `id`, with nothing chosen.
    function openedNotebookDialog(id) {
        const d = windowObject("moveNotebookDialog")
        tryCompare(d, "opened", true)
        compare(d.notebook.id, id)
        const p = findChild(d.contentItem, "moveNotebookPicker")
        compare(p.currentValue, undefined)
        compare(p.pinnedLabel, "Top level")
        tryVerify(() => p.activeFocus)
        verify(!findChild(d.footer, "moveNotebookConfirm").enabled, "Nothing is chosen")
        verify(!findChild(d.contentItem, "moveNotebookBlocked").visible)
        return d
    }
    // Opens the tree's context menu on the notebook `id`.
    function openTreeMenu(id) {
        const entry = findChild(treeRow(id), "notebookTreeEntry")
        mouseClick(entry, entry.width / 2, entry.height / 2, Qt.RightButton)
        let item
        tryVerify(() => !!(item = findChild(overlayOf(win.contentItem), "treeMoveNotebook")))
        tryCompare(item.menu, "opened", true)
        compare(item.menu.notebookId, id)
        return item.menu
    }
    // Waits until the tree has the focus with its cursor on the notebook `id`.
    function verifyTreeCursor(id) {
        const tree = control("notebookTree")
        tryVerify(() => tree.navigationFocus && tree.cursorId === id
                  && tree.visibleRows[tree.cursorIndex]?.id === id, 5000, tree.cursorId + " " + win.activeFocusItem)
    }
    // Presses Down until the focused picker `p` chooses the notebook `id`.
    function pickWithKeys(p, id) {
        for (let step = 0; step < p.count && p.currentValue !== id; ++step)
            keyClick(Qt.Key_Down)
        compare(p.currentValue, id, "The arrow keys reach the notebook")
    }
    function trail() {
        return win.lineage(win.book).map(part => part.label).join("/")
    }

    // With the keyboard, the tree menu moves the open notebook to the top level. Its open note stays
    // open, and the row keeps the focus. Then Top level is disabled for it.
    function test_treeMenuMovesOpenNotebookToTopLevel() {
        const path = notebookFolder()
        openTravel(path)
        openNote(route)
        compare(trail(), "Travel/Archive")
        const menu = openTreeMenu(archive)
        fixture.recordAnnouncements(true)
        chooseWithKeys(menu, moveBeforeTrash(menu, "treeMoveNotebook", "treeTrashNotebook"))
        const d = openedNotebookDialog(archive)
        const p = findChild(d.contentItem, "moveNotebookPicker")
        compare(d.title, "Move “Archive”")
        compare(p.Accessible.name, "Destination notebook")
        verify(p.pinnedEnabled)
        for (const name of ["searchShortcut", "parentShortcut", "newShortcut", "configureShortcut", "sidebarShortcut", "editShortcut"])
            verify(!windowObject(name).enabled, name)
        keyClick(Qt.Key_Down)
        compare(p.currentValue, "")
        keyClick(Qt.Key_Return)
        tryCompare(d, "visible", false)
        tryVerify(() => parentOf(path, archive) === "" && !win.pending, 10000, win.trashProblem)
        tryVerify(() => trail() === "Archive")
        compare(win.book.id, archive)
        compare(win.book.parent_id, "")
        compare(win.current?.id, route)
        compare(parentOf(path, route), archive)
        const notice = control("trashUndo")
        tryVerify(() => notice.visible)
        compare(notice.text, "Moved “Archive” to the top level")
        tryVerify(() => spoken("Moved “Archive” to the top level"))
        verifyTreeCursor(archive)

        win.chooseNotebookMove(win.bookById(archive), null)
        openedNotebookDialog(archive)
        verify(!p.pinnedEnabled)
        keyClick(Qt.Key_Down)
        compare(p.currentValue, archive, "The keys skip the disabled row")
        keyClick(Qt.Key_Up)
        compare(p.currentValue, archive, "Up does not reach the disabled row")
        const topLevel = findChild(findChild(p, "notebookScopeAllRow"), "notebookScopeEntry")
        compare(topLevel.text, "Top level")
        verify(!topLevel.enabled)
        verify(waitForPolish(win))
        mouseClick(topLevel)
        compare(p.currentValue, archive, "A click does not choose the disabled row")
        keyClick(Qt.Key_Escape)
        tryCompare(d, "visible", false)
        compare(parentOf(path, archive), "")
    }

    // With the keyboard, Cancel closes the dialog after a valid choice, and nothing moves.
    function test_notebookDialogCancel() {
        const path = notebookFolder()
        openTravel(path)
        const before = fixture.readSyncFile(path, archive + ".md")
        win.chooseNotebookMove(win.bookById(archive), null)
        const d = openedNotebookDialog(archive)
        pickWithKeys(findChild(d.contentItem, "moveNotebookPicker"), work)
        verify(findChild(d.footer, "moveNotebookConfirm").enabled)
        const cancel = findChild(d.footer, "moveNotebookCancel")
        for (let step = 0; step < 10 && !cancel.activeFocus; ++step)
            keyClick(Qt.Key_Tab)
        verify(cancel.activeFocus, "Tab reaches Cancel")
        keyClick(Qt.Key_Space)
        tryCompare(d, "visible", false)
        wait(200)
        verify(!win.pending)
        compare(fixture.readSyncFile(path, archive + ".md"), before)
    }

    // Move stays disabled with a reason on the notebook itself, a notebook inside it, its current
    // parent and a shared notebook. A move of an ancestor of the open notebook keeps the open note,
    // and the tree expands to the moved notebook.
    function test_notebookDialogRefusesAndMovesAncestor() {
        const path = notebookFolder()
        openTravel(path)
        openNote(route)
        verify(!win.canMoveNotebookTo(win.bookById(travel), undefined))
        win.chooseNotebookMove(win.bookById(archive), null)
        let d = openedNotebookDialog(archive)
        const p = findChild(d.contentItem, "moveNotebookPicker")
        const ok = findChild(d.footer, "moveNotebookConfirm")
        const blocked = findChild(d.contentItem, "moveNotebookBlocked")
        function refuses(id, reason) {
            p.choose(id)
            verify(!ok.enabled)
            verify(blocked.visible)
            compare(blocked.text, reason)
            compare(ok.Accessible.description, reason)
            verify(!win.moveNotebook(d.notebook, id))
        }
        refuses(travel, "The notebook is already in this notebook.")
        d.close()
        tryCompare(d, "visible", false)

        win.chooseNotebookMove(win.bookById(travel), null)
        d = openedNotebookDialog(travel)
        refuses(travel, "A notebook cannot move into itself.")
        p.setExpanded(travel, true)
        refuses(archive, "A notebook cannot move into a notebook inside it.")
        refuses(shared, "Faristol cannot move notebooks into a shared, encrypted or locked notebook.")
        verify(!win.pending)
        p.choose(work)
        tryVerify(() => ok.enabled)
        verify(!blocked.visible)
        verify(waitForPolish(win))
        mouseClick(ok)
        tryVerify(() => parentOf(path, travel) === work && !win.pending, 10000, win.trashProblem)
        tryVerify(() => trail() === "Work/Travel/Archive")
        compare(win.current?.id, route)
        compare(control("trashUndo").text, "Moved “Travel” to “Work”")
        verifyTreeCursor(travel)
    }

    // The notebook actions menu on the shelf moves a notebook while the tree does not show.
    function test_notebookActionsMenuMovesOnShelf() {
        const path = notebookFolder()
        openWindow(path)
        tryVerify(() => win.onShelf && !win.book && !win.shown(control("notebookTree")))
        const position = win.shelfRows.indexOf(work)
        tryVerify(() => win.focusShelfEntry(position))
        const menu = windowObject("coverMenu")
        const origin = win.activeFocusItem
        menu.show(win.bookById(work), origin, 0, 0)
        tryVerify(() => menu.opened && menu.activeFocus)
        chooseWithKeys(menu, moveBeforeTrash(menu, "moveNotebookCover", "trashNotebookCover"))
        const d = openedNotebookDialog(work)
        const p = findChild(d.contentItem, "moveNotebookPicker")
        verify(!p.pinnedEnabled)
        pickWithKeys(p, travel)
        keyClick(Qt.Key_Return)
        tryVerify(() => parentOf(path, work) === travel && !win.pending, 10000, win.trashProblem)
        verify(!win.book)
        tryVerify(() => !d.visible && win.activeFocusItem?.parent && win.shown(win.activeFocusItem)
                  && win.activeFocusItem !== win.contentItem, 5000, String(win.activeFocusItem))
    }

    // The drag source of the tree row of the notebook `id`.
    function notebookDrag(id) {
        const source = findChild(treeRow(id), "notebookTreeDrag")
        verify(source, "Tree row " + id + " has a drag source")
        return source
    }

    // A notebook dropped on another notebook row moves there. The row highlights only while the drag
    // is over it. The drag carries only the notebook type and offers only a move. The open note in
    // the moved notebook stays open, and the tree shows the notebook inside its new parent.
    function test_treeDropMovesNotebook() {
        const path = notebookFolder()
        openTravel(path)
        openNote(route)
        const source = notebookDrag(archive)
        verify(source.enabled)
        compare(Object.keys(source.mimeData), ["application/x-faristol-notebook"])
        compare(source.Drag.supportedActions, Qt.MoveAction)
        compare(source.Drag.proposedAction, Qt.MoveAction)
        const row = treeRow(work)
        verify(hover(row, source), "The row takes the drag")
        verify(highlighted(row))
        fixture.leaveDrag(row)
        verify(!highlighted(row), "Leaving the row clears the highlight")
        compare(parentOf(path, archive), travel)

        compare(drop(row, source), Qt.MoveAction)
        verify(!highlighted(row), "The drop clears the highlight")
        tryVerify(() => parentOf(path, archive) === work && !win.pending, 10000, win.trashProblem)
        verifyTreeCursor(archive)
        const rows = control("notebookTree").visibleRows, moved = rows.findIndex(entry => entry.id === archive)
        compare(rows[moved].depth, 1)
        compare(rows[moved - 1].id, work, "The tree shows Archive inside Work")
        compare(trail(), "Work/Archive")
        compare(win.current?.id, route)
        verify(win.current.body.includes("Coastal road"))
        compare(parentOf(path, route), archive)
    }

    // A notebook that holds an encrypted note does not move. The reason shows, and the library, the
    // tree and the open note stay as they were.
    function test_treeDropWithEncryptedNoteShowsReason() {
        const path = notebookFolder()
        const secret = "4123456789abcdef0123456789abcdef"
        fixture.writeSyncFile(path, secret + ".md", note(secret, archive, "", "", "2026-11-02T09:00:00.000Z")
            .replace("encryption_cipher_text: ", "encryption_cipher_text: JED01").replace("encryption_applied: 0", "encryption_applied: 1"))
        openTravel(path)
        openNote(route)
        const before = fixture.readSyncFile(path, archive + ".md")
        const row = treeRow(work)
        const rows = JSON.stringify(control("notebookTree").visibleRows)
        compare(drop(row, notebookDrag(archive)), Qt.MoveAction)
        const error = control("trashError")
        tryVerify(() => error.visible && !win.pending, 10000)
        compare(error.text, "Faristol could not move “Archive”. Faristol cannot move this notebook. "
                + "A note or notebook inside it is locked, encrypted or shared.")
        compare(fixture.readSyncFile(path, archive + ".md"), before)
        compare(JSON.stringify(control("notebookTree").visibleRows), rows)
        compare(trail(), "Travel/Archive")
        compare(win.current?.id, route)
    }

    // A notebook drop on the notebook itself, on a notebook inside it, on its parent or on a shared
    // notebook is refused without a highlight. So is a drop of data that is not a notebook.
    function test_treeDropRefusesInvalidNotebookTargets() {
        const path = notebookFolder()
        openTravel(path)
        for (const [id, target] of [[travel, travel], [travel, archive], [archive, travel], [archive, shared]]) {
            const source = notebookDrag(id), row = treeRow(target)
            verify(!hover(row, source), id + " on " + target)
            verify(!highlighted(row))
            fixture.leaveDrag(row)
            compare(drop(row, source), Qt.IgnoreAction)
            verify(!highlighted(row))
        }
        for (const data of ["", "{}", "null", JSON.stringify({id: "x"}), JSON.stringify({id: packing})])
            compare(drop(treeRow(work), {mimeData: {"application/x-faristol-notebook": data}}), Qt.IgnoreAction, data)
        verify(!win.pending)
        compare(parentOf(path, archive), travel)
        compare(parentOf(path, travel), "")
    }

    // A shared notebook, and any notebook while a draft is open, does not start a drag. The editor
    // and the tree refuse a notebook drag that is already under way.
    function test_notebookDragNeedsMovableNotebook() {
        const path = notebookFolder()
        openTravel(path)
        openNote(packing)
        verify(!notebookDrag(shared).enabled)
        const source = notebookDrag(archive)
        verify(source.enabled)
        win.edit(false)
        tryVerify(() => win.editing)
        verify(!source.enabled)
        let area
        tryVerify(() => !!(area = findChild(win.contentItem, "markdownEditorArea")) && area.visible)
        verify(waitForPolish(win))
        const text = area.text
        verify(!hover(area, source), "The editor refuses the drag")
        fixture.leaveDrag(area)
        compare(drop(area, source), Qt.IgnoreAction)
        compare(area.text, text)
        const target = treeRow(work)
        verify(!hover(target, source), "The tree refuses the drag while editing")
        verify(!highlighted(target))
        fixture.leaveDrag(target)
        compare(drop(target, source), Qt.IgnoreAction)
        compare(parentOf(path, archive), travel)
        win.cancelEdit()
        tryVerify(() => !win.editing)
    }

    // A mouse drag on a tree row drags the notebook and does not scroll the list or click the row.
    // A plain click on the same row opens the notebook. The wheel and the scroll bar still scroll the list.
    function test_mouseDragsNotebookWithoutScrolling() {
        const path = notebookFolder()
        for (let i = 0; i < 40; ++i) {
            const id = ("e" + String(i).padStart(2, "0")).padEnd(32, "0")
            fixture.writeSyncFile(path, id + ".md", notebook(id, "Extra " + String(i).padStart(2, "0"), {}))
        }
        openTravel(path)
        const list = control("notebookTreeList")
        tryVerify(() => list.contentHeight > 2 * list.height)
        list.positionViewAtBeginning()
        const id = ("e01").padEnd(32, "0")
        const source = notebookDrag(id), row = treeRow(id)
        const top = list.contentY, x = row.width / 2, y = row.height / 2
        mousePress(row, x, y)
        mouseMove(row, x, y - 30, -1, Qt.LeftButton)
        mouseMove(row, x, y - 60, -1, Qt.LeftButton)
        verify(source.dragging, "A move past the drag distance drags the notebook")
        mouseRelease(row, x, y - 60)
        tryVerify(() => !source.dragging)
        wait(50)
        compare(list.contentY, top)
        compare(win.book.id, travel, "The drag did not click the row")
        verify(source.enabled)
        mouseClick(row, x, y)
        tryVerify(() => win.book?.id === id && !win.pending, 5000, "A click opens the notebook")
        list.positionViewAtBeginning()
        mouseWheel(list, list.width / 2, list.height / 2, 0, -120)
        tryVerify(() => list.contentY > top, 5000, "The wheel scrolls the tree")
        const bar = control("notebookTree").Controls.ScrollBar.vertical
        tryCompare(bar, "visible", true)
        const thumb = bar.topPadding + bar.availableHeight * (bar.visualPosition + bar.visualSize / 2)
        mouseDrag(bar, bar.width / 2, thumb, 0, bar.height - thumb - 1)
        tryVerify(() => list.atYEnd, 5000, "The scroll bar scrolls the tree")
    }

    // Both notebook menus say why a shared notebook cannot move, and a draft or a running change
    // refuses every move.
    function test_notebookMoveReasons() {
        const path = notebookFolder()
        openTravel(path)
        openNote(packing)
        const reason = "Faristol cannot move an encrypted, locked or shared notebook."
        compare(win.notebookMoveReason(win.bookById(shared)), reason)
        const tree = openTreeMenu(shared)
        const covers = windowObject("coverMenu")
        function refuses(menu, name) {
            const move = menuItem(menu, name)
            verify(move.visible && !move.enabled, name)
            compare(move.Accessible.description, reason)
            compare(move.Controls.ToolTip.text, reason)
            menu.close()
            tryCompare(menu, "visible", false)
        }
        refuses(tree, "treeMoveNotebook")
        covers.show(win.bookById(shared), control("readerScroll"), 0, 0)
        tryCompare(covers, "opened", true)
        refuses(covers, "moveNotebookCover")

        const row = win.bookById(archive)
        verify(win.canMoveNotebookTo(row, ""))
        win.pending = true
        compare(win.notebookMoveReason(row), "Wait until Faristol finishes the current change.")
        verify(!win.moveNotebook(row, ""))
        win.pending = false
        win.edit(false)
        tryVerify(() => win.editing)
        compare(win.notebookMoveReason(row), "Save or cancel the draft before you move a notebook.")
        verify(!win.moveNotebook(row, ""))
        win.cancelEdit()
        tryVerify(() => !win.editing)
        compare(parentOf(path, archive), travel)
    }

    // An unconfirmed notebook move is sent once more with its key. A failure shows its reason, and
    // the window stays busy until every kind of request has ended.
    function test_notebookMoveRetriesOnceThenFails() {
        const path = notebookFolder()
        openTravel(path)
        const key = "0000000000000000000000000000beef", other = "0000000000000000000000000000cafe"
        const operation = {notebook: true, id: archive, title: "Archive", notebookId: "", retryKey: key, retried: false,
                           focus: {list: "", index: -1}}
        win.moveRequests = {[key]: operation}
        win.pending = true
        win.finishMove(key, {ok: false, unconfirmed: true, reason: "unconfirmed"})
        verify(win.moveRequests[key].retried)
        verify(win.pending)
        tryVerify(() => parentOf(path, archive) === "" && !win.pending, 10000, win.trashProblem)
        verify(!(key in win.moveRequests))

        win.moveRequests = {[key]: Object.assign({}, operation, {retried: true}), [other]: operation}
        win.pending = true
        win.finishMove(key, {ok: false, unconfirmed: true, title: "Archive", reason: "Faristol could not confirm that the move finished."})
        verify(win.pending, "Another request still runs")
        compare(win.trashProblem, "Faristol could not move “Archive”. Faristol could not confirm that the move finished.")
        tryVerify(() => control("trashError").visible)
        win.finishMove(other, {ok: false, unconfirmed: false, reason: "No."})
        verify(!win.pending)
        compare(win.trashProblem, "Faristol could not move “Archive”. No.")
    }
}
