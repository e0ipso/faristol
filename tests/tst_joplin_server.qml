import QtQuick
import QtQuick.Window
import QtTest
import com.canpicasoft.faristol.library
import "../src" as Faristol

// The Joplin Server library source in the window (plan 10): sign in from the first-run page and
// the Configure page, the plain http:// refusal, the stored account at start, session expiry and
// sign-out. The server is the loopback fake (joplinserverfixture.h). connectedtest.cpp gives
// Library a credential store with no keyring in a disposable folder, so it keeps the session and
// never the password.
TestCase {
    id: test
    name: "JoplinServer"
    when: windowShown

    // connectedtest.cpp exposes the harness objects as context properties.
    // qmllint disable unqualified
    readonly property var fixture: harnessFixture
    readonly property var joplinServer: harnessJoplinServer
    readonly property var lib: library
    // qmllint enable unqualified

    property var win
    readonly property string serverUrl: String(joplinServer.url)

    Component { id: faristol; Faristol.Main {} }
    // Another window takes the activation from Faristol's window.
    Component { id: otherWindow; Window { width: 200; height: 100; visible: true } }

    SignalSpy { id: connectionFailed; target: test.lib; signalName: "serverConnectionFailed" }

    // The item that a save writes, and what the fake server held for it when the window said
    // "Saved", so a test can prove that the confirmation follows the server's copy.
    property string savedItem: ""
    property var serverContentWhenSaved: null
    Connections {
        target: test.win ?? null
        ignoreUnknownSignals: true
        function onConfirmationChanged() {
            if (test.win.confirmation === "Saved" && test.savedItem)
                test.serverContentWhenSaved = test.joplinServer.content(test.savedItem)
        }
    }

    function init() {
        fixture.clearSettings()
        joplinServer.online = true
        connectionFailed.clear()
        savedItem = ""
        serverContentWhenSaved = null
    }

    function cleanup() {
        if (win) {
            for (const name of ["serverSignInDialog", "configureDialog"]) {
                const dialog = windowObject(name)
                if (dialog?.visible)
                    dialog.close()
            }
            win.destroy()
        }
        win = null
        // The next test starts with no stored sign-in and no open library.
        lib.signOutServer(serverUrl, joplinServer.email)
        lib.close()
        fixture.clearSettings()
    }

    // Shortcuts and dialogs are window content, outside the content item's children.
    function windowObject(name) {
        for (let i = 0; i < win.contentData.length; ++i) {
            if (win.contentData[i].objectName === name)
                return win.contentData[i]
        }
        return null
    }

    function control(name) {
        const item = findChild(win.contentItem, name)
        verify(item, "Missing control: " + name)
        return item
    }

    function dialogControl(name) {
        const item = findChild(windowObject("serverSignInDialog").contentItem, name)
        verify(item, "Missing control: " + name)
        return item
    }

    function openWindow() {
        win = faristol.createObject(test)
        verify(win)
        win.requestActivate()
        tryCompare(win, "active", true)
        verify(waitForPolish(win))
    }

    function openSignInFromFirstRun() {
        verify(win.firstRun)
        const action = control("connectServerAction")
        verify(action.visible)
        compare(action.Accessible.name, action.text)
        mouseClick(action)
        const dialog = windowObject("serverSignInDialog")
        tryCompare(dialog, "opened", true)
        return dialog
    }

    function fillAndSubmit(url, email, password) {
        dialogControl("serverUrlField").text = url
        dialogControl("serverEmailField").text = email
        dialogControl("serverPasswordField").text = password
        const button = dialogControl("serverSignInButton")
        verify(button.enabled)
        mouseClick(button)
    }

    function waitForServerLibrary() {
        tryVerify(() => win.librarySource === LibrarySource.Server && !win.pending, 10000)
        tryVerify(() => win.books.count === 1 && win.notes.count === joplinServer.noteIds.length, 10000)
        compare(win.books.at(0).id, joplinServer.notebookId)
    }

    function signIn() {
        const dialog = openSignInFromFirstRun()
        fillAndSubmit(serverUrl, joplinServer.email, joplinServer.password)
        compare(dialogControl("serverPasswordField").text, "", "The password field is cleared once Library takes it")
        waitForServerLibrary()
        tryCompare(dialog, "visible", false)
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

    function visibleControl(name) {
        let item
        tryVerify(() => !!(item = findVisibleItem(win.contentItem, child => child.objectName === name)), 5000, name)
        verify(waitForPolish(win), name)
        return item
    }

    function noteRow(id) {
        return win.notes.rows().find(row => row.id === id)
    }

    function openNote(id) {
        win.openNoteInNotebook(noteRow(id))
        tryVerify(() => win.current?.id === id && !win.pending, 10000, win.problem)
    }

    // Opens the draft of the open note and puts `text` in its body. Returns the body field.
    function editBody(text) {
        verify(win.canEdit)
        mouseClick(visibleControl("editNoteAction"))
        const body = control("draftBody")
        tryCompare(body, "activeFocus", true)
        body.text = text
        return body
    }

    function saveDraftWithShortcut() {
        verify(control("saveDraft").enabled, win.draftState)
        keyClick(Qt.Key_S, Qt.ControlModifier)
    }

    function restartWithServerOffline() {
        win.destroy()
        win = null
        lib.close()
        joplinServer.online = false
        connectionFailed.clear()
        openWindow()
        waitForServerLibrary()
        tryVerify(() => lib.serverOffline, 15000)
    }

    // The application menu (open) and one of its items; a menu item reads as visible only while
    // its menu is open.
    function openAppMenu() {
        const button = control("appMenuButton")
        verify(button.visible, "The application menu button shows")
        const menu = findChild(button, "appMenu")
        verify(menu, "Missing menu: appMenu")
        verify(waitForPolish(win))
        mouseClick(button)
        tryCompare(menu, "opened", true)
        return menu
    }

    function menuItem(menu, name) {
        const found = Array.from({length: menu.count}, (_, index) => menu.itemAt(index)).find(entry => entry?.objectName === name)
        verify(found, "Missing menu item: " + name)
        return found
    }

    function connectionValues() {
        const values = fixture.settingsValues()
        const connection = {}
        for (const key of Object.keys(values)) {
            if (key.startsWith("Connection/"))
                connection[key] = String(values[key])
        }
        return connection
    }

    // No setting names or holds a secret: the password and the session stay in the credential store.
    function verifyNoSecretsInSettings() {
        const values = fixture.settingsValues()
        compare(Object.keys(values).filter(key => /token|secret|password|session/i.test(key)), [])
        for (const key of Object.keys(values))
            verify(!String(values[key]).includes(joplinServer.password), key + " holds no password")
    }

    function test_signInFromFirstRunShowsTheLibrary() {
        openWindow()
        const dialog = openSignInFromFirstRun()
        const password = dialogControl("serverPasswordField")
        compare(password.echoMode, TextInput.Password)
        for (const name of ["serverUrlField", "serverEmailField", "serverPasswordField", "serverSignInButton", "serverSignInCancel"])
            verify(dialogControl(name).Accessible.name, name + " has an accessible name")
        verify(dialogControl("serverUrlField").activeFocus, "The empty address field has the focus")
        compare(dialog.title, "Sign in to Joplin Server")
        fillAndSubmit(serverUrl, joplinServer.email, joplinServer.password)
        compare(password.text, "", "The password field is cleared once Library takes it")
        waitForServerLibrary()
        tryCompare(dialog, "visible", false)
        verify(!win.firstRun)
        compare(win.sourceName, "Joplin Server")
        compare(connectionValues(), {
            "Connection/serverEmail": joplinServer.email,
            "Connection/serverUrl": serverUrl,
            "Connection/source": "server"
        })
        verifyNoSecretsInSettings()
        // The capability properties, not the source name, decide the writes: notes save, new
        // notebooks and the Trash run through the API writes of the server source.
        verify(lib.canSaveNotes)
        verify(lib.canCreateNotebooks)
        verify(lib.canTrash)
        verify(lib.canTrashNotebooks)
    }

    function test_signInFromConfigure() {
        openWindow()
        keyClick(Qt.Key_Comma, Qt.ControlModifier | Qt.ShiftModifier)
        const configure = windowObject("configureDialog")
        tryCompare(configure, "opened", true)
        verify(!findChild(configure.contentItem, "serverSignOutPreference").visible, "No account, so no sign-out")
        const signInAction = findChild(configure.contentItem, "serverSignInPreference")
        verify(signInAction.visible && signInAction.enabled)
        compare(signInAction.Accessible.name, "Sign in to Joplin Server")
        mouseClick(signInAction)
        tryCompare(configure, "visible", false)
        const dialog = windowObject("serverSignInDialog")
        tryCompare(dialog, "opened", true)
        fillAndSubmit(serverUrl, joplinServer.email, joplinServer.password)
        waitForServerLibrary()
        tryCompare(dialog, "visible", false)
    }

    function test_plainHttpToAnotherComputerIsRefused() {
        openWindow()
        const requests = joplinServer.requestCount
        openSignInFromFirstRun()
        fillAndSubmit("http://example.com", joplinServer.email, joplinServer.password)
        const error = dialogControl("serverSignInError")
        tryVerify(() => error.visible)
        verify(error.text.length > 0)
        compare(win.librarySource, LibrarySource.None)
        compare(win.pending, false)
        compare(joplinServer.requestCount, requests, "Faristol sends no request to a refused address")
        compare(connectionValues(), {})
        // The refused address can be corrected and retried from the same dialog.
        fillAndSubmit(serverUrl, joplinServer.email, joplinServer.password)
        waitForServerLibrary()
    }

    function test_wrongPasswordShowsReasonAndRetries() {
        openWindow()
        const dialog = openSignInFromFirstRun()
        fillAndSubmit(serverUrl, joplinServer.email, "not-the-password")
        connectionFailed.wait(10000)
        compare(connectionFailed.signalArguments[0][2], true, "The server asks for the password")
        const error = dialogControl("serverSignInError")
        tryVerify(() => error.visible && error.text.length > 0)
        verify(dialog.visible)
        compare(win.pending, false)
        compare(connectionValues(), {}, "A refused sign-in stores nothing")
        fillAndSubmit(serverUrl, joplinServer.email, joplinServer.password)
        waitForServerLibrary()
        tryCompare(dialog, "visible", false)
    }

    function test_storedAccountOpensAtStartWithoutPassword() {
        openWindow()
        signIn()
        const signIns = joplinServer.signInCount
        win.destroy()
        win = null
        lib.close()
        openWindow()
        waitForServerLibrary()
        verify(!windowObject("serverSignInDialog").visible)
        compare(joplinServer.signInCount, signIns, "The stored session opens the account")
    }

    // The fallback store keeps no password, so an expired session asks for it again.
    function test_sessionExpiryAsksForThePassword() {
        openWindow()
        signIn()
        const signIns = joplinServer.signInCount
        joplinServer.expireSession()
        connectionFailed.clear()
        lib.refreshServer()
        connectionFailed.wait(10000)
        compare(connectionFailed.signalArguments[0][0], LibrarySource.AuthenticationRequired)
        compare(connectionFailed.signalArguments[0][2], true)
        const dialog = windowObject("serverSignInDialog")
        tryCompare(dialog, "opened", true)
        compare(dialogControl("serverUrlField").text, serverUrl)
        compare(dialogControl("serverEmailField").text, joplinServer.email)
        tryCompare(dialogControl("serverPasswordField"), "activeFocus", true)
        verify(dialogControl("serverSignInError").visible)
        dialogControl("serverPasswordField").text = joplinServer.password
        mouseClick(dialogControl("serverSignInButton"))
        waitForServerLibrary()
        tryCompare(dialog, "visible", false)
        compare(joplinServer.signInCount, signIns + 1)
        verifyNoSecretsInSettings()
    }

    // The stored account opens from its offline cache while the server cannot be reached, and a
    // refresh goes online again with the stored session, without a new sign-in.
    function test_unreachableServerAtStartOpensTheCacheOffline() {
        openWindow()
        signIn()
        const signIns = joplinServer.signInCount
        restartWithServerOffline()
        const dialog = windowObject("serverSignInDialog")
        verify(!dialog.visible, "The cached library opens without the sign-in dialog")
        compare(connectionFailed.count, 0)
        joplinServer.online = true
        lib.refreshServer()
        tryVerify(() => !lib.serverOffline, 10000)
        verify(!dialog.visible)
        compare(connectionFailed.count, 0)
        compare(joplinServer.signInCount, signIns, "The stored session works again without a new sign-in")
        compare(win.notes.count, joplinServer.noteIds.length)
    }

    // A password that the server refuses shows none of the account's offline cache and stores
    // nothing, also for an account that never signed out on this computer.
    function test_refusedPasswordDoesNotOpenTheCache() {
        openWindow()
        signIn()
        win.destroy()
        win = null
        lib.close()
        fixture.clearSettings()
        openWindow()
        const dialog = openSignInFromFirstRun()
        connectionFailed.clear()
        fillAndSubmit(serverUrl, joplinServer.email, "not-the-password")
        connectionFailed.wait(10000)
        compare(connectionFailed.signalArguments[0][2], true, "The server asks for the password")
        const error = dialogControl("serverSignInError")
        tryVerify(() => error.visible && error.text.length > 0)
        verify(dialog.visible)
        compare(win.pending, false)
        compare(lib.sourceKind, LibrarySource.None)
        compare(win.librarySource, LibrarySource.None)
        compare(win.books.count, 0)
        compare(win.notes.count, 0)
        compare(connectionValues(), {}, "A refused sign-in stores nothing")
        fillAndSubmit(serverUrl, joplinServer.email, joplinServer.password)
        waitForServerLibrary()
        tryCompare(dialog, "visible", false)
        tryVerify(() => connectionValues()["Connection/source"] === "server")
        compare(connectionValues()["Connection/serverEmail"], joplinServer.email)
    }

    function test_signOutFromConfigureClearsCredentialsAndLibrary() {
        openWindow()
        signIn()
        keyClick(Qt.Key_Comma, Qt.ControlModifier | Qt.ShiftModifier)
        const configure = windowObject("configureDialog")
        tryCompare(configure, "opened", true)
        const account = findChild(configure.contentItem, "serverAccountPreference")
        verify(account.description.includes(joplinServer.email), account.description)
        verify(!findChild(configure.contentItem, "serverSignInPreference").visible)
        const signOut = findChild(configure.contentItem, "serverSignOutPreference")
        verify(signOut.visible && signOut.enabled)
        compare(signOut.Accessible.name, "Sign out of Joplin Server")
        mouseClick(signOut)
        compare(win.librarySource, LibrarySource.None)
        tryCompare(lib, "sourceKind", LibrarySource.None)
        compare(win.books.count, 0)
        verify(findChild(configure.contentItem, "serverSignInPreference").visible)
        for (const key of ["Connection/source", "Connection/serverUrl", "Connection/serverEmail"])
            compare(connectionValues()[key] ?? "", "")
        configure.close()
        verify(win.firstRun)
        // The stored session is gone: opening the account again needs the password.
        connectionFailed.clear()
        compare(lib.connectServer(serverUrl, joplinServer.email), "")
        connectionFailed.wait(10000)
        compare(connectionFailed.signalArguments[0][2], true)
    }

    // Another client edits a note; a delta refresh shows the new title in the rows and the new body
    // in the reader, without a new sign-in.
    function test_remoteEditAppearsAfterADeltaRefresh() {
        openWindow()
        signIn()
        const id = joplinServer.noteIds[2]
        const signIns = joplinServer.signInCount
        verify(joplinServer.editNoteRemotely(id, "Edited elsewhere", "Changed by another client"))
        compare(noteRow(id).title, "Server note 3", "Nothing changes before the refresh")
        lib.refreshServer()
        tryVerify(() => noteRow(id)?.title === "Edited elsewhere", 10000)
        openNote(id)
        compare(win.current.title, "Edited elsewhere")
        compare(win.current.body, "Changed by another client")
        compare(win.problem, "")
        compare(joplinServer.signInCount, signIns)
    }

    // With the server gone, a restart opens the cached library: search finds a body word, the note
    // reads, and a save fails with the draft kept.
    function test_offlineRestartSearchesReadsAndKeepsAFailedDraft() {
        const id = joplinServer.noteIds[1]
        verify(joplinServer.editNoteRemotely(id, "Lighthouse note", "Offline lighthouse keeper"))
        openWindow()
        signIn()
        restartWithServerOffline()
        verify(!windowObject("serverSignInDialog").visible)

        tryCompare(win, "searchState", "complete", 10000)
        const field = findChild(win.contentItem, "searchField")
        verify(field)
        field.text = "keeper"
        tryCompare(win, "query", "keeper")
        compare(win.searchResults.notes.map(result => result.id), [id])
        win.closeSearch()
        tryCompare(win, "searchActive", false)

        openNote(id)
        compare(win.current.title, "Lighthouse note")
        compare(win.current.body, "Offline lighthouse keeper")

        const draft = "Written while the server is gone"
        const body = editBody(draft)
        saveDraftWithShortcut()
        tryVerify(() => !win.pending && win.problem.length > 0, 15000, win.draftState)
        verify(/Cannot reach the Joplin Server/.test(win.problem), win.problem)
        verify(win.editing, "The draft stays open")
        compare(body.text, draft)
        verify(win.confirmation !== "Saved", win.confirmation)
        verify(!win.saveConflicted, "An unreachable server is no conflict")
        compare(connectionFailed.count, 0)
        joplinServer.online = true
        verify(!joplinServer.content(id + ".md").includes(draft), "Nothing reached the server")
    }

    // Another client changes the note while it is in the draft: Save offers Reload and keeps the
    // draft, and the server keeps the other client's version.
    function test_remoteEditThenSaveOffersReloadAndKeepsTheDraft() {
        openWindow()
        signIn()
        const id = joplinServer.noteIds[0]
        const name = id + ".md"
        openNote(id)
        const body = editBody("My draft")
        verify(joplinServer.editNoteRemotely(id, "Changed elsewhere", "Remote body"))
        const remote = joplinServer.content(name)
        saveDraftWithShortcut()
        tryVerify(() => !win.pending && win.saveConflicted, 10000, win.problem)
        verify(/changed on the Joplin Server.*Reload.*draft stays available/i.test(win.problem), win.problem)
        verify(win.editing)
        compare(body.text, "My draft")
        compare(joplinServer.content(name), remote, "A conflict writes nothing")
        const reload = findVisibleItem(win.contentItem, item => item.objectName === "problemBanner").actions[0]
        compare(reload.text, "Reload")
        verify(reload.visible && reload.enabled)
        reload.trigger()
        tryVerify(() => !win.pending && body.text === "Remote body", 10000, body.text)
        compare(control("draftTitle").text, "Changed elsewhere")
        compare(win.problem, "")
        verify(control("reloadedDraftNotice").visible)
        compare(win.reloadedDraft.body, "My draft", "The replaced draft stays available")
    }

    // "Saved" shows only once the server holds the new body. An upload that the server answers
    // but does not keep shows a failure and keeps the draft; the next save is confirmed.
    function test_saveShowsSuccessOnlyOnceTheServerHasTheBody() {
        openWindow()
        signIn()
        const id = joplinServer.noteIds[1]
        const name = id + ".md"
        openNote(id)
        savedItem = name
        const draft = "Saved through the server"
        const body = editBody(draft)
        joplinServer.ignoreNextUpload()
        saveDraftWithShortcut()
        tryVerify(() => !win.pending && win.problem.length > 0, 10000, win.draftState)
        verify(/could not confirm the save.*draft stays available/i.test(win.problem), win.problem)
        verify(win.editing)
        compare(body.text, draft)
        compare(serverContentWhenSaved, null, "No Saved confirmation")
        verify(!joplinServer.content(name).includes(draft))

        saveDraftWithShortcut()
        tryVerify(() => !win.editing && !win.pending, 10000, win.problem)
        compare(win.problem, "")
        compare(win.confirmation, "Saved")
        verify(serverContentWhenSaved !== null && serverContentWhenSaved.includes(draft), String(serverContentWhenSaved))
        compare(win.current.body, draft)
    }

    // Sign-out closes the library also when the credential store reports that the keyring can
    // still keep the sign-in. Configure shows that report under the account, and the window shows
    // it once Configure closes. The next sign-in removes it.
    function test_signOutShowsWhenTheKeyringMayKeepTheSignIn() {
        openWindow()
        signIn()
        keyClick(Qt.Key_Comma, Qt.ControlModifier | Qt.ShiftModifier)
        const configure = windowObject("configureDialog")
        tryCompare(configure, "opened", true)
        const report = findChild(configure.contentItem, "serverSignOutProblem")
        verify(report, "Missing control: serverSignOutProblem")
        verify(!report.visible)
        mouseClick(findChild(configure.contentItem, "serverSignOutPreference"))
        tryCompare(lib, "sourceKind", LibrarySource.None)
        // The harness store has no keyring, so the test gives the answer of a locked keyring.
        const reason = "Faristol cannot reach the system keyring to remove the saved Joplin Server password and session. Unlock the keyring, then sign in and sign out again."
        lib.serverSignOutFailed(reason)
        tryCompare(report, "visible", true)
        compare(report.text, reason)
        verify(findChild(configure.contentItem, "serverSignInPreference").visible)
        configure.close()
        tryCompare(configure, "visible", false)
        verify(win.firstRun)
        compare(win.problem, reason)
        const firstRunProblem = control("firstRunProblem")
        verify(firstRunProblem.visible)
        compare(firstRunProblem.text, reason)

        signIn()
        compare(win.problem, "")
        keyClick(Qt.Key_Comma, Qt.ControlModifier | Qt.ShiftModifier)
        tryCompare(configure, "opened", true)
        verify(!report.visible, "A new sign-in removes the report")
    }

    // Changes from other clients, such as Joplin mobile, show without a restart (plan 10): when
    // the window becomes active again, every minute while it stays active, and from Refresh in the
    // application menu or its shortcut. Each refresh uses the kept session.
    function test_serverLibraryRefreshesWhileTheWindowIsUsed() {
        openWindow()
        signIn()
        const ids = joplinServer.noteIds
        const signIns = joplinServer.signInCount
        const timer = windowObject("serverRefreshTimer")
        verify(timer, "Missing serverRefreshTimer")
        tryVerify(() => timer.running)
        compare(timer.interval, 60000)

        // A window with no parent: a window that shares the test window as its transient parent
        // would leave Faristol's window active.
        const other = createTemporaryObject(otherWindow, null)
        verify(other)
        other.requestActivate()
        tryCompare(other, "active", true)
        tryCompare(win, "active", false)
        verify(!timer.running, "No timed refresh while another window is active")
        verify(joplinServer.editNoteRemotely(ids[0], "Edited while away", "Changed on the phone"))
        win.requestActivate()
        tryCompare(win, "active", true)
        tryVerify(() => noteRow(ids[0])?.title === "Edited while away", 10000, noteRow(ids[0])?.title)
        verify(timer.running)

        verify(joplinServer.editNoteRemotely(ids[1], "Edited a minute ago", "Changed on the phone"))
        timer.triggered()
        tryVerify(() => noteRow(ids[1])?.title === "Edited a minute ago", 10000, noteRow(ids[1])?.title)

        verify(joplinServer.editNoteRemotely(ids[2], "Edited before Refresh", "Changed on the phone"))
        const menu = openAppMenu()
        const refresh = menuItem(menu, "refreshServerAction")
        verify(refresh.visible && refresh.enabled)
        const shortcut = windowObject("refreshServerShortcut")
        verify(shortcut, "Missing refreshServerShortcut")
        compare(refresh.text, "Refresh (" + shortcut.nativeText + ")")
        compare(refresh.icon.name, "view-refresh")
        verify(waitForPolish(win))
        mouseClick(refresh)
        tryCompare(menu, "visible", false)
        tryVerify(() => noteRow(ids[2])?.title === "Edited before Refresh", 10000, noteRow(ids[2])?.title)

        verify(joplinServer.editNoteRemotely(ids[0], "Edited before the shortcut", "Changed on the phone"))
        verify(shortcut.enabled)
        shortcut.activated()
        tryVerify(() => noteRow(ids[0])?.title === "Edited before the shortcut", 10000, noteRow(ids[0])?.title)
        compare(joplinServer.signInCount, signIns)
        compare(win.problem, "")

        // An open draft waits for no refresh: the timer sends nothing, and the draft keeps its text.
        openNote(ids[1])
        const body = editBody("Draft while the phone edits")
        verify(!win.canRefreshServer)
        verify(!shortcut.enabled)
        verify(joplinServer.editNoteRemotely(ids[1], "Edited during the draft", "Changed on the phone"))
        const requests = joplinServer.requestCount
        timer.triggered()
        wait(200)
        compare(joplinServer.requestCount, requests, "No refresh while a draft is open")
        compare(body.text, "Draft while the phone edits")
        compare(noteRow(ids[1]).title, "Edited a minute ago")
    }

    // An open draft stays while the account signs in again: a save after the session ended asks
    // for the password (the store keeps no password here), the account signs in without a reload
    // of the library, and the next save reaches the server.
    function test_expiredSessionWhileEditingKeepsTheDraft() {
        openWindow()
        signIn()
        const id = joplinServer.noteIds[0]
        const name = id + ".md"
        openNote(id)
        const notebook = win.book.id
        const draft = "Saved after signing in again"
        const body = editBody(draft)
        const signIns = joplinServer.signInCount
        joplinServer.expireSession()
        connectionFailed.clear()
        saveDraftWithShortcut()
        connectionFailed.wait(10000)
        compare(connectionFailed.signalArguments[0][0], LibrarySource.AuthenticationRequired)
        compare(connectionFailed.signalArguments[0][2], true)
        const dialog = windowObject("serverSignInDialog")
        tryCompare(dialog, "opened", true)
        tryVerify(() => !win.pending, 10000)
        verify(win.editing)
        compare(body.text, draft)
        verify(!joplinServer.content(name).includes(draft), "Nothing reached the server")
        tryCompare(dialogControl("serverPasswordField"), "activeFocus", true)
        dialogControl("serverPasswordField").text = joplinServer.password
        mouseClick(dialogControl("serverSignInButton"))
        tryCompare(dialog, "visible", false, 10000)
        compare(joplinServer.signInCount, signIns + 1)
        verify(win.editing, "The draft stays open")
        compare(body.text, draft)
        compare(win.current?.id, id)
        compare(win.book?.id, notebook)
        compare(win.problem, "")
        tryCompare(body, "activeFocus", true)

        savedItem = name
        saveDraftWithShortcut()
        tryVerify(() => !win.editing && !win.pending, 10000, win.problem)
        compare(win.problem, "")
        compare(win.confirmation, "Saved")
        verify(serverContentWhenSaved !== null && serverContentWhenSaved.includes(draft), String(serverContentWhenSaved))
        compare(win.current.body, draft)
        verifyNoSecretsInSettings()
    }
}
