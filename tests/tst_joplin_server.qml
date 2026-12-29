import QtQuick
import QtQuick.Controls as Controls
import QtTest
import com.canpicasoft.faristol.library
import "../src" as Faristol

// The Joplin Server library source in the window, against the loopback fake (joplinserverfixture.h).
// connectedtest.cpp gives Library a credential store with no keyring, so it keeps the session and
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
    Window { id: otherWindow; width: 100; height: 100; transientParent: null }

    SignalSpy { id: connectionFailed; target: test.lib; signalName: "serverConnectionFailed" }
    SignalSpy { id: syncFinished; target: test.lib; signalName: "syncFinished" }

    function init() {
        fixture.clearSettings()
        joplinServer.online = true
        connectionFailed.clear()
        syncFinished.clear()
    }

    function cleanup() {
        if (win) {
            for (const name of ["serverSignInDialog", "configureDialog", "aboutDialog"]) {
                const dialog = windowObject(name)
                if (dialog?.visible)
                    dialog.close()
            }
            win.destroy()
        }
        win = null
        otherWindow.close()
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

    function childControl(parent, name) {
        const item = findChild(parent, name)
        verify(item, "Missing control: " + name)
        return item
    }

    function control(name) {
        return childControl(win.contentItem, name)
    }

    function dialogControl(name) {
        return childControl(windowObject("serverSignInDialog").contentItem, name)
    }

    function openWindow(properties = {}) {
        win = faristol.createObject(test, properties)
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
        // The rows show before the first listing ends.
        tryCompare(lib, "canSync", true, 10000)
    }

    function signIn(dialog = openSignInFromFirstRun()) {
        fillAndSubmit(serverUrl, joplinServer.email, joplinServer.password)
        compare(dialogControl("serverPasswordField").text, "", "The password field is cleared once Library takes it")
        waitForServerLibrary()
        tryCompare(dialog, "visible", false)
    }

    function expectPasswordRequest() {
        connectionFailed.wait(10000)
        compare(connectionFailed.signalArguments[0][0], LibrarySource.AuthenticationRequired)
        compare(connectionFailed.signalArguments[0][2], true, "The server asks for the password")
    }

    function expectRefusedSignIn(dialog) {
        expectPasswordRequest()
        const error = dialogControl("serverSignInError")
        tryVerify(() => error.visible && error.text.length > 0)
        verify(dialog.visible)
        compare(win.pending, false)
        compare(connectionValues(), {}, "A refused sign-in stores nothing")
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

    function openNote(id) {
        win.openNoteInNotebook(win.notes.rows().find(row => row.id === id))
        tryVerify(() => win.current?.id === id && !win.pending, 10000, win.problem)
    }

    // Opens the draft of the open note with `text` in its body. Returns the body field.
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

    function connectionValues() {
        const values = fixture.settingsValues()
        const connection = {}
        for (const key of Object.keys(values)) {
            if (key.startsWith("Connection/"))
                connection[key] = String(values[key])
        }
        return connection
    }

    // The password and the session stay in the credential store.
    function verifyNoSecretsInSettings() {
        const values = fixture.settingsValues()
        compare(Object.keys(values).filter(key => /token|secret|password|session/i.test(key)), [])
        for (const key of Object.keys(values))
            verify(!String(values[key]).includes(joplinServer.password), key + " holds no password")
    }

    function test_signInFromFirstRunShowsTheLibrary() {
        openWindow()
        const dialog = openSignInFromFirstRun()
        compare(dialogControl("serverPasswordField").echoMode, TextInput.Password)
        for (const name of ["serverUrlField", "serverEmailField", "serverPasswordField", "serverSignInButton", "serverSignInCancel"])
            verify(dialogControl(name).Accessible.name, name + " has an accessible name")
        verify(dialogControl("serverUrlField").activeFocus, "The empty address field has the focus")
        compare(dialog.title, "Sign in to Joplin Server")
        signIn(dialog)
        verify(!win.firstRun)
        compare(win.sourceName, "Joplin Server")
        compare(connectionValues(), {
            "Connection/serverEmail": joplinServer.email,
            "Connection/serverUrl": serverUrl,
            "Connection/source": "server"
        })
        verifyNoSecretsInSettings()
    }

    function test_plainHttpToAnotherComputerIsRefused() {
        openWindow()
        const requests = joplinServer.requestCount
        const dialog = openSignInFromFirstRun()
        fillAndSubmit("http://example.com", joplinServer.email, joplinServer.password)
        const error = dialogControl("serverSignInError")
        tryVerify(() => error.visible)
        verify(error.text.length > 0)
        compare(win.librarySource, LibrarySource.None)
        compare(win.pending, false)
        compare(joplinServer.requestCount, requests, "Faristol sends no request to a refused address")
        compare(connectionValues(), {})
        signIn(dialog)
    }

    function test_wrongPasswordShowsReasonAndRetries() {
        openWindow()
        const dialog = openSignInFromFirstRun()
        fillAndSubmit(serverUrl, joplinServer.email, "not-the-password")
        expectRefusedSignIn(dialog)
        compare(win.librarySource, LibrarySource.None)
        signIn(dialog)
    }

    // A draft stays open while the account signs in again, and the next save reaches the server.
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
        expectPasswordRequest()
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

        saveDraftWithShortcut()
        tryVerify(() => !win.editing && !win.pending, 10000, win.problem)
        compare(win.problem, "")
        compare(win.confirmation, "Saved")
        verify(joplinServer.content(name).includes(draft))
        verifyNoSecretsInSettings()
    }

    // A start with the server gone opens the cached library, and a sync goes online with the
    // stored session.
    function test_unreachableServerAtStartOpensTheCacheOffline() {
        openWindow()
        signIn()
        const signIns = joplinServer.signInCount
        win.destroy()
        win = null
        lib.close()
        joplinServer.online = false
        connectionFailed.clear()
        openWindow()
        waitForServerLibrary()
        tryVerify(() => lib.serverOffline, 15000)
        verify(!windowObject("serverSignInDialog").visible)
        compare(connectionFailed.count, 0)
        joplinServer.online = true
        lib.sync()
        tryVerify(() => !lib.serverOffline, 10000)
        verify(!windowObject("serverSignInDialog").visible)
        compare(connectionFailed.count, 0)
        compare(joplinServer.signInCount, signIns, "The stored session works again without a new sign-in")
        compare(win.notes.count, joplinServer.noteIds.length)
    }

    function test_signOutFromConfigureClearsCredentialsAndLibrary() {
        openWindow()
        signIn()
        keyClick(Qt.Key_Comma, Qt.ControlModifier | Qt.ShiftModifier)
        const configure = windowObject("configureDialog")
        tryCompare(configure, "opened", true)
        const account = childControl(configure.contentItem, "serverAccountPreference")
        verify(account.description.includes(joplinServer.email), account.description)
        const signInAction = childControl(configure.contentItem, "serverSignInPreference")
        verify(!signInAction.visible)
        const signOut = childControl(configure.contentItem, "serverSignOutPreference")
        verify(signOut.visible && signOut.enabled)
        compare(signOut.Accessible.name, "Sign out of Joplin Server")
        mouseClick(signOut)
        compare(win.librarySource, LibrarySource.None)
        tryCompare(lib, "sourceKind", LibrarySource.None)
        compare(win.books.count, 0)
        verify(signInAction.visible)
        for (const key of ["Connection/source", "Connection/serverUrl", "Connection/serverEmail"])
            compare(connectionValues()[key] ?? "", "")
        configure.close()
        verify(win.firstRun)
        // The stored session is gone: opening the account again needs the password.
        connectionFailed.clear()
        compare(lib.connectServer(serverUrl, joplinServer.email), "")
        expectPasswordRequest()
    }

    // Runs `start` and waits for the end of the sync that it starts or joins. Returns the reason.
    function syncWith(start) {
        // The window also syncs when it becomes active, and that sync is not the one to wait for.
        tryCompare(lib, "syncing", false, 10000)
        syncFinished.clear()
        start()
        tryCompare(syncFinished, "count", 1, 10000)
        return syncFinished.signalArguments[0][0]
    }

    function clickAppMenuItem(name) {
        const button = visibleControl("appMenuButton")
        const menu = findChild(button, "appMenu")
        mouseClick(button)
        tryCompare(menu, "opened", true)
        let entry = null
        for (let i = 0; i < menu.count; ++i) {
            if (menu.itemAt(i).objectName === name)
                entry = menu.itemAt(i)
        }
        verify(entry?.visible && entry.enabled, name)
        mouseClick(entry)
        tryCompare(menu, "visible", false)
    }

    function test_everySyncControlLoadsRemoteChanges() {
        openWindow()
        verify(!control("syncAction").visible, "The first-run page has no Sync")
        signIn()
        const id = joplinServer.noteIds[0]
        const button = visibleControl("syncAction")
        compare(button.text, "Sync")
        compare(button.Accessible.name, "Sync")
        compare(button.Controls.ToolTip.text, "Sync (" + fixture.nativeShortcut("Ctrl+R") + ")")
        const starts = {
            "button": () => mouseClick(button),
            "Ctrl+R": () => keyClick(Qt.Key_R, Qt.ControlModifier),
            "F5": () => keyClick(Qt.Key_F5),
            "menu": () => clickAppMenuItem("appMenuSync"),
            "Ctrl+R in a search": () => {
                win.startSearch()
                verify(win.searchActive)
                keyClick(Qt.Key_R, Qt.ControlModifier)
            }
        }
        for (const name of Object.keys(starts)) {
            verify(joplinServer.editNoteRemotely(id, "Changed by " + name, "Remote body"))
            compare(syncWith(starts[name]), "", name)
            compare(win.notes.rows().find(row => row.id === id).title, "Changed by " + name)
        }
        win.closeSearch()

        // A dialog keeps both keys.
        win.openAbout(button)
        tryCompare(windowObject("aboutDialog"), "opened", true)
        compare(windowObject("syncShortcut").enabled, false)
        windowObject("aboutDialog").close()
        tryCompare(windowObject("syncShortcut"), "enabled", true)

        openNote(id)
        verify(button.visible, "The button stays in a notebook")
        editBody("My draft")
        verify(!button.visible, "A draft hides the button")
        compare(windowObject("syncShortcut").enabled, false)
        win.discardDraft()
        win.openScratchpad()
        tryVerify(() => win.inScratchpad)
        verify(!button.visible, "The Scratchpad has no Sync")
        compare(windowObject("syncShortcut").enabled, false)
    }

    // Any sync shows in the button, without a change of its width. The toolbar stays in one row.
    function test_syncButtonShowsTheBusyState() {
        fixture.setSetting("Window/width", 720)
        fixture.setSetting("Window/height", 600)
        openWindow({font: Qt.font({pointSize: 16})})
        // The first-run page can scroll its action out of a small window.
        const dialog = windowObject("serverSignInDialog")
        dialog.open()
        tryCompare(dialog, "opened", true)
        signIn(dialog)
        openNote(joplinServer.noteIds[0])
        const button = visibleControl("syncAction")
        tryCompare(lib, "syncing", false, 10000)
        verify(waitForPolish(win))
        verify(!control("libraryAction").parent.parent.stacked)
        const look = () => [button.width, button.icon.name, button.Accessible.description].join()
        const idle = look()
        syncWith(() => {
            lib.sync()
            compare(button.Accessible.description, "Syncing…")
            verify(button.enabled && look() !== idle)
            compare(button.width, Number(idle.split(",")[0]))
        })
        compare(look(), idle)
    }

    function test_syncFailureShowsOnlyForTheUser() {
        openWindow()
        signIn()
        const banner = control("problemBanner")
        joplinServer.online = false
        const reason = syncWith(() => lib.sync())
        verify(reason)
        verify(!banner.visible, "An automatic sync stays quiet: " + banner.text)
        compare(syncWith(() => {
            lib.sync()
            keyClick(Qt.Key_F5)
        }), reason)
        verify(banner.visible)
        compare(banner.text, reason)
        compare(win.notes.count, joplinServer.noteIds.length)

        // A sync that succeeds clears its own failure only.
        joplinServer.online = true
        compare(syncWith(() => lib.sync()), "")
        verify(!banner.visible)
        win.problem = "Another problem"
        compare(syncWith(() => lib.sync()), "")
        compare(banner.text, "Another problem")

        // A connection problem that is not about the password comes with the same reason.
        lib.serverConnectionFailed(LibrarySource.BackendUnavailable, "Bad certificate", false)
        lib.syncFinished("Bad certificate")
        compare(banner.text, "Bad certificate")
        lib.syncFinished("")
        verify(!banner.visible, banner.text)

        // The library closes during a sync, so nothing answers. A later automatic sync stays quiet.
        win.startSync()
        lib.close()
        compare(lib.connectServer(serverUrl, joplinServer.email), "")
        tryCompare(lib, "canSync", true, 10000)
        joplinServer.online = false
        verify(syncWith(() => lib.sync()))
        verify(!banner.visible, banner.text)
    }

    // The sign-in dialog gives the reason first. After Cancel, the next sync gives it in the banner.
    function test_syncWithAnExpiredSessionShowsTheReasonOnce() {
        openWindow()
        signIn()
        const banner = control("problemBanner")
        const dialog = windowObject("serverSignInDialog")
        joplinServer.expireSession()
        const reason = syncWith(() => mouseClick(visibleControl("syncAction")))
        verify(reason)
        tryCompare(dialog, "opened", true)
        compare(dialogControl("serverSignInError").text, reason)
        verify(!banner.visible, banner.text)
        dialog.close()
        tryCompare(dialog, "visible", false)

        compare(syncWith(() => keyClick(Qt.Key_R, Qt.ControlModifier)), reason)
        verify(banner.visible && banner.text === reason && !dialog.visible, "Only the banner has the reason")
    }

    // The library reads other clients' changes when the window becomes active again.
    function test_activatingTheWindowSyncsTheLibrary() {
        openWindow()
        signIn()
        const id = joplinServer.noteIds[0]
        otherWindow.show()
        otherWindow.requestActivate()
        tryCompare(win, "active", false)
        verify(joplinServer.editNoteRemotely(id, "Changed elsewhere", "Remote body"))
        win.requestActivate()
        tryCompare(win, "active", true)
        tryVerify(() => win.notes.rows().find(row => row.id === id).title === "Changed elsewhere", 5000)
    }

    // Runs `check`, then gives the server the items back that other tests use.
    function withServerItems(check) {
        const names = [joplinServer.notebookId].concat(joplinServer.noteIds).map(id => id + ".md")
        const before = names.map(name => joplinServer.content(name))
        try {
            check()
        } finally {
            names.forEach((name, index) => {
                if (joplinServer.content(name) !== before[index])
                    joplinServer.editRemotely(name, before[index])
            })
        }
    }

    function test_automaticSyncUpdatesTheOpenNote() {
        failOnWarning(/TypeError|ReferenceError/)
        openWindow()
        signIn()
        withServerItems(() => {
            const id = joplinServer.noteIds[0]
            const banner = control("problemBanner")
            openNote(id)
            tryVerify(() => control("sidebarList").activeFocus)
            visibleControl("syncAction").forceActiveFocus(Qt.TabFocusReason)
            verify(joplinServer.editNoteRemotely(id, "Changed elsewhere", "Remote body"))
            compare(syncWith(() => windowObject("serverSyncTimer").triggered()), "")
            tryVerify(() => win.current?.body === "Remote body", 10000)
            compare(win.current.title, "Changed elsewhere")
            compare(win.problem, "")
            verify(visibleControl("syncAction").activeFocus, "" + win.activeFocusItem)

            const body = editBody("My draft")
            const version = win.current
            verify(joplinServer.editNoteRemotely(id, "Changed elsewhere", "Second remote body"))
            const remote = joplinServer.content(id + ".md")
            compare(syncWith(() => lib.sync()), "")
            tryVerify(() => win.saveConflicted, 10000)
            compare(win.current, version)
            saveDraftWithShortcut()
            tryVerify(() => !win.pending && /changed on the Joplin Server/.test(win.problem), 10000, win.problem)
            compare(joplinServer.content(id + ".md"), remote, "Save writes nothing")

            // The server reports the note and its notebook on different pages.
            for (const gone of [...joplinServer.noteIds, joplinServer.notebookId])
                joplinServer.deleteRemotely(gone + ".md")
            compare(syncWith(() => lib.sync()), "")
            tryVerify(() => win.draftNoteRemoved, 10000)
            compare(body.text, "My draft")
            win.discardDraft()
            tryVerify(() => win.onShelf && !win.current, 10000)
            compare(banner.text, "“Changed elsewhere” and its notebook were removed outside Faristol, so the note closed.")
        })
    }

    // Another client changes the note while it is in the draft: Save offers Reload and keeps the
    // draft, and the server keeps the other client's version.
    // The Joplin Server decides whether a share member may write, so a shared note shows no shared
    // notice, opens a draft, and its save keeps the share.
    function test_sharedNoteIsEditable() {
        const id = joplinServer.noteIds[0]
        const names = [joplinServer.notebookId + ".md", id + ".md"]
        const before = names.map(name => joplinServer.content(name))
        try {
            for (const name of names)
                joplinServer.editRemotely(name, joplinServer.content(name).replace("\nshare_id: \n", "\nshare_id: share-a\n"))
            openWindow()
            signIn()
            openNote(id)
            compare(win.current.share_id, "share-a")
            compare(win.current.read_only_reason ?? "", "")
            verify(win.canEdit)
            compare(win.readOnlyText, "")
            verify(!control("readOnlyNotice").visible)
            editBody("Edited in a share")
            saveDraftWithShortcut()
            tryVerify(() => !win.editing && !win.pending, 10000, win.problem)
            compare(win.problem, "")
            const saved = joplinServer.content(id + ".md")
            verify(saved.includes("Edited in a share"))
            verify(saved.includes("\nshare_id: share-a\n"), saved)
        } finally {
            names.forEach((name, index) => joplinServer.editRemotely(name, before[index]))
        }
    }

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
        const reload = visibleControl("problemBanner").actions[0]
        compare(reload.text, "Reload")
        verify(reload.visible && reload.enabled)
        reload.trigger()
        tryVerify(() => !win.pending && body.text === "Remote body", 10000, body.text)
        compare(control("draftTitle").text, "Changed elsewhere")
        compare(win.problem, "")
        verify(control("reloadedDraftNotice").visible)
        compare(win.reloadedDraft.body, "My draft", "The replaced draft stays available")
    }
}
