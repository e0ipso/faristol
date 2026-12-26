import QtQuick
import QtQuick.Controls as Controls
import QtCore
import QtTest
import com.canpicasoft.faristol.library
import "../src" as Faristol

TestCase {
    id: test
    name: "ConnectionPreferences"
    when: windowShown

    // connectedtest.cpp exposes the harness objects as context properties.
    // qmllint disable unqualified
    readonly property var service: harnessService
    readonly property var fixture: harnessFixture
    // qmllint enable unqualified

    property var win
    readonly property string missingFolder: "/nonexistent/faristol-sync-folder"

    Component { id: faristol; Faristol.Main {} }

    readonly property string noteId: "11111111111111111111111111111111"
    readonly property string folderId: "22222222222222222222222222222222"
    readonly property string token: "port-test-token-7f3a"

    function init() {
        fixture.clearSettings()
        fixture.reset({
            id: noteId, parent_id: folderId, title: "Known title", body: "Original Markdown",
            updated_time: 1711972800000, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        }, {}, [], false)
        fixture.setToken(token)
    }

    function cleanup() {
        if (win)
            win.destroy()
        win = null
    }

    // A disposable folder with the info.json of a plain Joplin sync target, version 3.
    function existingFolder() {
        return fixture.makeSyncFolder(JSON.stringify({
            version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"
        }))
    }

    function connectionKeys() {
        return fixture.settingsKeys().filter(key => key.startsWith("Connection/")).sort()
    }

    function test_storedFolderOpensAfterValidation() {
        const folder = existingFolder()
        fixture.setSetting("Connection/syncFolder", folder)
        win = faristol.createObject(test)
        verify(win)
        compare(win.librarySource, LibrarySource.Folder)
        compare(win.problem, "")
        compare(win.sourceName, "Sync folder")
        compare(win.books.count, 0)
        compare(win.notes.count, 0)
    }

    function test_missingStoredFolderShowsProblem() {
        fixture.setSetting("Connection/syncFolder", missingFolder)
        win = faristol.createObject(test)
        verify(win)
        compare(win.librarySource, LibrarySource.None)
        verify(win.problem.includes(missingFolder), win.problem)
        compare(win.sourceName, "")
        compare(win.books.count, 0)
        compare(win.notes.count, 0)
        // A drive that comes back later must still open, so the path stays stored.
        compare(storedFolder(), missingFolder)
    }

    function test_relativeStoredFolderShowsProblem() {
        fixture.setSetting("Connection/syncFolder", "relative/folder")
        win = faristol.createObject(test)
        verify(win)
        compare(win.librarySource, LibrarySource.None)
        verify(!!win.problem)
        compare(win.books.count, 0)
    }

    function storedFolder() {
        return stored.value("syncFolder", "")
    }

    function test_chosenFolderIsStoredWithoutCredentials() {
        win = faristol.createObject(test)
        verify(win)
        compare(win.librarySource, LibrarySource.None)
        const folder = existingFolder()
        verify(win.openSyncFolder(folder))
        compare(win.librarySource, LibrarySource.Folder)
        compare(storedFolder(), folder)
        win.destroy()
        win = null
        wait(0)
        compare(connectionKeys(), ["Connection/syncFolder"])
        compare(fixture.settingsKeys().filter(key => /token|secret|password|host/i.test(key)), [])
    }

    function test_rejectedFolderIsNotStored() {
        win = faristol.createObject(test)
        verify(win)
        verify(!win.openSyncFolder(missingFolder))
        compare(win.librarySource, LibrarySource.None)
        win.destroy()
        win = null
        wait(0)
        compare(connectionKeys(), [])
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

    function connectionDialog() {
        for (let i = 0; i < win.contentData.length; ++i) {
            const child = win.contentData[i]
            if (child instanceof Controls.Dialog && child.title === "Connect to local Joplin")
                return child
        }
        return null
    }

    function portField() {
        return findVisibleItem(overlay(), item => item instanceof Controls.SpinBox)
    }

    function tokenField() {
        return findVisibleItem(overlay(), item => item.placeholderText === "Authorization token")
    }

    // Opens the connect dialog and returns the port it offers.
    function offeredPort() {
        clickVisibleText(win.firstRun ? "Connect to Joplin service"
                         : win.serviceLibrary ? "Joplin connection" : "Connect Joplin")
        tryCompare(connectionDialog(), "opened", true)
        verify(portField())
        return portField().value
    }

    function submitConnection(port, secret) {
        portField().value = port
        tokenField().text = secret
        clickVisibleText("Connect", overlay())
    }

    function restart() {
        win.destroy()
        win = null
        wait(0)
        fixture.requests = []
        win = faristol.createObject(test)
        verify(win)
    }

    function test_successfulConnectionRemembersPort() {
        win = faristol.createObject(test)
        verify(win)
        compare(offeredPort(), 41184)
        submitConnection(fixture.port, token)
        tryCompare(connectionDialog(), "visible", false)
        verify(win.serviceLibrary)
        compare(Number(stored.value("port", 0)), fixture.port)

        restart()
        compare(win.connectedPort, fixture.port)
        compare(offeredPort(), fixture.port)
        // Remembering the port never connects on its own.
        compare(win.librarySource, LibrarySource.None)
        compare(fixture.requests.length, 0)
    }

    // A connection that does not start from the dialog stores the port that answered, not the dialog's field.
    function test_connectionOutsideDialogRemembersRequestPort() {
        fixture.setSetting("Connection/port", 12345)
        win = faristol.createObject(test)
        verify(win)
        compare(offeredPort(), 12345)
        connectionDialog().close()
        tryCompare(connectionDialog(), "visible", false)
        service.connectLibrary(token, fixture.port)
        tryVerify(() => win.serviceLibrary, 10000)
        compare(win.connectedPort, fixture.port)
        compare(Number(stored.value("port")), fixture.port)

        restart()
        compare(offeredPort(), fixture.port)
    }

    function test_failedConnectionOutsideDialogStoresNothing() {
        win = faristol.createObject(test)
        verify(win)
        failures.clear()
        service.connectLibrary(token, fixture.closedPort)
        failures.wait(10000)
        service.connectLibrary("rejected-token", fixture.port)
        failures.wait(10000)
        verify(!win.serviceLibrary)
        compare(win.connectedPort, 41184)
        compare(connectionKeys(), [])
    }

    function test_failedConnectionKeepsStoredPort() {
        fixture.setSetting("Connection/port", 12345)
        win = faristol.createObject(test)
        verify(win)
        compare(offeredPort(), 12345)
        submitConnection(fixture.closedPort, token)
        tryVerify(() => !win.pending && !!connectionDialog().problem, 10000)
        verify(!win.serviceLibrary)
        submitConnection(fixture.port, "rejected-token")
        tryVerify(() => !win.pending && !!connectionDialog().problem, 10000)
        verify(!win.serviceLibrary)

        restart()
        compare(Number(stored.value("port")), 12345)
        compare(offeredPort(), 12345)
    }

    // QSettings reads an INI file back as strings after a real restart.
    function test_storedPortAsText() {
        fixture.setSetting("Connection/port", String(fixture.port))
        win = faristol.createObject(test)
        verify(win)
        compare(win.connectedPort, fixture.port)
        compare(offeredPort(), fixture.port)
    }

    function test_invalidStoredPortUsesDefault_data() {
        return [
            {tag: "missing", port: undefined},
            {tag: "zero", port: 0},
            {tag: "negative", port: -5},
            {tag: "too large", port: 65536},
            {tag: "fraction", port: 4118.5},
            {tag: "text", port: "joplin"},
            {tag: "empty text", port: ""},
            {tag: "boolean", port: true}
        ]
    }

    function test_invalidStoredPortUsesDefault(data) {
        if (data.port !== undefined)
            fixture.setSetting("Connection/port", data.port)
        win = faristol.createObject(test)
        verify(win)
        compare(win.connectedPort, 41184)
        compare(offeredPort(), 41184)
        compare(fixture.requests.length, 0)
    }

    function test_storeHoldsNoTokenOrHost() {
        win = faristol.createObject(test)
        verify(win)
        verify(win.openSyncFolder(existingFolder()))
        offeredPort()
        submitConnection(fixture.port, token)
        tryCompare(connectionDialog(), "visible", false)
        verify(win.serviceLibrary)
        win.destroy()
        win = null
        wait(0)

        compare(connectionKeys(), ["Connection/port", "Connection/syncFolder"])
        const values = fixture.settingsValues()
        for (const key of Object.keys(values)) {
            verify(!/token|secret|password|host/i.test(key), key)
            const value = String(values[key])
            verify(!value.includes(token), key)
            verify(!value.includes("127.0.0.1") && !value.includes("localhost"), key)
        }
        compare(Number(values["Connection/port"]), fixture.port)
    }

    Settings { id: stored; category: "Connection" }
    SignalSpy { id: failures; target: test.service; signalName: "failed" }
}
