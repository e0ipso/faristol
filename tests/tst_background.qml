import QtQuick
import QtQuick.Controls as C
import QtTest
import "../src" as Faristol

// Background mode (issue #40). With the setting on and a status icon area, closing the window
// hides it after the close guards, and Faristol keeps running. With the setting off, without a
// status icon area, or on a full quit, closing quits as before.
TestCase {
    id: test
    name: "Background"
    when: windowShown

    // connectedtest.cpp exposes the harness objects as context properties.
    // qmllint disable unqualified
    readonly property var service: harnessService
    readonly property var fixture: harnessFixture
    readonly property var apiFixture: harnessApiSettings
    readonly property var faristolLibrary: library
    // qmllint enable unqualified

    property var win
    property var shell
    property var host
    // Whether Main let each close event through. Main's own handler runs first, so an accepted
    // event here is a close that quits Faristol.
    property var closeResults: []
    // The resource deletes that had answered when the window hid, or -1 while it shows.
    property int deletionsWhenHidden: -1

    readonly property string noteId: "11111111111111111111111111111111"
    readonly property string folderId: "22222222222222222222222222222222"

    Component { id: faristol; Faristol.Main {} }

    // Stands in for the DesktopShell that main.cpp sets as desktopShell, and records the calls
    // that Main makes. hideOnClose follows the real one: the setting, the status icon area, and
    // no full quit requested.
    Component {
        id: shellStandIn
        QtObject {
            property bool runInBackground: false
            property bool trayAvailable: true
            property bool quitRequested: false
            readonly property bool hideOnClose: runInBackground && trayAvailable && !quitRequested
            property var calls: []
            function record(name) {
                calls = calls.concat([name])
            }
            function count(name) {
                return calls.filter(call => call === name).length
            }
            function requestQuit() {
                record("requestQuit")
                quitRequested = true
            }
            function cancelQuit() {
                record("cancelQuit")
                quitRequested = false
            }
            function closeAccepted() {
                record("closeAccepted")
            }
            function showWindow() {
                record("showWindow")
            }
        }
    }

    SignalSpy { id: deletions; target: test.faristolLibrary; signalName: "resourceDeleted" }

    Connections {
        target: test.win ?? null
        function onClosing(close) {
            test.closeResults = test.closeResults.concat([close.accepted])
        }
        function onVisibleChanged() {
            if (!test.win.visible && test.deletionsWhenHidden < 0)
                test.deletionsWhenHidden = deletions.count
        }
    }

    function init() {
        fixture.clearSettings()
        deletions.clear()
        closeResults = []
        deletionsWhenHidden = -1
    }

    function cleanup() {
        if (win)
            win.destroy()
        win = null
        shell = null
        if (host)
            host.stop()
        host = null
        verify(apiFixture.removeApiSettingsFixture())
        fixture.releaseNoteDetails(false)
        fixture.clearSettings()
        fixture.restorePath()
        wait(0)
    }

    function makeShell(properties) {
        shell = shellStandIn.createObject(test, properties)
        verify(shell)
        return shell
    }

    function openWindow(properties) {
        win = faristol.createObject(test, properties)
        verify(win)
        verify(waitForPolish(win))
    }

    function openServiceLibrary(shellProperties) {
        fixture.reset({
            id: noteId, parent_id: folderId, title: "Known title", body: "Original Markdown",
            updated_time: 1711972800000, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        }, {}, [], false)
        openWindow({faristolShell: makeShell(shellProperties)})
        service.connectLibrary("fixture", fixture.port)
        tryCompare(win, "serviceLibrary", true)
    }

    function editFixtureNote(body) {
        win.openBook(win.books.rows().find(book => book.id === folderId))
        tryVerify(() => !win.pending && win.current?.id === noteId)
        win.edit(false)
        verify(win.editing)
        findChild(win.contentItem, "draftBody").text = body
        verify(win.draftChanged)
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

    function overlay() {
        return dialogOverlay(win.contentItem)
    }

    function dialogOverlay(content: Item): Item {
        return content.C.Overlay.overlay
    }

    function discardShown() {
        return !!findVisibleItem(overlay(), item => item.text === "Discard")
    }

    function clickDialogButton(text) {
        let button
        tryVerify(() => !!(button = findVisibleItem(overlay(), item => item.text === text)), 5000, text)
        verify(waitForPolish(win))
        mouseClick(button)
    }

    function stored(key) {
        return fixture.settingsValues()[key]
    }

    // Shortcuts and dialogs are window content, outside the content item's children.
    function windowObject(name) {
        for (let i = 0; i < win.contentData.length; ++i) {
            if (win.contentData[i].objectName === name)
                return win.contentData[i]
        }
        return null
    }

    function openConfigure() {
        keyClick(Qt.Key_Comma, Qt.ControlModifier | Qt.ShiftModifier)
        const dialog = windowObject("configureDialog")
        tryCompare(dialog, "opened", true)
        return dialog
    }

    // Serves a sync folder library through a real API host, which the window must leave running.
    function startApiServer(shellProperties) {
        host = apiFixture.createApiSettingsFixture()
        verify(host)
        const folder = fixture.makeSyncFolder(JSON.stringify({
            version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"
        }))
        fixture.writeSyncFile(folder, folderId + ".md", `Notebook\n\nid: ${folderId}\nparent_id: \ntype_: 2`)
        fixture.setSetting("Connection/syncFolder", folder)
        openWindow({faristolShell: makeShell(shellProperties), faristolApiHost: host})
        tryCompare(host, "currentLibrary", folder)
        tryVerify(() => host.selectCurrentLibrary())
        verify(host.start("127.0.0.1", 0))
        verify(host.running)
    }

    function test_closeHidesOnlyInBackgroundMode_data() {
        return [
            {tag: "setting off", runInBackground: false, trayAvailable: true, fullQuit: false, hides: false},
            {tag: "no status icon area", runInBackground: true, trayAvailable: false, fullQuit: false, hides: false},
            {tag: "setting on", runInBackground: true, trayAvailable: true, fullQuit: false, hides: true},
            {tag: "full quit", runInBackground: true, trayAvailable: true, fullQuit: true, hides: false}
        ]
    }

    function test_closeHidesOnlyInBackgroundMode(data) {
        startApiServer({runInBackground: data.runInBackground, trayAvailable: data.trayAvailable})
        // A full quit (the status icon's Quit, Cmd+Q) sets the flag before the window gets its
        // close event.
        if (data.fullQuit)
            shell.requestQuit()
        // A resize that the window state timer has not stored yet. The window gets its new size
        // in the event loop, which starts the timer.
        win.width = 750
        win.height = 530
        wait(0)
        verify(!stored("Window/width"))

        win.close()
        verify(!win.visible)
        compare(closeResults, [!data.hides])
        compare(shell.count("closeAccepted"), data.hides ? 0 : 1)
        compare(shell.count("cancelQuit"), 0)
        compare(Number(stored("Window/width")), 750)
        compare(Number(stored("Window/height")), 530)
        if (!data.hides)
            return
        // Hiding is not quitting: the API server keeps answering, and the window comes back.
        wait(50)
        verify(host.running)
        win.show()
        tryCompare(win, "visible", true)
        compare(win.width, 750)
        compare(win.height, 530)
    }

    // A changed draft asks first. Cancel keeps the window and Faristol in background mode, even
    // after a full quit; Discard then hides the window, or quits on a full quit.
    function test_changedDraftIsHandledBeforeTheWindowHides_data() {
        return [{tag: "close", fullQuit: false}, {tag: "full quit", fullQuit: true}]
    }

    function test_changedDraftIsHandledBeforeTheWindowHides(data) {
        openServiceLibrary({runInBackground: true})
        editFixtureNote("Unsaved draft")
        const attemptClose = () => {
            if (data.fullQuit)
                shell.requestQuit()
            win.close()
            tryVerify(discardShown)
            verify(win.visible)
            verify(win.editing)
        }

        attemptClose()
        clickDialogButton("Cancel")
        tryVerify(() => !discardShown())
        verify(win.visible)
        verify(win.editing)
        compare(findChild(win.contentItem, "draftBody").text, "Unsaved draft")
        compare(shell.count("cancelQuit"), 1)
        verify(shell.hideOnClose)

        attemptClose()
        clickDialogButton("Discard")
        tryCompare(win, "visible", false)
        verify(!win.editing)
        tryCompare(win, "quitting", false)
        compare(closeResults, [false, false, data.fullQuit])
        compare(shell.count("closeAccepted"), data.fullQuit ? 1 : 0)
        compare(shell.count("cancelQuit"), 1)
        compare(fixture.storedNote().body, "Original Markdown")
    }

    // An import whose note save failed after its image was stored (JOPL-0196), as in
    // tst_import.qml. Closing the window deletes the image.
    function failServiceImport() {
        fixture.usePandoc(true)
        openServiceLibrary({runInBackground: true})
        verify(win.canImport)
        keyClick(Qt.Key_I, Qt.ControlModifier)
        tryCompare(win.importWizard, "opened", true)
        const folder = fixture.wordFolder
        win.importWizard.chooseFile("file://" + (folder + "/report.docx").split("/").map(encodeURIComponent).join("/"))
        tryCompare(win.importWizard.wordFile, "converting", false)
        win.importWizard.next()
        win.importWizard.notebookId = folderId
        win.importWizard.next()
        fixture.setWriteReply("malformed", false)
        win.importWizard.next()
        tryCompare(win, "pending", false)
        verify(!!win.importWizard.problem)
        compare(fixture.createdResourceIds().length, 1)
        return fixture.createdResourceIds()[0]
    }

    // The window waits for the deletes before it hides, up to the close deadline. A delete that
    // answers later does not close the window again.
    function test_pendingDeletesFinishBeforeTheWindowHides_data() {
        return [{tag: "answer", deadline: false}, {tag: "deadline", deadline: true}]
    }

    function test_pendingDeletesFinishBeforeTheWindowHides(data) {
        const id = failServiceImport()
        const key = "PendingDeletes/service-" + fixture.port
        // The delete checks the import's unconfirmed note first. Held, it answers after the
        // close deadline.
        if (data.deadline)
            fixture.holdNoteDetails(win.viewLibrary.unconfirmedNote())

        win.close()
        verify(win.visible)
        verify(win.closingAfterDeletes)
        compare(closeResults, [false])
        tryCompare(win, "visible", false, 10000)
        compare(deletionsWhenHidden, data.deadline ? 0 : 1)
        verify(!win.closingAfterDeletes)
        if (data.deadline) {
            // The delete stays pending, so the next load of the library tries it again.
            compare(deletions.count, 0)
            verify(String(stored(key)).includes(id), String(stored(key)))
            fixture.releaseNoteDetails(false)
        }
        tryCompare(deletions, "count", 1, 10000)
        compare([deletions.signalArguments[0][0], deletions.signalArguments[0][1]], [id, true])
        compare(fixture.createdResourceIds(), [])
        tryVerify(() => !stored(key))
        verify(!win.visible)
        compare(closeResults, [false, false])
        compare(shell.count("closeAccepted"), 0)
    }

    // The switch in Configure Faristol stores the setting through the controller. Restore
    // defaults leaves it. Without a status icon area it is off and disabled, with the reason.
    function test_configureSwitch() {
        openWindow({})
        let dialog = openConfigure()
        verify(!findChild(dialog.contentItem, "runInBackgroundPreference").visible)
        win.destroy()
        wait(0)

        openWindow({faristolShell: makeShell({})})
        dialog = openConfigure()
        const toggle = findChild(dialog.contentItem, "runInBackgroundPreference")
        verify(toggle.visible)
        verify(toggle.enabled)
        verify(!toggle.checked)
        compare(toggle.Accessible.name, "Keep running in the background when the window is closed")
        const description = toggle.Accessible.description
        verify(description.length > 0)
        verify(waitForPolish(win))
        mouseClick(toggle)
        verify(shell.runInBackground)
        verify(toggle.checked)
        dialog.reset()
        verify(shell.runInBackground, "Restore defaults keeps the setting")
        verify(toggle.checked)
        mouseClick(toggle)
        verify(!shell.runInBackground)

        shell.runInBackground = true
        verify(toggle.checked)
        shell.trayAvailable = false
        verify(!toggle.enabled)
        verify(!toggle.checked)
        verify(shell.runInBackground, "The stored setting stays")
        verify(toggle.Accessible.description !== description)
        verify(toggle.Accessible.description.includes("status icon"), toggle.Accessible.description)
        verify(findVisibleItem(dialog.contentItem, item => item.text === toggle.Accessible.description))
        shell.trayAvailable = true
        verify(toggle.enabled)
        verify(toggle.checked)
        compare(toggle.Accessible.description, description)
    }
}
