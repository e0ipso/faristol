import QtQuick
import QtCore
import QtTest
import "../src" as Folio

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
    readonly property string missingFolder: "/nonexistent/folio-sync-folder"

    Component { id: folio; Folio.Main {} }

    function init() {
        fixture.clearSettings()
    }

    function cleanup() {
        if (win)
            win.destroy()
        win = null
    }

    function existingFolder() {
        return new URL(StandardPaths.writableLocation(StandardPaths.TempLocation)).pathname
    }

    function connectionKeys() {
        return fixture.settingsKeys().filter(key => key.startsWith("Connection/")).sort()
    }

    function test_storedFolderOpensAfterValidation() {
        const folder = existingFolder()
        fixture.setSetting("Connection/syncFolder", folder)
        win = folio.createObject(test)
        verify(win)
        compare(win.librarySource, "folder")
        compare(win.problem, "")
        compare(win.sourceName, "Sync folder")
        compare(win.books.length, 0)
        compare(win.notes.length, 0)
    }

    function test_missingStoredFolderShowsProblem() {
        fixture.setSetting("Connection/syncFolder", missingFolder)
        win = folio.createObject(test)
        verify(win)
        compare(win.librarySource, "none")
        verify(win.problem.includes(missingFolder), win.problem)
        verify(win.sourceName !== "Sample library")
        compare(win.books.length, 0)
        compare(win.notes.length, 0)
        // A drive that comes back later must still open, so the path stays stored.
        compare(storedFolder(), missingFolder)
    }

    function test_relativeStoredFolderShowsProblem() {
        fixture.setSetting("Connection/syncFolder", "relative/folder")
        win = folio.createObject(test)
        verify(win)
        compare(win.librarySource, "none")
        verify(!!win.problem)
        compare(win.books.length, 0)
    }

    // Settings in Main.qml writes every property, defaults included, when it is destroyed.
    function storedFolder() {
        return stored.value("syncFolder", "")
    }

    function test_chosenFolderIsStoredWithoutCredentials() {
        win = folio.createObject(test)
        verify(win)
        compare(win.librarySource, "fixture")
        const folder = existingFolder()
        verify(win.openSyncFolder(folder))
        compare(win.librarySource, "folder")
        tryVerify(() => storedFolder() === folder, 5000)
        win.destroy()
        win = null
        tryVerify(() => connectionKeys().length > 0)
        compare(connectionKeys(), ["Connection/syncFolder"])
        compare(fixture.settingsKeys().filter(key => /token|secret|password|host/i.test(key)), [])
    }

    function test_rejectedFolderIsNotStored() {
        win = folio.createObject(test)
        verify(win)
        verify(!win.openSyncFolder(missingFolder))
        compare(win.librarySource, "none")
        win.destroy()
        win = null
        tryVerify(() => connectionKeys().length > 0)
        compare(storedFolder(), "")
    }

    Settings { id: stored; category: "Connection" }
}
