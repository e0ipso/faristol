import QtQuick
import QtQuick.Controls as C
import QtTest
import "../src" as Faristol

// The Configure Faristol page and its Restore defaults action (JOPL-0065).
TestCase {
    id: test
    name: "ConfigureFaristol"
    when: windowShown

    // connectedtest.cpp exposes the harness objects as context properties.
    // qmllint disable unqualified
    readonly property var service: harnessService
    readonly property var fixture: harnessFixture
    readonly property var apiFixture: harnessApiSettings
    // qmllint enable unqualified

    property var win

    Component { id: faristol; Faristol.Main {} }

    function init() {
        fixture.clearSettings()
    }

    function cleanup() {
        fixture.recordAnnouncements(false)
        if (win)
            win.destroy()
        win = null
        verify(apiFixture.removeApiSettingsFixture())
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

    function openWindow(properties = {}) {
        win = faristol.createObject(test, properties)
        verify(win)
        verify(waitForPolish(win))
    }

    // Shortcuts and dialogs are window content, outside the content item's children.
    function windowObject(name) {
        for (let i = 0; i < win.contentData.length; ++i) {
            if (win.contentData[i].objectName === name)
                return win.contentData[i]
        }
        return null
    }

    function configureDialog() {
        return windowObject("configureDialog")
    }

    function openWithShortcut() {
        const shortcut = windowObject("configureShortcut")
        verify(shortcut.enabled)
        compare(shortcut.nativeText, "Ctrl+Shift+,")
        keyClick(Qt.Key_Comma, Qt.ControlModifier | Qt.ShiftModifier)
        const dialog = configureDialog()
        tryCompare(dialog, "opened", true)
        return dialog
    }

    function test_actionUsesConfigureIcon() {
        openWindow()
        const action = findChild(win.contentItem, "configureAction")
        verify(action.visible)
        compare(action.text, "Configure Faristol…")
        compare(action.icon.name, "configure")
        compare(action.shortcut, windowObject("configureShortcut"))
        mouseClick(action)
        tryCompare(configureDialog(), "opened", true)
    }

    function test_pageShowsNoTokenHostOrTheming() {
        fixture.setSetting("Connection/port", 5555)
        openWindow()
        const dialog = openWithShortcut()
        const port = findChild(dialog.contentItem, "portPreference")
        compare(port.value, 5555)
        tryCompare(port, "activeFocus", true)
        const forbidden = /token|host|colou?r|font|icon|spacing/i
        const offending = findVisibleItem(dialog.contentItem, item =>
            (typeof item.text === "string" && forbidden.test(item.text))
            || (typeof item.echoMode === "number" && item.echoMode !== TextInput.Normal))
        compare(offending, null)
    }

    function apiControl(parent, name) {
        const control = findChild(parent, name)
        verify(control, name)
        return control
    }

    function pressApiButton(parent, name) {
        const control = apiControl(parent, name)
        verify(control.enabled, name)
        control.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(control, "activeFocus", true)
        keyClick(Qt.Key_Space)
    }

    function apiLibrary(title, notebookId) {
        const folder = fixture.makeSyncFolder(JSON.stringify({
            version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"
        }))
        fixture.writeSyncFile(folder, notebookId + ".md",
            `${title}\n\nid: ${notebookId}\nparent_id: \ntype_: 2`)
        return folder
    }

    function test_apiServerControlsAndLibraryConfirmation() {
        const host = apiFixture.createApiSettingsFixture()
        verify(host)
        const notebookId = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
        const itemId = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
        const first = apiLibrary("First notebook", notebookId)
        const second = apiLibrary("Second notebook", notebookId)
        fixture.setSetting("Connection/syncFolder", first)
        openWindow({faristolApiHost: host})
        tryCompare(host, "currentLibrary", first)
        const configure = openWithShortcut()
        pressApiButton(configure.contentItem, "apiServerSettings")
        const dialog = windowObject("apiServerDialog")
        tryCompare(dialog, "opened", true)
        const page = dialog.contentItem
        page.port = 0

        const address = apiControl(page, "apiListenAddress")
        compare(address.Accessible.name, "Listen address")
        tryCompare(address, "activeFocus", true)
        compare(address.currentText, "127.0.0.1")
        const listener = apiControl(page, "apiStartStop")
        compare(listener.Accessible.name, "Start API server")
        verify(!listener.enabled)
        verify(!host.running)

        const mcpToggle = apiControl(page, "apiMcpEnabled")
        const mcpStatus = apiControl(page, "apiMcpStatus")
        const mcpCopy = apiControl(page, "apiCopyMcpUrl")
        verify(!mcpToggle.checked)
        compare(mcpStatus.text, "MCP is off")
        verify(!mcpCopy.enabled)
        pressApiButton(page, "apiMcpEnabled")
        verify(mcpToggle.checked)
        verify(host.mcpEnabled)
        compare(mcpStatus.text, "MCP endpoint unavailable")
        verify(!mcpCopy.enabled)

        fixture.recordAnnouncements(true)
        pressApiButton(page, "apiUseCurrentLibrary")
        compare(host.selectedLibrary, first)
        tryCompare(listener, "activeFocus", true)
        keyClick(Qt.Key_Space)
        tryCompare(host, "running", true)
        compare(listener.Accessible.name, "Stop API server")
        const url = String(host.listeningUrl)
        verify(/^https:\/\/127\.0\.0\.1:\d+$/.test(url))
        tryVerify(() => fixture.announcements().some(entry => entry.message.includes("API server running at " + url)))

        const mcpUrl = url + "/mcp"
        compare(mcpStatus.text, "MCP endpoint available")
        compare(mcpStatus.Accessible.role, Accessible.StatusBar)
        verify(mcpStatus.Accessible.name.includes(mcpUrl))
        tryVerify(() => fixture.announcements().some(entry => entry.message.includes("MCP endpoint available")))
        mcpToggle.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(mcpToggle, "activeFocus", true)
        keyClick(Qt.Key_Tab)
        tryCompare(mcpStatus, "activeFocus", true)
        keyClick(Qt.Key_Tab)
        tryCompare(mcpCopy, "activeFocus", true)
        const previousClipboard = fixture.clipboard
        fixture.clipboard = "Clipboard fixture"
        keyClick(Qt.Key_Space)
        compare(fixture.clipboard, mcpUrl)
        fixture.clipboard = previousClipboard
        pressApiButton(page, "apiMcpEnabled")
        verify(!host.mcpEnabled)
        compare(mcpStatus.text, "MCP is off")
        verify(!mcpCopy.enabled)
        verify(host.running)

        const exportButton = apiControl(page, "apiExportConnection")
        verify(exportButton.enabled)
        const exportDialog = apiControl(page, "apiConnectionFileDialog")
        exportDialog.selectedFile = apiFixture.apiConnectionExportUrl()
        exportDialog.accepted()
        const connection = JSON.parse(apiFixture.readApiConnectionExport())
        compare(connection.url, url)
        verify(connection.certificate.includes("BEGIN CERTIFICATE"))
        compare(Object.keys(connection).sort(), ["certificate", "url"])

        pressApiButton(page, "apiCreateClient")
        const grant = apiControl(page, "apiGrantDialog")
        tryCompare(grant, "opened", true)
        const name = apiControl(grant, "apiClientName")
        compare(name.Accessible.name, "Client name")
        tryCompare(name, "activeFocus", true)
        name.text = "Fixture agent"
        const scopes = apiControl(grant, "apiNotebookScope")
        compare(scopes.Accessible.name, "Notebook scope")
        compare(scopes.count, 1)
        scopes.forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_Down)
        tryCompare(scopes, "currentValue", notebookId)
        const noteWrite = apiControl(grant, "apiGrantNotesWrite")
        const notebookWrite = apiControl(grant, "apiGrantNotebooksWrite")
        verify(!noteWrite.checked)
        verify(!notebookWrite.checked)
        verify(grant.standardButton(C.Dialog.Ok).enabled)
        grant.accept()
        const credentials = apiControl(page, "apiSecretDialog")
        tryCompare(credentials, "opened", true)
        const clientId = apiControl(credentials, "apiGeneratedId").text
        const secret = apiControl(credentials, "apiGeneratedSecret")
        const originalSecret = secret.text
        compare(clientId.length, 32)
        compare(originalSecret.length, 64)
        credentials.close()
        tryCompare(secret, "text", "")
        compare(page.clients.length, 1)
        compare(page.clients[0].grant, {root: notebookId, notesWrite: false, notebooksWrite: false})
        verify(!JSON.stringify(page.clients).includes(originalSecret))

        pressApiButton(page, "apiEditGrant")
        tryCompare(grant, "opened", true)
        noteWrite.forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_Space)
        verify(noteWrite.checked)
        grant.accept()
        compare(page.clients[0].grant, {root: notebookId, notesWrite: true, notebooksWrite: false})

        apiFixture.recordApiMutation(clientId, originalSecret)
        compare(host.activity.length, 0)
        apiFixture.recordApiMutation(clientId, itemId)
        compare(host.activity.length, 1)
        const activity = apiControl(page, "apiMutationActivity")
        compare(activity.text, "Update note · Succeeded")
        verify(activity.description.includes("Fixture agent"))
        verify(activity.description.includes(itemId))
        const record = host.activity[0]
        verify(record.time instanceof Date)
        compare(Object.keys(record).sort(), ["client", "itemId", "operation", "outcome", "time"])
        verify(!JSON.stringify(host.activity).includes(originalSecret))

        pressApiButton(page, "apiRotateClient")
        const clientAction = apiControl(page, "apiClientAction")
        tryCompare(clientAction, "opened", true)
        clientAction.accept()
        tryCompare(credentials, "opened", true)
        verify(secret.text.length === 64 && originalSecret !== secret.text)
        credentials.close()
        tryCompare(secret, "text", "")
        compare(page.clients[0].id, clientId)

        verify(win.openSyncFolder(second))
        tryCompare(host, "currentLibrary", second)
        tryCompare(host, "running", false)
        compare(String(host.listeningUrl), "")
        compare(host.selectedLibrary, "")
        verify(!host.start(address.currentText, 0))
        verify(!listener.enabled)
        pressApiButton(page, "apiUseCurrentLibrary")
        compare(host.selectedLibrary, second)
        verify(page.clients[0].grant === undefined)
        pressApiButton(page, "apiStartStop")
        tryCompare(host, "running", true)
        pressApiButton(page, "apiStartStop")
        tryCompare(host, "running", false)

        pressApiButton(page, "apiRevokeClient")
        tryCompare(clientAction, "opened", true)
        clientAction.accept()
        compare(page.clients.length, 0)
    }

    function test_portEditIsStored() {
        openWindow()
        const dialog = openWithShortcut()
        const port = findChild(dialog.contentItem, "portPreference")
        port.forceActiveFocus()
        port.increase()
        port.valueModified()
        compare(fixture.settingsValues()["Connection/port"], 41185)
        compare(win.connectedPort, 41185)
    }

    // JOPL-0193: a typed port is stored and applied once, when the edit ends with Return, Tab or
    // closing the dialog. The arrow keys and the spin buttons still store the port at once.
    function test_typedPortIsStoredWhenTypingEnds() {
        openWindow()
        let dialog = openWithShortcut()
        let port = findChild(dialog.contentItem, "portPreference")
        tryCompare(port, "activeFocus", true)
        const stored = () => fixture.settingsValues()["Connection/port"]
        const applied = []
        const record = () => applied.push(win.connectedPort)
        win.connectedPortChanged.connect(record)
        const type = keys => {
            keyClick(Qt.Key_A, Qt.ControlModifier)
            for (const key of keys)
                keyClick(key)
        }

        type([Qt.Key_4, Qt.Key_1, Qt.Key_1, Qt.Key_8, Qt.Key_5])
        compare(port.value, 41185)
        compare(stored(), undefined, "Typing stores no intermediate port")
        compare(applied, [], "Typing applies no intermediate port")
        keyClick(Qt.Key_Return)
        compare(Number(stored()), 41185)
        compare(applied, [41185], "Return stores and applies the port once")

        keyClick(Qt.Key_Up)
        compare(Number(stored()), 41186, "The Up key stores the port at once")
        keyClick(Qt.Key_Down)
        compare(Number(stored()), 41185, "The Down key stores the port at once")
        verify(waitForPolish(win))
        verify(port.up.indicator.width > 0 && port.up.indicator.height > 0)
        mouseClick(port.up.indicator)
        compare(Number(stored()), 41186, "The up button stores the port at once")
        compare(applied, [41185, 41186, 41185, 41186])

        port.forceActiveFocus()
        type([Qt.Key_7, Qt.Key_0])
        compare(Number(stored()), 41186, "Typing stores no intermediate port")
        keyClick(Qt.Key_Tab)
        compare(Number(stored()), 70, "Leaving the field stores the port")
        compare(applied, [41185, 41186, 41185, 41186, 70])

        port.forceActiveFocus()
        type([Qt.Key_5, Qt.Key_5, Qt.Key_5])
        compare(Number(stored()), 70, "Typing stores no intermediate port")
        dialog.close()
        tryCompare(dialog, "visible", false)
        compare(Number(stored()), 555, "Closing the dialog stores the port")
        compare(win.connectedPort, 555)
        compare(applied, [41185, 41186, 41185, 41186, 70, 555])
        win.connectedPortChanged.disconnect(record)
    }

    // JOPL-0195: typing a port ends the field's binding to the stored port, yet Restore defaults
    // still shows the default port.
    function test_restoreDefaultsShowsDefaultPortAfterTyping() {
        openWindow()
        const dialog = openWithShortcut()
        const port = findChild(dialog.contentItem, "portPreference")
        tryCompare(port, "activeFocus", true)
        keyClick(Qt.Key_A, Qt.ControlModifier)
        for (const key of [Qt.Key_4, Qt.Key_1, Qt.Key_2, Qt.Key_0, Qt.Key_0])
            keyClick(key)
        keyClick(Qt.Key_Return)
        compare(Number(fixture.settingsValues()["Connection/port"]), 41200)
        compare(port.value, 41200)

        dialog.reset()
        compare(Number(fixture.settingsValues()["Connection/port"]), 41184)
        compare(win.connectedPort, 41184)
        compare(port.value, 41184)
        compare(port.contentItem.text, "41184")

        // The field still follows later port changes, and Return stores nothing new.
        keyClick(Qt.Key_Return)
        compare(Number(fixture.settingsValues()["Connection/port"]), 41184)
        port.forceActiveFocus()
        keyClick(Qt.Key_Up)
        compare(Number(fixture.settingsValues()["Connection/port"]), 41185)
        compare(port.value, 41185)

        // Restore defaults also drops a typed port that is not stored yet, when the stored port
        // is already the default. Closing the dialog then stores nothing new.
        dialog.reset()
        compare(port.value, 41184)
        keyClick(Qt.Key_A, Qt.ControlModifier)
        for (const key of [Qt.Key_4, Qt.Key_1, Qt.Key_2])
            keyClick(key)
        compare(Number(fixture.settingsValues()["Connection/port"]), 41184)
        dialog.reset()
        compare(port.value, 41184)
        compare(port.contentItem.text, "41184")
        dialog.close()
        tryCompare(dialog, "visible", false)
        compare(Number(fixture.settingsValues()["Connection/port"]), 41184)
        compare(win.connectedPort, 41184)
    }

    function test_restoreDefaults() {
        const folder = fixture.makeSyncFolder(JSON.stringify({
            version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"
        }))
        fixture.writeSyncFile(folder, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.md",
            "Notebook\n\nid: aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\nparent_id: \ntype_: 2")
        const before = fixture.syncFolderSnapshot(folder)
        fixture.setSetting("Connection/port", 5555)
        fixture.setSetting("Connection/syncFolder", folder)
        fixture.setSetting("SampleLibrary/last", "sample-note")
        // A stored size inside the 800 x 800 px offscreen screen, so Main keeps it as stored.
        fixture.setSetting("Window/width", 760)
        fixture.setSetting("Window/height", 600)
        // Per-notebook covers (JOPL-0069) live in their own category and survive Restore defaults.
        fixture.setSetting("NotebookCovers/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", 3)
        fixture.setSetting("Shelf/cardSize", "large")
        fixture.setSetting("Shelf/notebookOrder", "created-desc")
        fixture.setSetting("Shelf/noteOrder", "title-asc")
        fixture.setSetting("Layout/showSidebar", false)
        openWindow()
        compare(win.librarySource, "folder")
        compare(win.sidebarPreferred, false)
        const dialog = openWithShortcut()
        compare(findChild(dialog.contentItem, "syncFolderPreference").text, folder)
        const port = findChild(dialog.contentItem, "portPreference")
        compare(port.value, 5555)
        const cardSize = findChild(dialog.contentItem, "cardSizePreference")
        compare(win.cardSize, "large")
        compare(cardSize.currentValue, "large")
        const notebookOrder = findChild(dialog.contentItem, "notebookOrderPreference")
        const noteOrder = findChild(dialog.contentItem, "noteOrderPreference")
        compare(notebookOrder.currentValue, "created-desc")
        compare(noteOrder.currentValue, "title-asc")

        dialog.reset()
        const stored = fixture.settingsValues()
        compare(Number(stored["Connection/port"]), 41184)
        compare(win.connectedPort, 41184)
        compare(port.value, 41184)
        // The JOPL-0037 card sizing is the default (JOPL-0134).
        compare(stored["Shelf/cardSize"], "medium")
        compare(win.cardSize, "medium")
        compare(cardSize.currentValue, "medium")
        // The earlier orders are the defaults (JOPL-0135).
        compare(stored["Shelf/notebookOrder"], "title-asc")
        compare(stored["Shelf/noteOrder"], "updated-desc")
        compare(win.notebookOrder, "title-asc")
        compare(win.noteOrder, "updated-desc")
        compare(notebookOrder.currentValue, "title-asc")
        compare(noteOrder.currentValue, "updated-desc")
        // The sidebar shows again beside notes (JOPL-0202).
        compare(String(stored["Layout/showSidebar"]), "true")
        compare(win.sidebarPreferred, true)
        compare(stored["Connection/syncFolder"], folder)
        compare(stored["SampleLibrary/last"], "sample-note")
        compare(Number(stored["Window/width"]), 760)
        compare(Number(stored["Window/height"]), 600)
        compare(Number(stored["NotebookCovers/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"]), 3)
        compare(win.librarySource, "folder")
        compare(fixture.syncFolderSnapshot(folder), before)
    }

    // The card size control stores the choice, the shelf follows it at once, and a new window
    // reads it again (JOPL-0134).
    function test_cardSizeChoiceIsStored() {
        fixture.setSetting("Window/width", 800)
        fixture.setSetting("Window/height", 700)
        openWindow()
        compare(win.cardSize, "medium")
        const dialog = openWithShortcut()
        const cardSize = findChild(dialog.contentItem, "cardSizePreference")
        compare(cardSize.currentValue, "medium")
        compare(cardSize.model.map(entry => entry.text), ["None", "Small", "Medium", "Large"])
        cardSize.forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_Down)
        compare(cardSize.currentValue, "large")
        compare(fixture.settingsValues()["Shelf/cardSize"], "large")
        compare(win.cardSize, "large")
        keyClick(Qt.Key_Up)
        keyClick(Qt.Key_Up)
        compare(win.cardSize, "small")
        compare(fixture.settingsValues()["Shelf/cardSize"], "small")
        keyClick(Qt.Key_Home)
        compare(win.cardSize, "none")
        compare(fixture.settingsValues()["Shelf/cardSize"], "none")
        dialog.reset()
        compare(cardSize.currentValue, "medium", "Restore defaults updates a control the user changed")
        compare(win.cardSize, "medium")
        keyClick(Qt.Key_Home)
        compare(win.cardSize, "none")
        dialog.close()
        tryCompare(dialog, "visible", false)

        win.destroy()
        win = null
        openWindow()
        compare(win.cardSize, "none", "The choice persists across restarts")
        compare(openWithShortcut().contentItem.children.length > 0, true)
        compare(findChild(configureDialog().contentItem, "cardSizePreference").currentValue, "none")
    }

    // A sample card next to the card size choice has the shelf card's dimensions for each size and
    // draws the shelf's cover (JOPL-0173).
    function test_cardSizeSampleFollowsTheChoice() {
        openWindow()
        const dialog = openWithShortcut()
        const cardSize = findChild(dialog.contentItem, "cardSizePreference")
        const sample = findChild(dialog.contentItem, "cardSizeSample")
        verify(sample)
        verify(sample.visible)
        cardSize.forceActiveFocus(Qt.TabFocusReason)
        const shown = {}
        for (const [key, size] of [[Qt.Key_Home, "none"], [Qt.Key_Down, "small"], [Qt.Key_Down, "medium"], [Qt.Key_Down, "large"]]) {
            keyClick(key)
            compare(win.cardSize, size)
            compare(!!findVisibleItem(sample, item => String(item).startsWith("Jacket")), size !== "none",
                    size + " preview artwork visibility")
            const shelf = win.cardDimensions[size]
            verify(shelf.width > 0 && shelf.height > 0, size + " has shelf dimensions")
            compare(sample.width, shelf.width, size + " sample width")
            compare(sample.height, shelf.height, size + " sample height")
            compare(win.cardDimension.height, shelf.height, "the shelf uses the " + size + " card height")
            shown[size] = sample.mapToItem(dialog.contentItem, sample.width, sample.height).x
                - sample.mapToItem(dialog.contentItem, 0, 0).x
        }
        verify(shown.small < shown.medium && shown.medium < shown.large, JSON.stringify(shown))
    }

    // The sort order controls offer every order, store the choice and keep it in a new window (JOPL-0135).
    function test_sortOrderChoicesAreStored() {
        openWindow()
        const dialog = openWithShortcut()
        const orders = ["title-asc", "title-desc", "updated-desc", "updated-asc", "created-desc", "created-asc"]
        for (const name of ["notebookOrder", "noteOrder"]) {
            const control = findChild(dialog.contentItem, name + "Preference")
            compare(control.model.map(entry => entry.value), orders)
            compare(control.currentValue, win[name])
            control.forceActiveFocus(Qt.TabFocusReason)
            keyClick(Qt.Key_End)
            compare(control.currentValue, "created-asc")
            compare(win[name], "created-asc")
            compare(fixture.settingsValues()["Shelf/" + name], "created-asc")
        }
        dialog.close()
        tryCompare(dialog, "visible", false)
        win.destroy()
        win = null
        openWindow()
        compare(win.notebookOrder, "created-asc", "The notebook order persists across restarts")
        compare(win.noteOrder, "created-asc", "The note order persists across restarts")
    }

    // The dialog fits the narrow 720 px window with a 16 pt font.
    function test_dialogFitsTheNarrowWindow() {
        fixture.setSetting("Window/width", 720)
        fixture.setSetting("Window/height", 600)
        win = faristol.createObject(test, {font: Qt.font({pointSize: 16})})
        verify(win)
        verify(waitForPolish(win))
        const dialog = openWithShortcut()
        verify(dialog.width <= win.width, dialog.width + " fits " + win.width)
        verify(dialog.height <= win.height, dialog.height + " fits " + win.height)
        for (const name of ["syncFolderPreference", "chooseSyncFolderPreference", "portPreference",
                "cardSizePreference", "notebookOrderPreference", "noteOrderPreference", "restoreDefaultsScope"]) {
            const control = findChild(dialog.contentItem, name)
            const corner = control.mapToItem(dialog.contentItem, 0, 0)
            verify(corner.y + control.height <= dialog.contentItem.height + 0.5, name + " is inside the dialog")
            verify(corner.x + control.width <= dialog.contentItem.width + 0.5, name + " fits the dialog width")
        }
        // The card size sample shows scaled, so its drawn corners must fit at every size (JOPL-0173).
        const cardSize = findChild(dialog.contentItem, "cardSizePreference")
        const sample = findChild(dialog.contentItem, "cardSizeSample")
        cardSize.forceActiveFocus(Qt.TabFocusReason)
        for (const key of [Qt.Key_Home, Qt.Key_Down, Qt.Key_Down, Qt.Key_Down]) {
            keyClick(key)
            verify(waitForPolish(win))
            const topLeft = sample.mapToItem(dialog.contentItem, 0, 0)
            const bottomRight = sample.mapToItem(dialog.contentItem, sample.width, sample.height)
            verify(topLeft.x >= -0.5 && topLeft.y >= -0.5, win.cardSize + " sample starts inside the dialog")
            verify(bottomRight.x <= dialog.contentItem.width + 0.5 && bottomRight.y <= dialog.contentItem.height + 0.5,
                   win.cardSize + " sample is inside the dialog")
        }
    }

    function scrollingAncestor(item) {
        for (let ancestor = item.parent; ancestor; ancestor = ancestor.parent) {
            if (ancestor.flicking !== undefined)
                return ancestor
        }
        return null
    }

    // Scrolled API Server content stays inside the scroll viewport, not over the title (issue #7).
    function test_apiServerDialogClipsScrolledContent() {
        fixture.setSetting("Window/width", 720)
        fixture.setSetting("Window/height", 400)
        const host = apiFixture.createApiSettingsFixture()
        verify(host)
        openWindow({faristolApiHost: host})
        const configure = openWithShortcut()
        pressApiButton(configure.contentItem, "apiServerSettings")
        const dialog = windowObject("apiServerDialog")
        tryCompare(dialog, "opened", true)
        verify(waitForPolish(win))

        const status = findChild(dialog.contentItem, "apiListenerStatus")
        const viewport = scrollingAncestor(status)
        verify(viewport)
        verify(viewport.contentHeight > viewport.height,
               viewport.contentHeight + " needs to scroll in " + viewport.height)
        viewport.contentY = viewport.contentHeight - viewport.height
        verify(waitForPolish(win))
        verify(status.mapToItem(viewport, 0, 0).y + status.height < 0, "the listener status scrolled above the viewport")
        verify(viewport.clip, "the viewport clips content scrolled past its edges")
    }

    function visibleText(item, text) {
        return findVisibleItem(item, candidate => candidate.text === text)
    }

    // The page shows Library and Display FormCard groups, a description for every setting and
    // the scope of Restore defaults, and the dialog is as tall as its content (JOPL-0168).
    function test_formCardGroupsDescribeEachSetting() {
        openWindow()
        const dialog = openWithShortcut()
        const page = dialog.contentItem
        for (const text of ["Library", "Display",
                "Faristol reads and saves notes here.",
                "Where Joplin's Web Clipper listens.",
                "Choose a cover size or show just the title panel.",
                "The order of notebooks on the shelf.",
                "The order of notes in a notebook."])
            verify(visibleText(page, text), text + " is shown")
        const scope = findChild(page, "restoreDefaultsScope")
        verify(scope.visible)
        verify(/port, card size, sort orders and sidebar/.test(scope.text), scope.text)
        compare(page.background, null, "the page paints no inset of its own")
        compare(page.height, page.implicitHeight, "the dialog follows the page height")
    }

    // A disabled control says why it cannot change (JOPL-0168).
    function test_disabledControlsStateTheirReason() {
        openWindow()
        const dialog = openWithShortcut()
        win.pending = true
        const reason = "Wait until Faristol finishes loading or saving."
        verify(!findChild(dialog.contentItem, "portPreference").enabled)
        verify(!findChild(dialog.contentItem, "chooseSyncFolderPreference").enabled)
        let shown = 0
        const count = item => {
            if (item.visible && item.text === reason)
                ++shown
            for (const child of item.children)
                count(child)
        }
        count(dialog.contentItem)
        compare(shown, 2, "the sync folder and the port both state the reason")
        win.pending = false
        verify(findChild(dialog.contentItem, "portPreference").enabled)
        verify(!visibleText(dialog.contentItem, reason))
    }

    // The middle-elided sync folder shows its full path on hover (JOPL-0168).
    function test_syncFolderPathShowsOnHover() {
        const folder = fixture.makeSyncFolder(JSON.stringify({
            version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"
        }))
        fixture.setSetting("Connection/syncFolder", folder)
        openWindow()
        const dialog = openWithShortcut()
        const path = findChild(dialog.contentItem, "syncFolderPreference")
        compare(path.text, folder)
        compare(path.pathToolTip.text, folder)
        mouseMove(path, path.width / 2, path.height / 2)
        tryCompare(path.pathToolTip, "visible", true)
    }

    // A typed value outside the port range shows an inline status and stores nothing (JOPL-0168).
    function test_invalidPortShowsStatus() {
        openWindow()
        const dialog = openWithShortcut()
        const port = findChild(dialog.contentItem, "portPreference")
        const status = findChild(dialog.contentItem, "portStatus")
        tryCompare(port, "activeFocus", true)
        verify(!status.visible)
        // Port 0 is outside the range; the spin box keeps its last valid value.
        keyClick(Qt.Key_A, Qt.ControlModifier)
        keyClick(Qt.Key_0)
        tryCompare(status, "visible", true)
        compare(port.value, 41184)
        compare(fixture.settingsValues()["Connection/port"], undefined)
        keyClick(Qt.Key_A, Qt.ControlModifier)
        keyClick(Qt.Key_8)
        tryCompare(status, "visible", false)
    }

    function test_closeReturnsFocus() {
        openWindow()
        const dialog = openWithShortcut()
        dialog.close()
        tryCompare(dialog, "visible", false)
        tryVerify(() => !!win.activeFocusItem && win.activeFocusItem !== findChild(dialog.contentItem, "portPreference"))
    }
}
