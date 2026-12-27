import QtQuick
import QtQuick.Controls as C
import QtTest
import com.canpicasoft.faristol.library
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
        if (win) {
            win.setTextSizePreference("normal")
            win.destroy()
        }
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
        // The platform's text for Ctrl+Shift+, which is "⇧⌘," on macOS.
        compare(shortcut.nativeText, fixture.nativeShortcut("Ctrl+Shift+,"))
        keyClick(Qt.Key_Comma, Qt.ControlModifier | Qt.ShiftModifier)
        const dialog = configureDialog()
        tryCompare(dialog, "opened", true)
        return dialog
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

    // Configure Faristol… is in the application menu, with its shortcut in the label.
    function test_actionUsesConfigureIcon() {
        openWindow()
        const menu = openAppMenu()
        const action = appMenuItem(menu, "configureAction")
        verify(action.visible)
        const shortcut = windowObject("configureShortcut")
        compare(action.text, "Configure Faristol… (" + shortcut.nativeText + ")")
        compare(action.icon.name, "configure")
        verify(waitForPolish(win))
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

    // Writes a sync folder with the notebooks {id, title, parent}, in the given file order.
    function apiNotebooks(notebooks) {
        const folder = fixture.makeSyncFolder(JSON.stringify({
            version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"
        }))
        for (const notebook of notebooks) {
            fixture.writeSyncFile(folder, notebook.id + ".md",
                `${notebook.title}\n\nid: ${notebook.id}\nparent_id: ${notebook.parent ?? ""}\ntype_: 2`)
        }
        return folder
    }

    function apiLibrary(title, notebookId) {
        return apiNotebooks([{id: notebookId, title}])
    }

    // Opens the API Server dialog on `folder` as the selected library and returns its page.
    function openApiServerPage(host, folder) {
        fixture.setSetting("Connection/syncFolder", folder)
        openWindow({faristolApiHost: host})
        tryCompare(host, "currentLibrary", folder)
        const configure = openWithShortcut()
        pressApiButton(configure.contentItem, "apiServerSettings")
        const dialog = windowObject("apiServerDialog")
        tryCompare(dialog, "opened", true)
        const page = dialog.contentItem
        page.port = 0
        pressApiButton(page, "apiUseCurrentLibrary")
        compare(host.selectedLibrary, folder)
        return page
    }

    // The delegate that shows the notebook `id` in a notebook scope picker, or null.
    function scopeRow(picker, id) {
        const index = picker.rows.findIndex(row => row.id === id)
        for (const item of apiControl(picker, "notebookScopeList").contentItem.children) {
            if (item.objectName === "notebookScopeRow" && item.visible && item.index === index
                    && item.modelData?.id === id)
                return item
        }
        return null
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
        compare(page.port, 8443)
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
        compare(mcpStatus.description, "Lets approved local clients read the selected library over MCP. "
            + "Registered clients can also make the changes that their grants allow.")
        verify(!mcpCopy.enabled)
        verify(host.listeningOnLoopback)
        pressApiButton(page, "apiMcpEnabled")
        verify(mcpToggle.checked)
        verify(host.mcpEnabled)
        compare(mcpStatus.text, "MCP endpoint unavailable")
        compare(mcpStatus.description, "Start the API server with a library selected.")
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
        verify(host.listeningOnLoopback)
        compare(mcpStatus.text, "MCP endpoint available")
        compare(mcpStatus.description, mcpUrl)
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
        compare(scopes.count, 2)
        verify(scopes.shown[0].all)
        compare(scopes.currentIndex, -1)
        verify(!grant.standardButton(C.Dialog.Ok).enabled)
        scopes.forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_End)
        tryCompare(scopes, "currentValue", notebookId)
        compare(apiControl(scopes, "notebookScopePath").text, "First notebook")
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
        const summary = apiControl(page, "apiClientGrant").description
        verify(summary.includes("Notebook subtree First notebook"), summary)
        verify(!summary.includes(notebookId), summary)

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

    // The status bar shows the API server and MCP state, and each indicator opens the API
    // Server settings (issue #22).
    function test_statusBarShowsServerState() {
        const host = apiFixture.createApiSettingsFixture()
        verify(host)
        const page = openApiServerPage(host, apiLibrary("Notebook", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"))
        const dialog = windowObject("apiServerDialog")
        verify(!configureDialog().visible, "API Server takes Configure Faristol's place")
        dialog.close()
        tryCompare(dialog, "visible", false)
        tryCompare(configureDialog(), "opened", true, 5000, "Closing the page returns to Configure Faristol")
        configureDialog().close()
        tryCompare(configureDialog(), "visible", false)
        // Closing Configure Faristol gives the focus back to the shelf in a deferred call. Wait
        // for it, or it can take the focus from the indicator between the key press and release.
        tryVerify(() => win.contains(findChild(win.contentItem, "shelfList"), win.activeFocusItem))
        const api = apiControl(win.contentItem, "apiServerIndicator")
        const mcp = apiControl(win.contentItem, "mcpServerIndicator")
        verify(api.visible)
        verify(mcp.visible)
        compare(api.text, "API")
        compare(mcp.text, "MCP")
        compare(api.Accessible.name, "API server off")
        compare(mcp.Accessible.name, "MCP server off")
        compare(api.C.ToolTip.text, "API server off")
        compare(api.icon.name, "network-disconnect")

        host.mcpEnabled = true
        compare(mcp.Accessible.name, "MCP server off", "MCP needs the API server")
        verify(host.start("127.0.0.1", 0))
        compare(api.Accessible.name, "API server on")
        compare(api.icon.name, "network-connect")
        compare(api.C.ToolTip.text, "API server on: " + String(host.listeningUrl))
        compare(api.Accessible.description, String(host.listeningUrl))
        compare(mcp.Accessible.name, "MCP server on")
        compare(mcp.C.ToolTip.text, "MCP server on: " + String(host.mcpUrl))
        verify(String(host.mcpUrl).length > 0)
        host.mcpEnabled = false
        compare(mcp.Accessible.name, "MCP server off")
        compare(mcp.icon.name, "network-disconnect")
        compare(mcp.Accessible.description, "")

        pressApiButton(win.contentItem, "mcpServerIndicator")
        tryCompare(dialog, "opened", true)
        verify(!configureDialog().visible, "the indicator opens the API Server settings directly")
        compare(dialog.contentItem, page)
        dialog.close()
        tryCompare(dialog, "visible", false)
        tryCompare(mcp, "activeFocus", true)

        host.stop()
        compare(api.Accessible.name, "API server off")
        compare(api.Accessible.description, "")
    }

    // Closing Configure Faristol queues a focus restore. A control that takes the focus before
    // the restore runs keeps it, so a key press right after the close reaches that control.
    function test_queuedFocusRestoreKeepsTakenFocus() {
        const host = apiFixture.createApiSettingsFixture()
        verify(host)
        fixture.setSetting("Connection/syncFolder", apiLibrary("Notebook", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"))
        openWindow({faristolApiHost: host})
        const dialog = windowObject("apiServerDialog")
        const configure = openWithShortcut()
        const indicator = apiControl(win.contentItem, "mcpServerIndicator")
        // The dialog's own closed handler runs first and queues the restore.
        const takeFocus = () => indicator.forceActiveFocus(Qt.TabFocusReason)
        configure.closed.connect(takeFocus)
        configure.close()
        tryCompare(configure, "visible", false)
        configure.closed.disconnect(takeFocus)
        // Calls queued with Qt.callLater run in order, so the restore has run when this flag is set.
        let queuedCallsDone = false
        Qt.callLater(() => queuedCallsDone = true)
        tryVerify(() => queuedCallsDone)
        verify(indicator.activeFocus, String(win.activeFocusItem))
        keyClick(Qt.Key_Space)
        tryCompare(dialog, "opened", true)
    }

    // API Server opens in Configure Faristol's place, not over it. Back returns to Configure with
    // the focus on the API Server button; from the status bar the page has no Back.
    function test_apiServerReplacesConfigureAndGoesBack() {
        const host = apiFixture.createApiSettingsFixture()
        verify(host)
        fixture.setSetting("Connection/syncFolder", apiLibrary("Notebook", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"))
        openWindow({faristolApiHost: host})
        const configure = openWithShortcut()
        pressApiButton(configure.contentItem, "apiServerSettings")
        const dialog = windowObject("apiServerDialog")
        tryCompare(dialog, "opened", true)
        tryCompare(configure, "visible", false)
        const back = findChild(dialog.header, "apiServerDialogBack")
        verify(back && back.visible, "The page has a Back action")
        compare(back.Accessible.name, "Back to Configure Faristol")
        mouseClick(back)
        tryCompare(dialog, "visible", false)
        tryCompare(configure, "opened", true)
        tryCompare(apiControl(configure.contentItem, "apiServerSettings"), "activeFocus", true)
        configure.close()
        tryCompare(configure, "visible", false)

        tryVerify(() => win.contains(findChild(win.contentItem, "shelfList"), win.activeFocusItem))
        pressApiButton(win.contentItem, "apiServerIndicator")
        tryCompare(dialog, "opened", true)
        verify(!findChild(dialog.header, "apiServerDialogBack").visible, "No Back without Configure")
        dialog.close()
        tryCompare(dialog, "visible", false)
    }

    function test_statusBarHidesServerStateWithoutHost() {
        openWindow()
        verify(!findChild(win.contentItem, "apiServerIndicator").visible)
        verify(!findChild(win.contentItem, "mcpServerIndicator").visible)
    }

    // The page opens on the stored listener. 192.0.2.1 is a documentation address (RFC 5737), so
    // it is not local: the page prepends it and selects it, so the user sees what was stored.
    function test_apiServerPagePrefillsStoredListener() {
        const host = apiFixture.createApiSettingsFixture({"ApiServer/address": "192.0.2.1", "ApiServer/port": 9443})
        verify(host)
        fixture.setSetting("Connection/syncFolder", apiLibrary("Notebook", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"))
        openWindow({faristolApiHost: host})
        const configure = openWithShortcut()
        pressApiButton(configure.contentItem, "apiServerSettings")
        const dialog = windowObject("apiServerDialog")
        tryCompare(dialog, "opened", true)
        const page = dialog.contentItem
        compare(page.port, 9443)
        compare(page.address, "192.0.2.1")
        compare(page.addresses[0], "192.0.2.1")
        compare(apiControl(page, "apiListenAddress").currentText, "192.0.2.1")
        verify(!host.running)
    }

    // Start at launch is off and unavailable until a start stores a listener. The user's Stop does
    // not change it (issue #60).
    function test_apiStartAtLaunchToggle() {
        const host = apiFixture.createApiSettingsFixture()
        verify(host)
        const folder = apiLibrary("Notebook", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa")
        const page = openApiServerPage(host, folder)
        const toggle = apiControl(page, "apiStartAtLaunch")
        const details = apiControl(page, "apiStartAtLaunchDetails")
        verify(!toggle.enabled)
        verify(!toggle.checked)
        compare(details.text, "Start the API server once to choose this.")
        compare(toggle.Accessible.description, details.text)

        pressApiButton(page, "apiStartStop")
        tryCompare(host, "running", true)
        verify(toggle.enabled)
        verify(!toggle.checked)
        compare(details.text, "Uses 127.0.0.1 on an available port and the library " + folder
            + ", from the last successful start.")

        pressApiButton(page, "apiStartAtLaunch")
        verify(toggle.checked)
        verify(host.startAtLaunch)

        pressApiButton(page, "apiStartStop")
        tryCompare(host, "running", false)
        verify(toggle.checked)
        verify(host.startAtLaunch)

        pressApiButton(page, "apiStartAtLaunch")
        verify(!toggle.checked)
        verify(!host.startAtLaunch)
    }

    // A configured address that is not loopback clears listeningOnLoopback. 192.0.2.1 is a
    // documentation address (RFC 5737), so the listener cannot bind it and nothing is exposed.
    function test_apiNonLoopbackAddressIsNotLoopback() {
        const host = apiFixture.createApiSettingsFixture()
        verify(host)
        const page = openApiServerPage(host, apiLibrary("Notebook", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"))
        host.mcpEnabled = true
        verify(host.listeningOnLoopback)
        verify(!host.start("192.0.2.1", 0))
        verify(!host.listeningOnLoopback)
        const mcpStatus = apiControl(page, "apiMcpStatus")
        compare(mcpStatus.text, "MCP endpoint unavailable")
        compare(mcpStatus.description, "Start the API server with a library selected.")
        verify(host.start("127.0.0.1", 0))
        verify(host.listeningOnLoopback)
        host.stop()
    }

    // The page with a stand-in host that serves MCP on a network address. A real listener on a
    // network address would need a LAN interface, so the stand-in carries the host properties the
    // MCP card reads.
    Component {
        id: networkApiHost
        QtObject {
            property bool running: true
            property url listeningUrl: "https://192.0.2.1:8443"
            property bool mcpEnabled: true
            property url mcpUrl: "https://192.0.2.1:8443/mcp"
            property bool listeningOnLoopback: false
            property string selectedLibrary: "/library"
            property string currentLibrary: "/library"
            property var notebooks: []
            property var activity: []
            property string errorString: ""
            property string refreshMessage: ""
            signal clientsChanged()
            function registeredClients() { return [] }
        }
    }
    Component { id: apiServerPage; Faristol.ApiServerPage {} }

    function test_apiMcpStatusOnNetworkAddress() {
        const host = createTemporaryObject(networkApiHost, test)
        const page = createTemporaryObject(apiServerPage, test, {host})
        verify(page)
        const mcpStatus = apiControl(page, "apiMcpStatus")
        compare(mcpStatus.text, "MCP endpoint available")
        compare(mcpStatus.description, "https://192.0.2.1:8443/mcp\n"
            + "Only registered clients with a notebook grant can connect here. "
            + "They get the MCP tools that their grants allow. "
            + "They sign in with approval in this window, or with client credentials.")
        compare(mcpStatus.Accessible.role, Accessible.StatusBar)
        verify(mcpStatus.Accessible.name.includes("Only registered clients"))
        verify(apiControl(page, "apiCopyMcpUrl").enabled)
        host.listeningOnLoopback = true
        compare(mcpStatus.description, "https://192.0.2.1:8443/mcp")
    }

    // The notebook scope of a grant is a tree: it starts collapsed, expands with the keys and the
    // mouse, highlights the subtree, shows the path, and pins "All notebooks" first.
    function test_apiNotebookScopeTree() {
        const ids = {
            work: "11111111111111111111111111111111", home: "22222222222222222222222222222222",
            workProjects: "33333333333333333333333333333333", homeProjects: "44444444444444444444444444444444",
            faristol: "55555555555555555555555555555555", lost: "66666666666666666666666666666666"
        }
        const host = apiFixture.createApiSettingsFixture()
        verify(host)
        const page = openApiServerPage(host, apiNotebooks([
            {id: ids.work, title: "Work"},
            {id: ids.faristol, title: "Faristol", parent: ids.workProjects},
            {id: ids.home, title: "Home"},
            {id: ids.lost, title: "Lost %1", parent: "ffffffffffffffffffffffffffffffff"},
            {id: ids.workProjects, title: "Projects", parent: ids.work},
            {id: ids.homeProjects, title: "Projects", parent: ids.home}
        ]))

        pressApiButton(page, "apiCreateClient")
        const grant = apiControl(page, "apiGrantDialog")
        tryCompare(grant, "opened", true)
        apiControl(grant, "apiClientName").text = "Tree agent"
        const picker = apiControl(grant, "apiNotebookScope")
        const list = apiControl(picker, "notebookScopeList")
        const path = apiControl(picker, "notebookScopePath")
        const labels = () => picker.shown.map(row => row.label).join(", ")
        compare(labels(), "All notebooks, Home, Lost %1, Work", "The All row and the sorted top level show")
        verify(picker.shown[0].all)
        compare(picker.currentIndex, -1)
        compare(path.text, "")
        verify(!grant.standardButton(C.Dialog.Ok).enabled)

        picker.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(list, "activeFocus", true)
        keyClick(Qt.Key_Down)
        tryCompare(picker, "currentValue", "")
        keyClick(Qt.Key_Down)
        tryCompare(picker, "currentValue", ids.home)
        keyClick(Qt.Key_End)
        tryCompare(picker, "currentValue", ids.work)
        keyClick(Qt.Key_Right)
        tryVerify(() => labels() === "All notebooks, Home, Lost %1, Work, Projects", 5000, "Right expands Work")
        compare(picker.currentValue, ids.work)
        keyClick(Qt.Key_Right)
        tryCompare(picker, "currentValue", ids.workProjects)
        const workProjectsPath = path.text
        compare(workProjectsPath, "Work  \u203a  Projects")
        keyClick(Qt.Key_Right)
        keyClick(Qt.Key_Right)
        tryCompare(picker, "currentValue", ids.faristol)
        compare(path.text, "Work  \u203a  Projects  \u203a  Faristol")
        keyClick(Qt.Key_Left)
        tryCompare(picker, "currentValue", ids.workProjects, 5000, "Left on a child goes to its parent")

        tryVerify(() => picker.coveredIds.has(ids.faristol) && picker.coveredIds.size === 1,
                  5000, "Only the descendants of the selection are covered")
        verify(picker.isCovered(ids.faristol) && !picker.isCovered(ids.workProjects))
        tryVerify(() => scopeRow(picker, ids.faristol)?.covered === true)
        verify(scopeRow(picker, ids.workProjects).selected)
        verify(!scopeRow(picker, ids.workProjects).covered)

        keyClick(Qt.Key_Left)
        tryVerify(() => !picker.expandedIds.has(ids.workProjects), 5000, "Left collapses an expanded row")
        compare(labels(), "All notebooks, Home, Lost %1, Work, Projects")
        compare(picker.currentValue, ids.workProjects)
        keyClick(Qt.Key_Right)
        keyClick(Qt.Key_Right)
        tryCompare(picker, "currentValue", ids.faristol)

        // Collapsing an ancestor of the selection selects the ancestor.
        verify(waitForPolish(win))
        tryVerify(() => scopeRow(picker, ids.work))
        mouseClick(findChild(scopeRow(picker, ids.work), "notebookScopeExpander"))
        tryCompare(picker, "currentValue", ids.work)
        tryVerify(() => labels() === "All notebooks, Home, Lost %1, Work", 5000, "The click collapses Work")
        verify(waitForPolish(win))
        tryVerify(() => scopeRow(picker, ids.home))
        mouseClick(findChild(scopeRow(picker, ids.home), "notebookScopeExpander"))
        tryVerify(() => labels() === "All notebooks, Home, Projects, Lost %1, Work", 5000, "The click expands Home")
        compare(picker.currentValue, ids.work)

        // Duplicate titles differ by path.
        tryCompare(list, "activeFocus", true)
        keyClick(Qt.Key_Home)
        keyClick(Qt.Key_Down)
        keyClick(Qt.Key_Down)
        tryCompare(picker, "currentValue", ids.homeProjects)
        compare(path.text, "Home  \u203a  Projects")
        verify(path.text !== workProjectsPath)

        // Work › Projects stays expanded below a collapsed Work, so End reaches Faristol.
        keyClick(Qt.Key_End)
        keyClick(Qt.Key_Right)
        keyClick(Qt.Key_End)
        tryCompare(picker, "currentValue", ids.faristol)
        verify(grant.standardButton(C.Dialog.Ok).enabled)
        grant.accept()
        const credentials = apiControl(page, "apiSecretDialog")
        tryCompare(credentials, "opened", true)
        credentials.close()
        tryCompare(credentials, "opened", false)
        compare(page.clients[0].grant, {root: ids.faristol, notesWrite: false, notebooksWrite: false})
        // The rows rebuild when the clients reload, so read the summary again after each change.
        const summary = () => apiControl(page, "apiClientGrant").description
        verify(summary().includes("Notebook subtree Work  \u203a  Projects  \u203a  Faristol"), summary())

        // Editing reveals the stored notebook and pins "All notebooks" first.
        pressApiButton(page, "apiEditGrant")
        tryCompare(grant, "opened", true)
        compare(labels(), "All notebooks, Home, Lost %1, Work, Projects, Faristol")
        verify(picker.shown[0].all)
        compare(picker.currentValue, ids.faristol)
        verify(picker.expandedIds.has(ids.work) && picker.expandedIds.has(ids.workProjects))
        compare(picker.expandedIds.size, 2)
        // "All notebooks" stays at the top of the tree while the list shows Faristol.
        const pinned = list.headerItem
        verify(pinned && pinned.visible)
        compare(pinned.mapToItem(list, 0, 0).y, 0)
        tryVerify(() => scopeRow(picker, ids.faristol)?.mapToItem(list, 0, 0).y >= pinned.height)
        compare(path.text, "Work  \u203a  Projects  \u203a  Faristol")
        tryCompare(list, "activeFocus", true)
        keyClick(Qt.Key_Home)
        tryCompare(picker, "currentValue", "")
        compare(picker.currentIndex, 0)
        compare(path.text, "All notebooks")
        tryVerify(() => Object.values(ids).every(id => picker.isCovered(id)), 5000, "All covers every notebook")
        grant.accept()
        compare(page.clients[0].grant, {root: "", notesWrite: false, notebooksWrite: false})
        verify(summary().startsWith("All notebooks"), summary())

        // The orphan sits at the top level and can be stored.
        pressApiButton(page, "apiEditGrant")
        tryCompare(grant, "opened", true)
        compare(picker.currentIndex, 0)
        compare(labels(), "All notebooks, Home, Lost %1, Work")
        tryCompare(list, "activeFocus", true)
        keyClick(Qt.Key_Down)
        keyClick(Qt.Key_Down)
        tryCompare(picker, "currentValue", ids.lost)
        compare(path.text, "Lost %1")
        grant.accept()
        compare(page.clients[0].grant, {root: ids.lost, notesWrite: false, notebooksWrite: false})
        // A "%1" in the title stays as it is in the summary.
        compare(summary(), "Notebook subtree Lost %1\nRead")
    }

    // GitHub issue #20: a new client can get a library-wide grant in one step. The Create dialog
    // pins "All notebooks" first, as the Edit dialog does, and chooses nothing until the user does.
    function test_apiCreateClientWithAllNotebooks() {
        const notebookId = "77777777777777777777777777777777"
        const host = apiFixture.createApiSettingsFixture()
        verify(host)
        const page = openApiServerPage(host, apiNotebooks([{id: notebookId, title: "Inbox"}]))

        pressApiButton(page, "apiCreateClient")
        const grant = apiControl(page, "apiGrantDialog")
        tryCompare(grant, "opened", true)
        apiControl(grant, "apiClientName").text = "Library agent"
        const picker = apiControl(grant, "apiNotebookScope")
        compare(picker.shown.map(row => row.label).join(", "), "All notebooks, Inbox")
        compare(picker.currentIndex, -1)
        verify(!grant.standardButton(C.Dialog.Ok).enabled)

        picker.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(apiControl(picker, "notebookScopeList"), "activeFocus", true)
        keyClick(Qt.Key_Home)
        tryCompare(picker, "currentValue", "")
        compare(apiControl(picker, "notebookScopePath").text, "All notebooks")
        const notebookWrite = apiControl(grant, "apiGrantNotebooksWrite")
        notebookWrite.forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_Space)
        verify(notebookWrite.checked)
        verify(grant.standardButton(C.Dialog.Ok).enabled)
        grant.accept()

        const credentials = apiControl(page, "apiSecretDialog")
        tryCompare(credentials, "opened", true)
        credentials.close()
        tryCompare(credentials, "opened", false)
        compare(page.clients.length, 1)
        compare(page.clients[0].grant, {root: "", notesWrite: false, notebooksWrite: true})
        verify(apiControl(page, "apiClientGrant").description.startsWith("All notebooks"))
    }

    // Every registered client has its own row, and each row's actions act on that client only.
    function test_apiClientsListedAsRows() {
        const host = apiFixture.createApiSettingsFixture()
        verify(host)
        const page = openApiServerPage(host, apiNotebooks([{id: "88888888888888888888888888888888", title: "Inbox"}]))
        verify(host.createClient("First agent", "").secret)
        verify(host.createClient("Agent %2", "", true).secret)
        tryCompare(page.clients, "length", 2)

        const row = name => findVisibleItem(page, item => item.objectName === "apiClientGrant" && item.text.startsWith(name))
        const second = page.clients.find(entry => entry.name === "Agent %2")
        verify(row("First agent"))
        compare(row("Agent %2").text, "Agent %2", "The client's name comes first, without its ID")
        const ids = []
        for (const item of page.children)
            ids.push(...(function collect(node) {
                const found = node.objectName === "apiClientId" && node.visible ? [node.text] : []
                for (const child of node.children)
                    found.push(...collect(child))
                return found
            })(item))
        verify(ids.includes(second.id), "The client ID shows on its own selectable line")
        compare(row("Agent %2").description, "All notebooks\nRead, Write notes")

        const revoke = findVisibleItem(page, item => item.objectName === "apiRevokeClient"
                                       && item.Accessible.name === "Revoke Agent %2")
        verify(revoke)
        revoke.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(revoke, "activeFocus", true)
        keyClick(Qt.Key_Space)
        const clientAction = apiControl(page, "apiClientAction")
        tryCompare(clientAction, "opened", true)
        compare(clientAction.clientId, second.id)
        clientAction.accept()
        tryCompare(page.clients, "length", 1)
        compare(page.clients[0].name, "First agent")
        verify(!row("Agent %2"))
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
        // The KDE desktop style sets the value from each typed port. Fusion (macOS) sets it when
        // the edit ends and shows the typed text until then.
        if (fixture.controlsStyle === "org.kde.desktop")
            compare(port.value, 41185)
        else
            compare(port.contentItem.text, "41185")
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
        compare(win.librarySource, LibrarySource.Folder)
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
        compare(win.librarySource, LibrarySource.Folder)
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

    // The text size choice stores the step by name, the window font follows it at once, Restore
    // defaults sets Normal again, and a new window reads the stored step. A stored value that
    // names no step gives Normal (issue #71).
    function test_textSizeChoiceIsStored() {
        fixture.setSetting("Window/width", 800)
        fixture.setSetting("Window/height", 700)
        openWindow()
        compare(win.textSize, "normal")
        const base = win.baseFont.pointSize
        compare(win.font.pointSize, base)
        const dialog = openWithShortcut()
        const textSize = findChild(dialog.contentItem, "textSizeChoice")
        compare(textSize.currentValue, "normal")
        compare(textSize.model.map(entry => entry.value), ["verySmall", "small", "normal", "big", "veryBig"])
        textSize.forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_End)
        compare(textSize.currentValue, "veryBig")
        compare(win.textSize, "veryBig")
        compare(fixture.settingsValues()["Display/textSize"], "veryBig")
        fuzzyCompare(win.font.pointSize, base * 1.3, 0.01)
        keyClick(Qt.Key_Up)
        compare(win.textSize, "big")
        compare(fixture.settingsValues()["Display/textSize"], "big")
        keyClick(Qt.Key_Home)
        compare(win.textSize, "verySmall")
        compare(fixture.settingsValues()["Display/textSize"], "verySmall")
        fuzzyCompare(win.font.pointSize, base * .8, 0.01)
        dialog.reset()
        compare(fixture.settingsValues()["Display/textSize"], "normal")
        compare(win.textSize, "normal")
        compare(textSize.currentValue, "normal", "Restore defaults updates a control the user changed")
        compare(textSize.currentText, "Normal")
        compare(win.font.pointSize, base)
        keyClick(Qt.Key_End)
        compare(win.textSize, "veryBig")
        dialog.close()
        tryCompare(dialog, "visible", false)

        win.destroy()
        win = null
        openWindow()
        compare(win.textSize, "veryBig", "The choice persists across restarts")
        fuzzyCompare(win.font.pointSize, base * 1.3, 0.01)
        openWithShortcut()
        compare(findChild(configureDialog().contentItem, "textSizeChoice").currentValue, "veryBig")

        win.destroy()
        win = null
        fixture.setSetting("Display/textSize", "huge")
        openWindow()
        compare(win.textSize, "normal", "A stored value that names no step gives Normal")
        compare(win.font.pointSize, base)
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

    // Scrolls the Configure Faristol page so that item shows at the top of its viewport, or as
    // near the top as the page allows.
    function scrollIntoView(item) {
        const viewport = scrollingAncestor(item)
        verify(viewport, item.objectName + " is in a scrolling page")
        const top = item.mapToItem(viewport.contentItem, 0, 0).y
        viewport.contentY = Math.max(0, Math.min(top, viewport.contentHeight - viewport.height))
        verify(waitForPolish(win))
    }

    // The dialog fits the narrow 720 px window with a 16 pt font, also at the Very big text size.
    // A page taller than the window scrolls, and every control shows whole once scrolled to
    // (issue #71).
    function test_dialogFitsTheNarrowWindow_data() {
        return [{tag: "normal", textSize: "normal"}, {tag: "very big", textSize: "veryBig"}]
    }

    function test_dialogFitsTheNarrowWindow(data) {
        fixture.setSetting("Window/width", 720)
        fixture.setSetting("Window/height", 600)
        fixture.setSetting("Display/textSize", data.textSize)
        // The base font, not the window font, so the text size applies to it.
        win = faristol.createObject(test, {baseFont: Qt.font({pointSize: 16})})
        verify(win)
        verify(waitForPolish(win))
        compare(win.textSize, data.textSize)
        compare(win.font.pointSize, 16 * win.textScale)
        const dialog = openWithShortcut()
        verify(dialog.width <= win.width, dialog.width + " fits " + win.width)
        verify(dialog.height <= win.height, dialog.height + " fits " + win.height)
        for (const name of ["syncFolderPreference", "chooseSyncFolderPreference", "serverSignInPreference", "portPreference",
                "cardSizePreference", "textSizeChoice", "notebookOrderPreference", "noteOrderPreference",
                "restoreDefaultsScope", "aboutButton"]) {
            const control = findChild(dialog.contentItem, name)
            scrollIntoView(control)
            const corner = control.mapToItem(dialog.contentItem, 0, 0)
            verify(corner.y >= -0.5, name + " starts inside the dialog")
            verify(corner.y + control.height <= dialog.contentItem.height + 0.5, name + " is inside the dialog")
            verify(corner.x + control.width <= dialog.contentItem.width + 0.5, name + " fits the dialog width")
        }
        // The card size sample shows scaled, so its drawn corners must fit at every size (JOPL-0173).
        const cardSize = findChild(dialog.contentItem, "cardSizePreference")
        const sample = findChild(dialog.contentItem, "cardSizeSample")
        scrollIntoView(sample.parent)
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

    // Choosing a bigger text size makes the rows taller, and the focused choice stays in view
    // (issue #71).
    function test_textSizeChoiceStaysInViewWhenRowsGrow() {
        fixture.setSetting("Window/width", 720)
        fixture.setSetting("Window/height", 510)
        win = faristol.createObject(test, {baseFont: Qt.font({pointSize: 16})})
        verify(win)
        verify(waitForPolish(win))
        const dialog = openWithShortcut()
        const textSize = findChild(dialog.contentItem, "textSizeChoice")
        const viewport = scrollingAncestor(textSize)
        textSize.forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_End)
        compare(win.textSize, "veryBig")
        verify(textSize.activeFocus)
        const inView = () => {
            const top = textSize.mapToItem(viewport, 0, 0).y
            return top >= -0.5 && top + textSize.height <= viewport.height + 0.5
        }
        tryVerify(inView, 2000, "The focused choice is inside the viewport: "
                  + textSize.mapToItem(viewport, 0, 0).y + " of " + viewport.height)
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
        verify(!findChild(dialog.contentItem, "serverSignInPreference").enabled)
        let shown = 0
        const count = item => {
            if (item.visible && item.text === reason)
                ++shown
            for (const child of item.children)
                count(child)
        }
        count(dialog.contentItem)
        compare(shown, 3, "the sync folder, the Joplin Server account and the port state the reason")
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
