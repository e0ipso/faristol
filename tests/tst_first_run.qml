import QtQuick
import QtTest
import com.canpicasoft.faristol.library
import "../src" as Faristol
import "../src/Sample.js" as Sample

// The first-run state that asks for the sync folder (JOPL-0104). Every folder is a disposable
// folder that the harness creates in a temporary directory, never a Joplin profile.
TestCase {
    id: test
    name: "FirstRun"
    when: windowShown

    // connectedtest.cpp exposes the harness objects as context properties.
    // qmllint disable unqualified
    readonly property var service: harnessService
    readonly property var fixture: harnessFixture
    // qmllint enable unqualified

    property var win
    readonly property string missingFolder: "/nonexistent/faristol-first-run"
    readonly property string travel: "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"

    Component { id: faristol; Faristol.Main {} }

    function init() {
        fixture.clearSettings()
    }

    function cleanup() {
        if (win) {
            for (const name of ["syncFolderDialog", "newLibraryDialog"]) {
                const dialog = windowObject(name)
                if (dialog?.visible)
                    dialog.close()
            }
            win.destroy()
        }
        win = null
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

    function folderWithNotebook() {
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"}))
        fixture.writeSyncFile(path, travel + ".md", [
            "Travel", "", "id: " + travel, "parent_id: ", "created_time: 2026-11-01T09:00:00.000Z",
            "updated_time: 2026-11-01T09:00:00.000Z", "deleted_time: 0", "encryption_applied: 0", "type_: 2"
        ].join("\n"))
        return path
    }

    // A window whose stored folder no longer validates, so no library is open.
    function openFirstRunWindow() {
        fixture.setSetting("Connection/syncFolder", missingFolder)
        win = faristol.createObject(test)
        verify(win)
        win.requestActivate()
        tryCompare(win, "active", true)
        compare(win.librarySource, LibrarySource.None)
        verify(waitForPolish(win))
    }

    function storedFolder() {
        return String(fixture.settingsValues()["Connection/syncFolder"] ?? "")
    }

    function findVisibleText(item, text) {
        if (!item.visible)
            return null
        if (item.text === text)
            return item
        for (const child of item.children) {
            const match = findVisibleText(child, text)
            if (match)
                return match
        }
        return null
    }

    // JOPL-0105: with nothing stored, Faristol opens no library, so no sample notebooks show.
    function test_freshStartShowsFirstRunWithoutSampleLibrary() {
        compare(fixture.settingsKeys().length, 0)
        win = faristol.createObject(test)
        verify(win)
        verify(waitForPolish(win))
        compare(win.librarySource, LibrarySource.None)
        verify(win.firstRun)
        verify(control("firstRun").visible)
        compare(win.books.count, 0)
        compare(win.notes.count, 0)
        compare(win.sourceName, "")
        verify(!findVisibleText(win.contentItem, "Sample library"), "No sample library label shows")
    }

    // JOPL-0105: stored "SampleLibrary" keys from earlier versions never restore Resume, and
    // reading a note writes nothing to that category.
    function test_legacySampleSettingsAreIgnored() {
        const gate = Sample.notes().find(note => note.id === "gate")
        verify(gate)
        fixture.setSetting("SampleLibrary/last", gate.id)
        win = faristol.createObject(test, {fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        verify(win)
        compare(win.librarySource, LibrarySource.Fixture)
        compare(win.resumeNote, null)
        compare(win.sourceName, "")
        win.openNoteInNotebook(gate)
        tryVerify(() => !win.pending && win.current?.id === gate.id)
        win.home()
        compare(win.resumeNote?.id, gate.id, "Resume lasts for the session")
        const other = Sample.notes().find(note => note.id !== gate.id && note.parent_id === gate.parent_id)
        verify(other)
        win.openNoteInNotebook(other)
        tryVerify(() => !win.pending && win.current?.id === other.id)
        compare(fixture.settingsValues()["SampleLibrary/last"], gate.id, "Reading a note does not store it")
    }

    function test_noSourceShowsFirstRunInsteadOfShelf() {
        openFirstRunWindow()
        verify(win.firstRun)
        verify(control("firstRun").visible)
        verify(!control("shelf").visible, "The shelf is hidden")
        verify(!control("readerPage").visible, "The reader is hidden")
        compare(win.books.count, 0)
        compare(win.notes.count, 0)
        // The validation error shows in the first-run state, not in a second banner.
        const problem = control("firstRunProblem")
        verify(problem.visible)
        verify(problem.text.includes(missingFolder), problem.text)
        verify(!control("problemBanner").visible)
        compare(control("firstRunTitle").text, "Open your Joplin notes")
    }

    // With no library open, the toolbar offers no search, Ctrl+K does nothing, the page's own
    // action is the one way to the service, and the status bar shows no shortcut hint.
    function test_noSearchOrDuplicateActionsBeforeALibrary() {
        openFirstRunWindow()
        verify(!control("searchField").visible, "No search field on the first-run page")
        verify(!windowObject("searchShortcut").enabled, "Ctrl+K is off on the first-run page")
        keyClick(Qt.Key_K, Qt.ControlModifier)
        verify(!win.searchActive)
        verify(control("firstRunTitle").visible, "The first-run page stays")
        verify(!control("connectionAction").visible, "The toolbar does not repeat the connect action")
        verify(control("connectServiceAction").visible)
        compare(control("shortcutHint").text, "")
        verify(!control("libraryIcon").visible, "The status bar shows no library icon")
        verify(!control("libraryName").visible, "The status bar shows no library name")
        const help = control("firstRunHelp")
        verify(Qt.colorEqual(help.color, control("firstRunTitle").color), "The setup help uses the text color")
    }

    function test_firstRunUsesKdeIconsAndThemeRoles() {
        openFirstRunWindow()
        const choose = control("chooseSyncFolder")
        compare(choose.text, "Choose sync folder…")
        compare(choose.icon.name, "folder-open")
        const connect = control("connectServiceAction")
        compare(connect.text, "Connect to Joplin service")
        compare(connect.icon.name, "network-server")
        const server = control("connectServerAction")
        compare(server.text, "Sign in to Joplin Server…")
        compare(server.icon.name, "network-workgroup")
        compare(control("connectServerHelp").text, server.Accessible.description)
    }

    function test_helpTextNamesTheFileSystemSetting() {
        openFirstRunWindow()
        const help = control("firstRunHelp")
        verify(help.visible)
        // Joplin's own labels: the Options and Preferences menus, the Synchronisation section,
        // the File system target and its directory field.
        for (const label of ["Tools → Options", "Joplin → Preferences", "Synchronisation", "File system",
                             "Directory to synchronise with"])
            verify(help.text.includes(label), "The help names " + label)
        compare(control("chooseSyncFolder").Accessible.description, help.text)
        verify(!help.text.includes("Web Clipper"), "The Web Clipper text stays in the service dialog")
    }

    function test_keyboardReachesActionsAndHelp() {
        openFirstRunWindow()
        const choose = control("chooseSyncFolder")
        tryCompare(choose, "activeFocus", true, 5000, "The first action has focus when the state shows")
        keyClick(Qt.Key_Tab)
        tryCompare(control("startNewLibrary"), "activeFocus", true)
        keyClick(Qt.Key_Tab)
        tryCompare(control("connectServiceAction"), "activeFocus", true)
        keyClick(Qt.Key_Tab)
        tryCompare(control("connectServerAction"), "activeFocus", true)
        keyClick(Qt.Key_Tab)
        tryCompare(control("firstRunScratchpad"), "activeFocus", true)
        keyClick(Qt.Key_Tab)
        tryCompare(control("firstRunHelp"), "activeFocus", true)
        keyClick(Qt.Key_Backtab)
        keyClick(Qt.Key_Backtab)
        keyClick(Qt.Key_Backtab)
        keyClick(Qt.Key_Space)
        const connection = windowObject("connectionDialog")
        tryCompare(connection, "opened", true)
        verify(connection.contentItem.children[0].text.includes("Web Clipper"))
        keyClick(Qt.Key_Escape)
        tryCompare(connection, "visible", false)
        tryCompare(control("connectServiceAction"), "activeFocus", true)
        keyClick(Qt.Key_Backtab)
        tryCompare(control("startNewLibrary"), "activeFocus", true)
        keyClick(Qt.Key_Backtab)
        tryCompare(choose, "activeFocus", true)
        keyClick(Qt.Key_Space)
        tryCompare(windowObject("syncFolderDialog"), "visible", true)
    }

    function test_chosenFolderLoadsAndIsRemembered() {
        openFirstRunWindow()
        const path = folderWithNotebook()
        const before = fixture.syncFolderSnapshot(path)
        mouseClick(control("chooseSyncFolder"))
        const dialog = windowObject("syncFolderDialog")
        tryCompare(dialog, "visible", true)
        dialog.selectedFolder = "file://" + path
        dialog.accept()
        compare(win.librarySource, LibrarySource.Folder)
        verify(!win.firstRun)
        tryVerify(() => win.books.count === 1)
        compare(win.books.at(0).id, travel)
        verify(control("shelf").visible)
        verify(!control("firstRun").visible)
        compare(storedFolder(), path)
        compare(fixture.syncFolderSnapshot(path), before, "Choosing the folder changes nothing in it")
        win.destroy()
        win = null
        wait(0)
        // A restart opens the remembered folder.
        win = faristol.createObject(test)
        verify(win)
        compare(win.librarySource, LibrarySource.Folder)
        tryVerify(() => win.books.count === 1)
    }

    function test_invalidChosenFolderShowsItsError() {
        openFirstRunWindow()
        const emptyFolder = fixture.makeSyncFolder("{not json")
        verify(!win.chooseSyncFolder("file://" + emptyFolder))
        verify(win.firstRun)
        verify(control("firstRunProblem").visible)
        compare(control("firstRunProblem").text, win.problem)
        verify(!!win.problem)
        compare(storedFolder(), missingFolder, "A refused folder replaces nothing that is stored")
    }

    function test_folderOutsideThisComputerIsRefused() {
        openFirstRunWindow()
        verify(!win.chooseSyncFolder("https://example.invalid/joplin"))
        compare(win.problem, "Choose a folder on this computer.")
        verify(control("firstRunProblem").visible)
        compare(storedFolder(), missingFolder)
    }

    // Issue #54: a user with no Joplin library starts one in an empty folder.
    function test_startNewLibraryActionIsShown() {
        openFirstRunWindow()
        const start = control("startNewLibrary")
        verify(start.visible)
        verify(start.enabled)
        compare(start.text, "Start a new library…")
        compare(start.icon.name, "folder-new")
    }

    // Choose sync folder is the one primary action. The other ways to start each show a line that
    // says what they do, beside the button while it fits. When it does not, for example with a large
    // font or a longer translation, the line goes under its button inside the content column,
    // because the page never scrolls sideways.
    function test_actionsStackWhenTheyDoNotFit() {
        openFirstRunWindow()
        verify(control("chooseSyncFolder").highlighted, "Choose sync folder is the primary action")
        for (const name of ["startNewLibrary", "connectServiceAction", "connectServerAction", "firstRunScratchpad"])
            verify(!control(name).highlighted, name + " is a secondary action")
        compare(control("startNewLibraryHelp").text, control("startNewLibrary").Accessible.description,
                "The empty-folder rule shows as text")
        win.width = win.minimumWidth
        const names = ["startNewLibrary", "connectServiceAction", "connectServerAction", "firstRunScratchpad"]
        const actions = control(names[0]).parent
        // A longer label, as a translation could have.
        control("startNewLibrary").text = "Start a new library in an empty folder on this computer, with a much longer label…"
        tryCompare(actions, "columns", 1)
        verify(waitForPolish(win))
        const content = actions.parent
        for (const name of names.concat(["startNewLibraryHelp", "chooseSyncFolder"])) {
            const action = control(name)
            const left = action.mapToItem(content, 0, 0).x
            verify(left >= 0 && left + action.width <= content.width + 0.5,
                   name + " spans " + left + " to " + (left + action.width) + " in " + content.width)
        }
    }

    function test_newLibraryInEmptyFolderOpensAndIsRemembered() {
        openFirstRunWindow()
        const path = fixture.makeEmptyFolder()
        mouseClick(control("startNewLibrary"))
        const dialog = windowObject("newLibraryDialog")
        tryCompare(dialog, "visible", true)
        compare(dialog.title, "Choose an empty folder for the new library")
        verify(!windowObject("syncFolderDialog").visible)
        dialog.selectedFolder = "file://" + path
        dialog.accept()
        compare(win.problem, "")
        compare(win.librarySource, LibrarySource.Folder)
        verify(!win.firstRun)
        verify(!control("firstRun").visible)
        compare(storedFolder(), path)
        const info = JSON.parse(fixture.readSyncFile(path, "info.json"))
        compare(info.version, 3)
        compare(info.e2ee.value, false)
    }

    function test_newLibraryInFolderThatIsNotEmptyIsRefused() {
        openFirstRunWindow()
        const path = fixture.makeEmptyFolder()
        fixture.writeSyncFile(path, "notes.txt", "Keep me")
        const before = fixture.syncFolderSnapshot(path)
        mouseClick(control("startNewLibrary"))
        const dialog = windowObject("newLibraryDialog")
        tryCompare(dialog, "visible", true)
        dialog.selectedFolder = "file://" + path
        dialog.accept()
        compare(win.librarySource, LibrarySource.None)
        verify(win.firstRun)
        verify(!!win.problem)
        verify(control("firstRunProblem").visible)
        compare(control("firstRunProblem").text, win.problem)
        compare(storedFolder(), missingFolder, "A refused folder replaces nothing that is stored")
        compare(fixture.syncFolderSnapshot(path), before, "A refused folder is left as it was")
    }

    function test_newLibraryOutsideThisComputerIsRefused() {
        openFirstRunWindow()
        verify(!win.createSyncFolder("https://example.invalid/joplin"))
        compare(win.problem, "Choose a folder on this computer.")
        compare(win.librarySource, LibrarySource.None)
        compare(storedFolder(), missingFolder)
    }

    function test_localFolderPath_data() {
        return [
            {tag: "plain", url: "file:///home/reader/Joplin", path: "/home/reader/Joplin"},
            {tag: "escaped", url: "file:///home/reader/My%20Notes", path: "/home/reader/My Notes"},
            {tag: "drive", url: "file:///C:/Joplin", path: "C:/Joplin"},
            {tag: "remote host", url: "file://server/share", path: ""},
            {tag: "web", url: "https://example.invalid/joplin", path: ""},
            {tag: "malformed escape", url: "file:///home/%E0%A4%A", path: ""},
            {tag: "empty", url: "", path: ""}
        ]
    }

    function test_localFolderPath(data) {
        win = faristol.createObject(test)
        verify(win)
        compare(win.localFolderPath(data.url), data.path)
    }

    // Configure Faristol changes the folder later.
    function test_configureChoosesAnotherFolder() {
        win = faristol.createObject(test, {fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        verify(win)
        verify(waitForPolish(win))
        compare(win.librarySource, LibrarySource.Fixture)
        verify(!win.firstRun)
        const configure = windowObject("configureDialog")
        configure.open()
        tryCompare(configure, "opened", true)
        const choose = findChild(configure.contentItem, "chooseSyncFolderPreference")
        verify(choose)
        verify(choose.enabled)
        mouseClick(choose)
        tryCompare(configure, "visible", false)
        const dialog = windowObject("syncFolderDialog")
        tryCompare(dialog, "visible", true)
        const path = folderWithNotebook()
        dialog.selectedFolder = "file://" + path
        dialog.accept()
        compare(win.librarySource, LibrarySource.Folder)
        compare(storedFolder(), path)
    }
}
