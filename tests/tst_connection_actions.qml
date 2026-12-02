import QtQuick
import QtQuick.Controls as Controls
import QtTest
import "../src" as Folio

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

    Component { id: folio; Folio.Main {} }

    SignalSpy { id: openFailed; target: test.service; signalName: "noteOpenFailed" }

    function init() {
        fixture.reset({
            id: noteId, parent_id: folderId, title: "Known title", body: "Original Markdown",
            updated_time: 1711972800000, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        }, {}, [], false)
        openFailed.clear()
        win = folio.createObject(test)
        verify(win)
    }

    function cleanup() {
        if (win)
            win.destroy()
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

    function openConnectionDialog() {
        clickVisibleText(win.serviceLibrary ? "Joplin connection" : "Connect Joplin")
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

    function disconnectAction() {
        return findChild(win.contentItem, "disconnectAction")
    }

    function readSampleNote() {
        const book = win.books.find(b => b.id === "proc")
        win.openBook(book)
        verify(win.current)
        const id = win.current.id
        win.home()
        compare(win.resumeNote.id, id)
        return id
    }

    function editFixtureNote(body) {
        win.openBook(win.books.find(book => book.id === folderId))
        tryVerify(() => !win.pending && win.current?.id === noteId)
        win.edit(false)
        verify(win.editing)
        const draft = findChild(win.contentItem, "draftBody")
        draft.text = body
        verify(win.draftChanged)
        return draft
    }

    function verifySampleLibrary(resumeId) {
        verify(!win.serviceLibrary)
        compare(win.sourceName, "Sample library")
        verify(!!findVisibleItem(win.contentItem, item => item.text === "Sample library"))
        verify(win.books.some(book => book.id === "proc"))
        verify(!win.books.some(book => book.id === folderId))
        verify(!win.book)
        verify(!win.current)
        verify(win.onShelf)
        compare(win.resumeNote?.id, resumeId)
        verify(!disconnectAction().visible)
    }

    function test_disconnectReturnsToSampleLibrary() {
        const resumeId = readSampleNote()
        verify(!disconnectAction().visible)
        connectThroughDialog()
        compare(win.sourceName, "Local Joplin")
        verify(disconnectAction().visible)

        win.openBook(win.books.find(book => book.id === folderId))
        tryVerify(() => !win.pending && win.current?.id === noteId)
        mouseClick(disconnectAction())
        verifySampleLibrary(resumeId)
        verify(!dialog("Discard this draft?").visible)
    }

    function test_disconnectForgetsToken() {
        connectThroughDialog()
        mouseClick(disconnectAction())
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
        const resumeId = readSampleNote()
        connectThroughDialog()
        const draft = editFixtureNote("Unsaved edit")
        mouseClick(disconnectAction())
        const prompt = dialog("Discard this draft?")
        tryCompare(prompt, "opened", true)
        verify(win.serviceLibrary)
        verify(win.editing)

        if (data.discard) {
            clickVisibleText("Discard", overlay())
            tryCompare(prompt, "visible", false)
            verify(!win.editing)
            verifySampleLibrary(resumeId)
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
        const action = disconnectAction()
        verify(waitForPolish(win))
        for (let step = 0; step < 30 && !action.activeFocus; ++step)
            keyClick(Qt.Key_Tab)
        verify(action.activeFocus, "Disconnect is in the tab order")
        keyClick(Qt.Key_Space)
        tryCompare(win, "serviceLibrary", false)
        compare(win.sourceName, "Sample library")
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
        const action = findItem(win.contentItem, item => item instanceof Controls.ToolButton
            && (item.text === "Connect Joplin" || item.text === "Joplin connection"))
        verify(action)
        return action
    }

    function verifyActions(state, connectionText, connectionShown, disconnectShown) {
        verify(waitForPolish(win))
        const connection = connectionAction()
        compare(connection.visible, connectionShown, state + ": connection action visibility")
        if (connectionShown) {
            compare(connection.text, connectionText, state + ": connection action text")
            verify(connection.enabled, state + ": connection action enabled")
        }
        const disconnect = disconnectAction()
        compare(disconnect.visible, disconnectShown, state + ": Disconnect visibility")
        if (disconnectShown)
            verify(disconnect.enabled, state + ": Disconnect enabled")
    }

    function test_connectionActionVisibility() {
        verifyActions("sample shelf", "Connect Joplin", true, false)

        win.openBook(win.books.find(book => book.id === "proc"))
        compare(win.book.id, "proc")
        verifyActions("sample notebook", "", false, false)
        win.home()
        verifyActions("sample shelf again", "Connect Joplin", true, false)

        connectThroughDialog()
        verifyActions("connected shelf", "Joplin connection", true, true)
        win.openBook(win.books.find(book => book.id === folderId))
        tryVerify(() => !win.pending && win.current?.id === noteId)
        verifyActions("connected notebook", "Joplin connection", true, true)

        mouseClick(disconnectAction())
        verifyActions("after Disconnect", "Connect Joplin", true, false)
    }
}
