import QtQuick
import QtQuick.Controls as C
import QtTest
import com.canpicasoft.faristol.library
import "../src" as Faristol

TestCase {
    id: test
    name: "Scratchpad"
    when: windowShown

    // qmllint disable unqualified
    readonly property var fixture: harnessFixture
    readonly property var service: harnessService
    readonly property var scratchFixture: harnessScratchpad
    // qmllint enable unqualified

    property var win
    readonly property string documentName: "warranty.pdf"
    readonly property string folderId: "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
    readonly property string noteId: "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"

    Component { id: faristol; Faristol.Main {} }

    function openWindow() {
        win = faristol.createObject(test)
        verify(win)
        win.requestActivate()
        tryCompare(win, "active", true)
        verify(waitForPolish(win))
    }

    function closeWindow() {
        if (win) {
            win.destroy()
            win = null
            wait(0)
        }
    }

    function init() {
        fixture.clearSettings()
    }

    function cleanup() {
        closeWindow()
        verify(scratchFixture.restartScratchpadFixture(true))
    }

    function control(name, root = win.contentItem) {
        const item = findChild(root, name)
        verify(item, name)
        return item
    }

    // The application menu (open) and one of its items; a menu item reads as visible only while
    // its menu is open.
    function openAppMenu() {
        const button = findChild(win.contentItem, "appMenuButton")
        verify(button && button.visible, "The application menu button shows")
        const menu = findChild(button, "appMenu")
        verify(waitForPolish(win))
        mouseClick(button)
        tryCompare(menu, "opened", true)
        return menu
    }
    function appMenuItem(menu, name) {
        const found = Array.from({length: menu.count}, (_, index) => menu.itemAt(index)).find(entry => entry?.objectName === name)
        verify(found, "Missing menu item: " + name)
        return found
    }
    function click(name) {
        const button = control(name)
        tryVerify(() => button.visible && button.enabled, 5000, name)
        verify(waitForPolish(win))
        mouseClick(button)
    }

    function keyboardOpen(name) {
        const button = control(name)
        verify(button.visible && button.enabled && button.activeFocusOnTab)
        for (let moves = 0; moves < 50 && !button.activeFocus; moves++)
            keyClick(Qt.Key_Tab)
        verify(button.activeFocus, name + " is reachable by Tab")
        keyClick(Qt.Key_Space)
        tryCompare(win, "librarySource", LibrarySource.Scratchpad)
        compare(win.book.title, "Scratchpad")
        compare(win.book.parent_id, "")
    }

    function saveDraftWithFile() {
        tryCompare(win, "editing", true)
        control("draftTitle").text = "Temporary notes"
        const body = control("draftBody")
        body.text = "A quick reminder."
        const editor = control("markdownEditorArea")
        verify(waitForPolish(win))
        const end = editor.positionToRectangle(editor.length)
        verify(fixture.dragFiles(editor, end.x + 1, end.y + end.height / 2,
                                 [String(fixture.attachmentFileUrl(documentName))], true),
               "The visible editor accepts the file drop")
        tryCompare(win, "attaching", false)
        verify(body.text.includes("[" + documentName + "](:/"), win.problem)
        click("saveDraft")
        tryCompare(win, "editing", false)
        verify(win.current.body.startsWith("A quick reminder."))
    }

    function openDocument() {
        const reader = control("readerScroll")
        tryVerify(() => !!findChild(reader, "noteAttachment"))
        const card = control("noteAttachment", reader)
        tryCompare(card, "name", documentName)
        tryVerify(() => card.resource?.state === "ready")
        fixture.handoff = ""
        mouseClick(control("noteAttachmentOpen", card))
        tryVerify(() => fixture.handoff.startsWith("file://"))
        verify(scratchFixture.scratchpadAttachmentMatches(fixture.handoff, String(fixture.attachmentFileUrl(documentName))),
               "Open uses the private stored attachment with its original filename and exact bytes")
    }

    function test_notesAndAttachmentsSurviveUntilTempRemoval() {
        openWindow()
        verify(win.firstRun)
        keyboardOpen("firstRunScratchpad")
        verify(win.emptyNotebook)
        const menu = openAppMenu()
        verify(!appMenuItem(menu, "importAction").visible, "The Scratchpad offers no Import")
        menu.close()
        tryCompare(menu, "visible", false)
        click("writeFirstNote")
        saveDraftWithFile()
        const savedId = win.current.id
        const savedTitle = win.current.title
        const savedBody = win.current.body
        openDocument()

        closeWindow()
        verify(scratchFixture.restartScratchpadFixture(false))
        openWindow()
        keyboardOpen("firstRunScratchpad")
        tryVerify(() => win.current?.id === savedId)
        compare(win.current.title, savedTitle)
        compare(win.current.body, savedBody)
        openDocument()

        click("editNoteAction")
        tryCompare(win, "editing", true)
        control("draftBody").text += "\n\nEdited after restart."
        click("saveDraft")
        tryCompare(win, "editing", false)
        verify(win.current.body.includes("Edited after restart."), win.current.body)
        click("deleteScratchNote")
        const dialog = win.contentData.find(item => item.objectName === "deleteScratchDialog")
        verify(dialog)
        tryCompare(dialog, "opened", true)
        mouseClick(dialog.standardButton(C.Dialog.Yes))
        tryCompare(win, "emptyNotebook", true)
        tryCompare(dialog, "visible", false)
        click("libraryAction")
        verify(win.firstRun)
        keyboardOpen("firstRunScratchpad")
        verify(!win.notes.has(savedId))

        // Leave one saved note with a link for the simulated OS cleanup.
        click("writeFirstNote")
        saveDraftWithFile()
        const removedId = win.current.id
        const resource = /:\/(\w{32})/.exec(win.current.body)[1]
        openDocument()
        const removedFile = fixture.handoff

        closeWindow()
        verify(scratchFixture.restartScratchpadFixture(true))
        openWindow()
        keyboardOpen("firstRunScratchpad")
        verify(win.emptyNotebook)
        verify(!win.notes.has(removedId))
        verify(win.current === null)
        compare(win.viewLibrary.resource(resource).state, "failed")
        verify(!fixture.attachmentFile(removedFile).exists)
    }

    function test_sidebarAndIsolationAcrossSources() {
        const sync = fixture.makeSyncFolder('{"version":3}')
        fixture.writeSyncFile(sync, folderId + ".md", "Fixture notebook\n\nid: " + folderId + "\ntype_: 2")
        const before = fixture.syncFolderSnapshot(sync)
        openWindow()
        verify(win.openSyncFolder(sync))
        tryVerify(() => win.books.has(folderId))
        win.openBook(win.books.get(folderId))
        compare(win.book.id, folderId)
        keyboardOpen("toolbarScratchpad")
        click("writeFirstNote")
        saveDraftWithFile()
        const savedId = win.current.id
        compare(fixture.syncFolderSnapshot(sync), before)

        click("libraryAction")
        compare(win.librarySource, LibrarySource.Folder)
        verify(win.books.has(folderId))
        verify(!win.notes.has(savedId))

        const serviceBody = "Loopback fixture."
        fixture.reset({
            id: noteId, parent_id: folderId, title: "Joplin note", body: serviceBody,
            updated_time: 100, markup_language: 1, encryption_applied: 0,
            is_locked: 0, deleted_time: 0, share_id: ""
        }, {}, [], false)
        service.connectLibrary("fixture", fixture.port)
        tryCompare(win, "serviceLibrary", true)
        tryVerify(() => win.books.has(folderId) && win.notes.has(noteId))
        win.openBook(win.books.get(folderId))
        tryVerify(() => !win.pending && win.current?.body === serviceBody)
        click("libraryAction")
        keyboardOpen("shelfScratchpad")
        tryVerify(() => win.current?.id === savedId)
        verify(!win.books.has(folderId))
        verify(!win.notes.has(noteId))
        openDocument()
        click("editNoteAction")
        tryCompare(win, "editing", true)
        saveDraftWithFile()
        const writes = fixture.requests.filter(request => ["POST", "PUT", "PATCH", "DELETE"].includes(request.method))
        compare(writes, [])
        compare(fixture.syncFolderSnapshot(sync), before)
        click("libraryAction")
        verify(win.serviceLibrary)
        verify(!win.notes.has(savedId))
        compare(win.resumeNote?.id, noteId)
    }
}
