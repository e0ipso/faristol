import QtQuick
import QtTest
import "../src" as Folio
import "../src/NotebookArtwork.js" as NotebookArtwork

// Live colour scheme switching (JOPL-0125). The harness writes BreezeLight or BreezeDark into a
// disposable kdeglobals and sends KDE's palette notification, as System Settings does, while one
// Folio window stays open. Covers, the sidebar and the search preview must follow without a
// restart. Run through tests/color-scheme-session.sh; the library is a loopback fixture.
TestCase {
    id: test
    name: "ColorScheme"
    when: windowShown

    // connectedtest.cpp exposes the harness objects as context properties.
    // qmllint disable unqualified
    readonly property var service: harnessService
    readonly property var fixture: harnessFixture
    // qmllint enable unqualified

    property var win
    Component { id: folio; Folio.Main {} }

    readonly property string folderId: "22222222222222222222222222222222"
    readonly property string noteId: "11111111111111111111111111111111"
    readonly property string title: "Fixture notebook"

    function setScheme(name, scheme) {
        compare(fixture.applyColorScheme(name), "", name)
        tryVerify(() => Application.styleHints.colorScheme === scheme, 5000,
                  "The KDE platform theme did not report " + name + " after the palette notification")
    }

    function initTestCase() {
        setScheme("BreezeLight", Qt.ColorScheme.Light)
    }

    function init() {
        fixture.clearSettings()
        fixture.reset({
            id: noteId, parent_id: folderId, title: "Known title", body: "Scheme passage okapi",
            updated_time: 1711972800000, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        }, {}, [], false)
        fixture.setNotebookList([{id: folderId, title: title, parent_id: "", icon: "", deleted_time: 0}])
    }

    function cleanup() {
        if (win)
            win.destroy()
        win = null
        fixture.clearSettings()
        setScheme("BreezeLight", Qt.ColorScheme.Light)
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

    function artworkOf(jacket) {
        return [jacket.motif, String(jacket.paper), String(jacket.ink), String(jacket.spot)].join(" ")
    }

    function expected(dark) {
        const artwork = NotebookArtwork.forNotebook(win.byId.get(folderId), dark)
        return [artwork.motif, String(artwork.paper), String(artwork.ink), String(artwork.spot)].join(" ")
    }

    function cardJacket() {
        let jacket = null
        tryVerify(() => {
            const card = findVisibleItem(win.contentItem, item =>
                item.Accessible.name === title && item.focusPolicy === Qt.StrongFocus && item.modelData !== undefined)
            jacket = card ? findVisibleItem(card, item => item instanceof Folio.Jacket) : null
            return !!jacket
        }, 5000, "shelf card")
        return jacket
    }

    function isDark(color) {
        return Qt.color(color).hslLightness < 0.5
    }

    function test_artworkFollowsLiveSchemeSwitch() {
        win = folio.createObject(test)
        verify(win)
        const opened = win
        service.connectLibrary("fixture", fixture.port)
        tryCompare(win, "serviceLibrary", true)
        tryVerify(() => win.byId.has(folderId) && win.onShelf)
        verify(expected(false) !== expected(true), "the light and dark palettes differ")

        // Shelf card: light, then dark while the shelf is on screen.
        tryVerify(() => artworkOf(cardJacket()) === expected(false), 5000, "light shelf card: " + artworkOf(cardJacket()))
        setScheme("BreezeDark", Qt.ColorScheme.Dark)
        tryVerify(() => artworkOf(cardJacket()) === expected(true), 5000,
                  "shelf card after switching to dark: " + artworkOf(cardJacket()))

        // Sidebar: open the notebook in dark, then switch to light while it is shown.
        win.openBook(win.byId.get(folderId))
        tryVerify(() => win.book?.id === folderId && !win.pending)
        const header = findChild(win.contentItem, "sidebarJacket")
        tryVerify(() => header.visible)
        const sidebar = header.parent.parent
        tryVerify(() => artworkOf(header) === expected(true), 5000, "dark sidebar header: " + artworkOf(header))
        verify(isDark(sidebar.color), "dark sidebar background " + sidebar.color)
        setScheme("BreezeLight", Qt.ColorScheme.Light)
        tryVerify(() => artworkOf(header) === expected(false), 5000, "sidebar header after switching to light: " + artworkOf(header))
        tryVerify(() => !isDark(sidebar.color), 5000, "sidebar background after switching to light: " + sidebar.color)

        // Search preview: preview the note in light, then switch to dark while it is shown.
        win.startSearch()
        const field = findChild(win.contentItem, "searchField")
        field.text = "okapi"
        tryCompare(win, "query", "okapi")
        keyClick(Qt.Key_Down)
        tryVerify(() => win.previewBook?.id === folderId)
        const swatch = findChild(win.contentItem, "searchPreviewSwatch")
        tryVerify(() => swatch.visible)
        tryVerify(() => artworkOf(swatch) === expected(false), 5000, "light search swatch: " + artworkOf(swatch))
        setScheme("BreezeDark", Qt.ColorScheme.Dark)
        tryVerify(() => artworkOf(swatch) === expected(true), 5000, "search swatch after switching to dark: " + artworkOf(swatch))

        // The same window stayed open throughout; nothing restarted.
        verify(win === opened)
        verify(win.searchActive && win.previewBook?.id === folderId)
    }
}
