import QtQuick
import QtTest
import "../src" as Folio

// The Configure Folio page and its Restore defaults action (JOPL-0065).
TestCase {
    id: test
    name: "ConfigureFolio"
    when: windowShown

    // connectedtest.cpp exposes the harness objects as context properties.
    // qmllint disable unqualified
    readonly property var service: harnessService
    readonly property var fixture: harnessFixture
    // qmllint enable unqualified

    property var win

    Component { id: folio; Folio.Main {} }

    function init() {
        fixture.clearSettings()
    }

    function cleanup() {
        if (win)
            win.destroy()
        win = null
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

    function openWindow() {
        win = folio.createObject(test)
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
        compare(action.text, "Configure Folio…")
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
        openWindow()
        compare(win.librarySource, "folder")
        const dialog = openWithShortcut()
        compare(findChild(dialog.contentItem, "syncFolderPreference").text, folder)
        const port = findChild(dialog.contentItem, "portPreference")
        compare(port.value, 5555)

        dialog.reset()
        const stored = fixture.settingsValues()
        compare(Number(stored["Connection/port"]), 41184)
        compare(win.connectedPort, 41184)
        compare(port.value, 41184)
        compare(stored["Connection/syncFolder"], folder)
        compare(stored["SampleLibrary/last"], "sample-note")
        compare(Number(stored["Window/width"]), 760)
        compare(Number(stored["Window/height"]), 600)
        compare(Number(stored["NotebookCovers/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"]), 3)
        compare(win.librarySource, "folder")
        compare(fixture.syncFolderSnapshot(folder), before)
    }

    function test_closeReturnsFocus() {
        openWindow()
        const dialog = openWithShortcut()
        dialog.close()
        tryCompare(dialog, "visible", false)
        tryVerify(() => !!win.activeFocusItem && win.activeFocusItem !== findChild(dialog.contentItem, "portPreference"))
    }
}
