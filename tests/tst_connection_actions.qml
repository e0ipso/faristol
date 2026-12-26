import QtQuick
import QtQuick.Controls as Controls
import QtTest
import com.canpicasoft.faristol.library
import "../src" as Faristol
import "../src/Sample.js" as Sample

TestCase {
    id: test
    name: "ConnectionActions"
    when: windowShown

    // connectedtest.cpp exposes the harness objects as context properties.
    // Holding them here lets the tests reach them through the TestCase.
    // qmllint disable unqualified
    readonly property var service: harnessService
    readonly property var fixture: harnessFixture
    // qmllint enable unqualified

    property var win
    readonly property string noteId: "11111111111111111111111111111111"
    readonly property string folderId: "22222222222222222222222222222222"
    readonly property string deniedProblem: "Joplin denied access to the note details. Open the note in Joplin or check your connection."

    Component { id: faristol; Faristol.Main {} }

    SignalSpy { id: openFailed; target: test.service; signalName: "noteOpenFailed" }

    function init() {
        fixture.reset({
            id: noteId, parent_id: folderId, title: "Known title", body: "Original Markdown",
            updated_time: 1711972800000, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        }, {}, [], false)
        openFailed.clear()
        // The tests start in the injected fixture library; Faristol itself never opens it (JOPL-0105).
        win = faristol.createObject(test, {fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        verify(win)
    }

    function cleanup() {
        if (win)
            win.destroy()
        // A failed test must not leave a sync folder configured for the next one.
        fixture.clearSettings()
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

    function overlayOf(content: Item): Item {
        return content.Controls.Overlay.overlay
    }

    function overlay() {
        return overlayOf(win.contentItem)
    }

    function clickVisibleText(text, root = win.contentItem) {
        let item
        tryVerify(() => !!(item = findVisibleItem(root, child => child.text === text)), 5000, text)
        verify(waitForPolish(win), text)
        mouseClick(item)
    }

    function dialog(title) {
        for (let i = 0; i < win.contentData.length; ++i) {
            const child = win.contentData[i]
            if (child instanceof Controls.Dialog && child.title === title)
                return child
        }
        return null
    }

    function tokenField() {
        return findVisibleItem(overlay(), item => item.placeholderText === "Authorization token")
    }

    function portField() {
        return findVisibleItem(overlay(), item => item instanceof Controls.SpinBox)
    }

    // The shelf toolbar shows the connection action; inside a notebook it is in the application menu.
    function openConnectionDialog() {
        if (win.book) {
            const menu = openAppMenu()
            clickMenuItem(menu, menuItem(menu, "appMenuConnection"))
        } else {
            clickVisibleText(win.firstRun ? "Connect to Joplin service"
                             : win.serviceLibrary ? "Joplin connection" : "Connect Joplin")
        }
        const popup = dialog("Connect to local Joplin")
        verify(popup)
        tryCompare(popup, "opened", true)
        verify(tokenField())
        verify(portField())
        return popup
    }

    function connectThroughDialog() {
        const popup = openConnectionDialog()
        portField().value = fixture.port
        tokenField().text = "fixture"
        clickVisibleText("Connect", overlay())
        tryCompare(popup, "visible", false)
        verify(win.serviceLibrary)
        tryCompare(win, "searchState", "complete")
    }

    function appMenuButton() {
        const button = findChild(win.contentItem, "appMenuButton")
        verify(button, "Missing control: appMenuButton")
        return button
    }
    function openAppMenu() {
        const button = appMenuButton()
        verify(button.visible, "The application menu button shows")
        const menu = findChild(button, "appMenu")
        verify(menu, "Missing menu: appMenu")
        verify(waitForPolish(win))
        mouseClick(button)
        tryCompare(menu, "opened", true)
        return menu
    }
    // A menu item reads as visible only while its menu is open.
    function menuItem(menu, name) {
        const found = Array.from({length: menu.count}, (_, index) => menu.itemAt(index)).find(entry => entry?.objectName === name)
        verify(found, "Missing menu item: " + name)
        return found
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
    // Whether the application menu offers Disconnect.
    function disconnectShown() {
        const menu = openAppMenu()
        const shown = menuItem(menu, "disconnectAction").visible
        closeMenu(menu)
        return shown
    }
    // Disconnect from the application menu, as a user does. The menu runs the action after it
    // has closed, which can be after its visible changes, for example on macOS without a transition.
    // With a changed draft, Disconnect first asks to discard it.
    function clickDisconnect() {
        const menu = openAppMenu()
        clickMenuItem(menu, menuItem(menu, "disconnectAction"))
        tryVerify(() => !win.serviceLibrary || dialog("Discard this draft?")?.visible, 5000,
                  "Disconnect closed the service library or asks about the draft")
    }
    // Disconnect with the keyboard only: Tab to the application menu, open it, and choose Disconnect.
    function disconnectWithKeyboard() {
        const button = tabUntil(item => item === appMenuButton(), "The application menu")
        keyClick(Qt.Key_Space)
        const menu = findChild(button, "appMenu")
        tryCompare(menu, "opened", true)
        const entry = menuItem(menu, "disconnectAction")
        for (let step = 0; step <= menu.count && menu.itemAt(menu.currentIndex) !== entry; ++step)
            keyClick(Qt.Key_Down)
        compare(menu.itemAt(menu.currentIndex), entry, "Disconnect is reachable with the arrow keys")
        keyClick(Qt.Key_Return)
        tryCompare(menu, "visible", false)
        tryVerify(() => !win.serviceLibrary || dialog("Discard this draft?")?.visible, 5000,
                  "Disconnect closed the service library or asks about the draft")
    }

    function readSampleNote() {
        const book = win.books.rows().find(b => b.id === "proc")
        win.openBook(book)
        tryVerify(() => !win.pending && !!win.current)
        const id = win.current.id
        win.home()
        compare(win.resumeNote.id, id)
        return id
    }

    function editFixtureNote(body) {
        win.openBook(win.books.rows().find(book => book.id === folderId))
        tryVerify(() => !win.pending && win.current?.id === noteId)
        win.edit(false)
        verify(win.editing)
        const draft = findChild(win.contentItem, "draftBody")
        draft.text = body
        verify(win.draftChanged)
        return draft
    }

    // JOPL-0105: Disconnect never loads the fixture library. With no library open, the
    // first-run state shows (JOPL-0104).
    function verifyNoLibraryAfterDisconnect() {
        verify(!win.serviceLibrary)
        compare(win.librarySource, LibrarySource.None)
        verify(win.firstRun)
        compare(win.sourceName, "")
        verify(!findVisibleItem(win.contentItem, item => item.text === "Sample library"))
        compare(win.books.count, 0)
        compare(win.notes.count, 0)
        verify(!win.book)
        verify(!win.current)
        compare(win.resumeNote, null)
        verify(!disconnectShown())
    }

    function test_disconnectShowsFirstRun() {
        readSampleNote()
        verify(!disconnectShown())
        connectThroughDialog()
        compare(win.sourceName, "Local Joplin")
        verify(disconnectShown())

        win.openBook(win.books.rows().find(book => book.id === folderId))
        tryVerify(() => !win.pending && win.current?.id === noteId)
        clickDisconnect()
        verifyNoLibraryAfterDisconnect()
        verify(!dialog("Discard this draft?").visible)
    }

    function test_disconnectForgetsToken() {
        connectThroughDialog()
        clickDisconnect()
        verify(!win.serviceLibrary)

        // The service no longer holds the token, so the fixture rejects the request.
        service.loadNote(noteId, 7)
        tryCompare(openFailed, "count", 1)
        compare(openFailed.signalArguments[0][1], deniedProblem)

        const popup = openConnectionDialog()
        compare(tokenField().text, "")
        const connect = findVisibleItem(overlay(), item => item.text === "Connect")
        verify(!connect.enabled)
        tokenField().text = "fixture"
        clickVisibleText("Connect", overlay())
        tryCompare(popup, "visible", false)
        verify(win.serviceLibrary)
    }

    function test_disconnectWithDirtyDraftAsks_data() {
        return [{tag: "cancel", discard: false}, {tag: "discard", discard: true}]
    }

    function test_disconnectWithDirtyDraftAsks(data) {
        readSampleNote()
        connectThroughDialog()
        const draft = editFixtureNote("Unsaved edit")
        clickDisconnect()
        const prompt = dialog("Discard this draft?")
        tryCompare(prompt, "opened", true)
        verify(win.serviceLibrary)
        verify(win.editing)

        if (data.discard) {
            clickVisibleText("Discard", overlay())
            tryCompare(prompt, "visible", false)
            verify(!win.editing)
            verifyNoLibraryAfterDisconnect()
            compare(fixture.storedNote().body, "Original Markdown")
        } else {
            clickVisibleText("Cancel", overlay())
            tryCompare(prompt, "visible", false)
            verify(win.serviceLibrary)
            verify(win.editing)
            compare(draft.text, "Unsaved edit")
            compare(win.current.id, noteId)
            compare(win.sourceName, "Local Joplin")
            verify(!win.disconnecting)
        }
    }

    function test_disconnectWithKeyboard() {
        connectThroughDialog()
        disconnectWithKeyboard()
        tryCompare(win, "serviceLibrary", false)
        verifyNoLibraryAfterDisconnect()
    }

    // Tabs until the active focus item matches, so each step uses only the keyboard.
    function tabUntil(matches, description) {
        verify(waitForPolish(win))
        for (let step = 0; step < 40 && !matches(win.activeFocusItem); ++step)
            keyClick(Qt.Key_Tab)
        verify(matches(win.activeFocusItem), description + " is in the tab order, focus is on " + win.activeFocusItem)
        return win.activeFocusItem
    }

    // On the first-run page, the page's own action connects (JOPL-0104).
    function connectionActionFocused(item) {
        return item?.objectName === "connectServiceAction" || item?.objectName === "connectionAction"
    }

    function connectWithKeyboard(enterPort) {
        tabUntil(connectionActionFocused, "Connect Joplin")
        keyClick(Qt.Key_Space)
        const popup = dialog("Connect to local Joplin")
        tryCompare(popup, "opened", true)
        tryCompare(tokenField(), "activeFocus", true)
        compare(tokenField().text, "", "The dialog never shows a token")
        typeText("fixture")
        if (enterPort) {
            const port = portField()
            for (let step = 0; step < 5 && !port.contentItem.activeFocus; ++step)
                keyClick(Qt.Key_Tab)
            verify(port.contentItem.activeFocus, "The port field follows the token field")
            keyClick(Qt.Key_A, Qt.ControlModifier)
            typeText(String(fixture.port))
        }
        keyClick(Qt.Key_Return)
        tryCompare(popup, "visible", false)
        verify(win.serviceLibrary)
        compare(win.sourceName, "Local Joplin")
        compare(win.connectedPort, fixture.port)
        tryCompare(win, "searchState", "complete")
    }

    // One keyboard-only session across the connected flow: connect, browse, read, search
    // with a folded accent, edit, save, disconnect, then restart and connect with the stored port.
    function test_keyboardOnlyConnectedJourney() {
        win.destroy()
        fixture.clearSettings()
        fixture.reset({
            id: noteId, parent_id: folderId, title: "Rice dishes", body: "Arròs negre needs **squid ink**.",
            updated_time: 1711972800000, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        }, {}, [], false)
        win = faristol.createObject(test)
        verify(win)
        win.requestActivate()
        tryCompare(win, "active", true)

        connectWithKeyboard(true)
        const pings = fixture.requests.filter(request => request.path === "/ping").length

        tabUntil(item => !!item?.artwork && item.modelData?.id === folderId, "Connected notebook cover")
        keyClick(Qt.Key_Return)
        tryVerify(() => win.book?.id === folderId && !win.pending && win.current?.id === noteId)
        tryVerify(() => win.activeFocusItem?.row?.note?.id === noteId, 5000, "The open note's sidebar row has focus")

        keyClick(Qt.Key_K, Qt.ControlModifier)
        const field = findChild(win.contentItem, "searchField")
        tryCompare(field, "activeFocus", true)
        typeText("arros")
        tryCompare(win, "query", "arros")
        tryCompare(findChild(win.contentItem, "searchResultCount"), "text", "1 result")
        keyClick(Qt.Key_Return)
        tryCompare(win, "searchActive", false)
        tryVerify(() => win.current?.id === noteId && !win.pending)

        keyClick(Qt.Key_F2)
        tryCompare(win, "editing", true)
        const draft = findChild(win.contentItem, "draftBody")
        tryCompare(draft, "activeFocus", true)
        keyClick(Qt.Key_End, Qt.ControlModifier)
        typeText(" Serve hot.")
        verify(win.draftChanged)
        keyClick(Qt.Key_S, Qt.ControlModifier)
        tryVerify(() => !win.editing && !win.pending)
        const saved = "Arròs negre needs **squid ink**. Serve hot."
        compare(fixture.storedNote().body, saved)
        compare(win.current.body, saved)
        compare(win.confirmation, "Saved")
        tryVerify(() => win.activeFocusItem?.row?.note?.id === noteId, 5000, "Focus returns to the saved note's row")

        disconnectWithKeyboard()
        tryCompare(win, "serviceLibrary", false)
        verifyNoLibraryAfterDisconnect()
        tryVerify(() => win.activeFocusItem?.objectName === "chooseSyncFolder", 5000, "Focus lands on the first-run action, not " + win.activeFocusItem)

        // After a restart the successful port is remembered and the token is not,
        // so only the token is typed again.
        win.destroy()
        win = faristol.createObject(test)
        verify(win)
        win.requestActivate()
        tryCompare(win, "active", true)
        compare(win.librarySource, LibrarySource.None)
        connectWithKeyboard(false)
        compare(fixture.requests.filter(request => request.path === "/ping").length, pings + 1)
        compare(fixture.unexpectedConnections, 0)
    }

    function typeText(text) {
        for (const character of text)
            keyClick(character)
    }

    function connectAttempted() {
        return fixture.requests.some(request => request.path === "/ping")
    }

    function test_returnInTokenFieldConnects_data() {
        return [{tag: "return", key: Qt.Key_Return}, {tag: "enter", key: Qt.Key_Enter}]
    }

    function test_returnInTokenFieldConnects(data) {
        const popup = openConnectionDialog()
        portField().value = fixture.port
        tryCompare(tokenField(), "activeFocus", true)
        typeText("fixture")
        compare(tokenField().text, "fixture")
        keyClick(data.key)
        tryCompare(popup, "visible", false)
        verify(win.serviceLibrary)
        verify(connectAttempted())
    }

    function test_returnInPortFieldConnects_data() {
        return [{tag: "return", key: Qt.Key_Return}, {tag: "enter", key: Qt.Key_Enter}]
    }

    function test_returnInPortFieldConnects(data) {
        const popup = openConnectionDialog()
        tokenField().text = "fixture"
        const port = portField()
        port.contentItem.forceActiveFocus(Qt.TabFocusReason)
        port.contentItem.selectAll()
        typeText(String(fixture.port))
        keyClick(data.key)
        tryCompare(popup, "visible", false)
        verify(win.serviceLibrary)
        compare(win.connectedPort, fixture.port)
        verify(connectAttempted())
    }

    function test_returnWithBlankTokenDoesNotConnect_data() {
        return [
            {tag: "empty token, token field", token: "", inPort: false},
            {tag: "blank token, token field", token: "   ", inPort: false},
            {tag: "empty token, port field", token: "", inPort: true},
            {tag: "blank token, port field", token: "   ", inPort: true}
        ]
    }

    function test_returnWithBlankTokenDoesNotConnect(data) {
        const popup = openConnectionDialog()
        portField().value = fixture.port
        tokenField().text = data.token
        if (data.inPort)
            portField().contentItem.forceActiveFocus(Qt.TabFocusReason)
        else
            tokenField().forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_Return)
        keyClick(Qt.Key_Enter)
        verify(!win.pending)
        verify(popup.opened)
        verify(!win.serviceLibrary)
        compare(fixture.requests.length, 0)
    }

    function test_escapeCancelsConnectDialog() {
        const popup = openConnectionDialog()
        tryCompare(tokenField(), "activeFocus", true)
        typeText("fixture")
        keyClick(Qt.Key_Escape)
        tryCompare(popup, "visible", false)
        verify(!win.serviceLibrary)
        verify(!win.pending)
        compare(fixture.requests.length, 0)
    }

    function test_portFieldHasAccessibleName() {
        openConnectionDialog()
        const label = findVisibleItem(overlay(), item => item instanceof Controls.Label && item.text === "Local port")
        verify(label)
        compare(portField().Accessible.name, label.text)
        compare(tokenField().Accessible.name, "Authorization token")
    }

    function findItem(item, matches) {
        if (matches(item))
            return item
        for (const child of item.children) {
            const match = findItem(child, matches)
            if (match)
                return match
        }
        return null
    }

    function connectionAction() {
        const action = findChild(win.contentItem, "connectionAction")
        verify(action)
        return action
    }

    // The shelf toolbar shows the connection action, as in the Library design. Inside a notebook
    // it is in the application menu, with Disconnect.
    function verifyActions(state, connectionText, connectionShown, disconnectShown) {
        verify(waitForPolish(win))
        const onShelf = !win.book
        const toolbar = connectionAction()
        compare(toolbar.visible, connectionShown && onShelf, state + ": toolbar connection action visibility")
        const menu = openAppMenu()
        const inMenu = menuItem(menu, "appMenuConnection")
        compare(inMenu.visible, connectionShown && !onShelf, state + ": menu connection action visibility")
        if (connectionShown) {
            const connection = onShelf ? toolbar : inMenu
            compare(connection.text, connectionText, state + ": connection action text")
            verify(connection.enabled, state + ": connection action enabled")
        }
        const disconnect = menuItem(menu, "disconnectAction")
        compare(disconnect.visible, disconnectShown, state + ": Disconnect visibility")
        if (disconnectShown)
            verify(disconnect.enabled, state + ": Disconnect enabled")
        closeMenu(menu)
    }

    // JOPL-0105 replaces JOPL-0119: edits made in the fixture library before Connect never come
    // back after Disconnect, because Disconnect never reloads that library.
    function test_disconnectNeverReloadsFixtureEdits() {
        win.openBook(win.books.rows().find(book => book.id === "proc"))
        tryVerify(() => !win.pending && !!win.current)
        win.edit(false)
        verify(win.editing)
        findChild(win.contentItem, "draftBody").text = "Edited sample body"
        win.save()
        tryVerify(() => !win.editing && !win.pending)
        compare(win.current.body, "Edited sample body")
        win.home()

        connectThroughDialog()
        clickDisconnect()
        tryCompare(win, "serviceLibrary", false)
        verifyNoLibraryAfterDisconnect()
        wait(50)
        compare(win.librarySource, LibrarySource.None, "No fixture libraryReady arrives later")
        compare(win.books.count, 0)
    }

    // JOPL-0111: with a configured sync folder, Disconnect switches back to that folder's
    // library. These helpers write a small folder the way Joplin's File system sync target does.
    readonly property string folderBook: "f123456789abcdef0123456789abcdef"
    readonly property string folderNote: "e123456789abcdef0123456789abcdef"
    readonly property string laterNote: "d123456789abcdef0123456789abcdef"

    function syncItem(title, body, props) {
        const lines = [title, ""]
        if (body)
            lines.push(body, "")
        for (const key of Object.keys(props))
            lines.push(key + ": " + props[key])
        return lines.join("\n")
    }

    function syncNotebook(id, title) {
        return syncItem(title, "", {
            id: id, created_time: "2026-11-01T09:00:00.000Z", updated_time: "2026-11-01T09:00:00.000Z",
            user_created_time: "", user_updated_time: "", encryption_cipher_text: "", encryption_applied: 0,
            parent_id: "", is_shared: 0, share_id: "", master_key_id: "", icon: "", deleted_time: 0, type_: 2
        })
    }

    function syncNote(id, parent, title, body) {
        return syncItem(title, body, {
            id: id, parent_id: parent, created_time: "2026-11-01T09:00:00.000Z", updated_time: "2026-11-02T09:00:00.000Z",
            is_conflict: 0, latitude: "0.00000000", author: "", source_url: "", is_todo: 0, todo_due: 0,
            todo_completed: 0, source: "joplin-desktop", markup_language: 1, encryption_cipher_text: "",
            encryption_applied: 0, is_shared: 0, share_id: "", conflict_original_id: "", deleted_time: 0, type_: 1
        })
    }

    // Opens a new window on a configured sync folder, as Faristol does at start.
    function openFolderWindow() {
        win.destroy()
        fixture.clearSettings()
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"}))
        fixture.writeSyncFile(path, folderBook + ".md", syncNotebook(folderBook, "Field notes"))
        fixture.writeSyncFile(path, folderNote + ".md", syncNote(folderNote, folderBook, "Trail log", "Folder body"))
        fixture.setSetting("Connection/syncFolder", path)
        win = faristol.createObject(test)
        verify(win)
        win.requestActivate()
        tryCompare(win, "active", true)
        tryVerify(() => win.books.count > 0)
        compare(win.librarySource, LibrarySource.Folder)
        return path
    }

    function verifyFolderLibraryAfterDisconnect(noteIds) {
        tryVerify(() => win.librarySource === LibrarySource.Folder && win.notes.count === noteIds.length, 5000,
                  "The sync folder library loads again")
        verify(!win.serviceLibrary)
        verify(!win.firstRun)
        compare(win.problem, "")
        compare(win.books.rows().map(row => row.id), [folderBook])
        compare(win.notes.rows().map(row => row.id).sort(), noteIds.slice().sort())
        verify(!win.books.rows().some(row => Sample.books.some(sample => sample.id === row.id)), "No sample notebook")
        verify(!win.books.rows().some(row => row.id === folderId), "No service notebook")
        compare(win.sourceName, "Sync folder")
        const name = findChild(win.contentItem, "libraryName")
        verify(name.visible && name.text.startsWith("Sync folder · "), "The status bar names the folder: " + name.text)
        compare(name.Accessible.description, fixture.settingsValues()["Connection/syncFolder"])
        verify(!findVisibleItem(win.contentItem, item => item.text === "Sample library"))
        verify(!disconnectShown())
    }

    // The first-run state offers the service from its own action (JOPL-0104). The toolbar does
    // not repeat it there, so the page has one place for each choice.
    function verifyFirstRunActions(state) {
        verify(win.firstRun, state + ": first-run state")
        verifyActions(state, "", false, false)
        const connect = findChild(win.contentItem, "connectServiceAction")
        verify(connect, state + ": first-run connect action")
        verify(connect.visible, state + ": first-run connect action visibility")
        verify(connect.enabled, state + ": first-run connect action enabled")
    }

    // The connected states are reached through the dialog, as a user does.
    function verifyConnectedActions() {
        connectThroughDialog()
        verifyActions("connected shelf", "Joplin connection", true, true)
        win.openBook(win.books.rows().find(book => book.id === folderId))
        tryVerify(() => !win.pending && win.current?.id === noteId)
        verifyActions("connected notebook", "Joplin connection", true, true)
    }

    // JOPL-0113: with a sync folder configured, the folder shelf offers Connect and Disconnect
    // returns to that shelf (JOPL-0111).
    function test_connectionActionVisibilityWithSyncFolder() {
        openFolderWindow()
        verifyActions("folder shelf", "Connect Joplin", true, false)

        win.openBook(win.books.rows().find(book => book.id === folderBook))
        tryVerify(() => !win.pending && win.book?.id === folderBook && win.current?.id === folderNote)
        verifyActions("folder notebook", "", false, false)
        win.home()
        verifyActions("folder shelf again", "Connect Joplin", true, false)

        verifyConnectedActions()
        clickDisconnect()
        verifyFolderLibraryAfterDisconnect([folderNote])
        verifyActions("folder shelf after Disconnect", "Connect Joplin", true, false)
    }

    // JOPL-0113: with no sync folder, Faristol starts in the first-run state and Disconnect
    // returns to it (JOPL-0111).
    function test_connectionActionVisibilityWithoutSyncFolder() {
        win.destroy()
        fixture.clearSettings()
        win = faristol.createObject(test)
        verify(win)
        compare(win.librarySource, LibrarySource.None)
        verifyFirstRunActions("first run")

        verifyConnectedActions()
        clickDisconnect()
        verifyNoLibraryAfterDisconnect()
        verifyFirstRunActions("first run after Disconnect")
    }

    function test_disconnectReopensTheSyncFolder() {
        const path = openFolderWindow()
        compare(win.sourceName, "Sync folder")
        connectThroughDialog()
        compare(win.sourceName, "Local Joplin")
        win.openBook(win.books.rows().find(book => book.id === folderId))
        tryVerify(() => !win.pending && win.current?.id === noteId)

        // A note Joplin synced into the folder while Faristol showed the service.
        fixture.writeSyncFile(path, laterNote + ".md", syncNote(laterNote, folderBook, "Later", "Synced later"))
        clickDisconnect()
        verifyFolderLibraryAfterDisconnect([folderNote, laterNote])
        verify(!win.book)
        verify(!win.current)
        compare(fixture.settingsValues()["Connection/syncFolder"], path)

        // The token is gone, so the service refuses requests and Connect asks for it again.
        service.loadNote(noteId, 9)
        tryCompare(openFailed, "count", 1)
        compare(openFailed.signalArguments[0][1], deniedProblem)
        const popup = openConnectionDialog()
        compare(tokenField().text, "")
        popup.close()
    }

    function test_disconnectToTheSyncFolderWithKeyboard() {
        openFolderWindow()
        connectThroughDialog()
        disconnectWithKeyboard()
        verifyFolderLibraryAfterDisconnect([folderNote])
    }

    function test_disconnectToTheSyncFolderWithDirtyDraft_data() {
        return [{tag: "cancel", discard: false}, {tag: "discard", discard: true}]
    }

    function test_disconnectToTheSyncFolderWithDirtyDraft(data) {
        openFolderWindow()
        connectThroughDialog()
        const draft = editFixtureNote("Unsaved edit")
        clickDisconnect()
        const prompt = dialog("Discard this draft?")
        tryCompare(prompt, "opened", true)
        verify(win.serviceLibrary)

        if (data.discard) {
            clickVisibleText("Discard", overlay())
            tryCompare(prompt, "visible", false)
            verify(!win.editing)
            verifyFolderLibraryAfterDisconnect([folderNote])
            compare(fixture.storedNote().body, "Original Markdown")
        } else {
            clickVisibleText("Cancel", overlay())
            tryCompare(prompt, "visible", false)
            verify(win.serviceLibrary)
            verify(win.editing)
            compare(draft.text, "Unsaved edit")
            compare(win.current.id, noteId)
            compare(win.sourceName, "Local Joplin")
            verify(!win.disconnecting)
        }
    }

    // A configured folder that Faristol can no longer open leaves the first-run state with the reason.
    function test_disconnectToAnUnusableSyncFolderShowsFirstRun() {
        const path = openFolderWindow()
        connectThroughDialog()
        fixture.writeSyncFile(path, "info.json", JSON.stringify({version: 99, e2ee: {value: false, updatedTime: 0}}))
        clickDisconnect()
        tryCompare(win, "serviceLibrary", false)
        compare(win.librarySource, LibrarySource.None)
        verify(win.firstRun)
        verify(win.problem !== "", "The first-run state gives the reason")
        compare(win.books.count, 0)
        compare(win.notes.count, 0)
        verify(!findVisibleItem(win.contentItem, item => item.text === "Sample library"))
    }
}
