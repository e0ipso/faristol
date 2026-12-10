import QtQuick
import QtTest
import com.canpicasoft.faristol.markdown
import "../src" as Faristol
import "../src/NotebookArtwork.js" as NotebookArtwork

// Live colour scheme switching (JOPL-0125). The harness writes BreezeLight or BreezeDark into a
// disposable kdeglobals and sends KDE's palette notification, as System Settings does, while one
// Faristol window stays open. Covers, the sidebar and the search preview must follow without a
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
    Component { id: faristol; Faristol.Main {} }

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

    function findVisibleItems(item, matches, found = []) {
        if (!item.visible)
            return found
        if (matches(item))
            found.push(item)
        for (const child of item.children)
            findVisibleItems(child, matches, found)
        return found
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
            jacket = card ? findVisibleItem(card, item => item instanceof Faristol.Jacket) : null
            return !!jacket
        }, 5000, "shelf card")
        return jacket
    }

    function isDark(color) {
        return Qt.color(color).hslLightness < 0.5
    }

    function test_statusBarStaysOpaqueOverTheShelf() {
        fixture.setNotebookList(Array.from({length: 12}, (_, index) => ({
            id: (index + 3).toString(16).padStart(32, "0"),
            title: "Notebook " + index,
            parent_id: "",
            icon: "",
            deleted_time: 0
        })))
        win = faristol.createObject(test)
        verify(win)
        service.connectLibrary("fixture", fixture.port)
        const shelf = findChild(win.contentItem, "shelfList")
        verify(shelf)
        tryVerify(() => win.serviceLibrary && shelf.contentHeight > shelf.height)
        const bar = findChild(win.contentItem, "statusBar")
        verify(bar)
        tryVerify(() => bar.visible && bar.height > 0)
        const backgroundPixel = () => {
            const content = win.contentItem
            const image = grabImage(content)
            const point = bar.mapToItem(content, bar.width / 2, bar.height / 2)
            return image.pixel(Math.floor(point.x * image.width / content.width),
                               Math.floor(point.y * image.height / content.height))
        }
        tryVerify(() => !isDark(win.color) && Qt.colorEqual(backgroundPixel(), win.color),
                  5000, "the status bar covers the shelf in Breeze Light")
        setScheme("BreezeDark", Qt.ColorScheme.Dark)
        tryVerify(() => isDark(win.color) && Qt.colorEqual(backgroundPixel(), win.color),
                  5000, "the same status bar covers the shelf in Breeze Dark")
    }

    function test_artworkFollowsLiveSchemeSwitch() {
        const indexId = "33333333333333333333333333333333"
        fixture.setNotebookList([
            {id: folderId, title: title, parent_id: "", icon: "", deleted_time: 0},
            {id: indexId, title: "Okapi index", parent_id: "", icon: "", deleted_time: 0}
        ])
        win = faristol.createObject(test)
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
        tryVerify(() => win.book?.id === folderId && win.current?.id === noteId && !win.pending)
        const header = findChild(win.contentItem, "sidebarJacket")
        tryVerify(() => header.visible)
        const sidebar = findChild(win.contentItem, "notebookSidebar")
        tryVerify(() => artworkOf(header) === expected(true), 5000, "dark sidebar header: " + artworkOf(header))
        verify(isDark(sidebar.color), "dark sidebar background " + sidebar.color)
        setScheme("BreezeLight", Qt.ColorScheme.Light)
        tryVerify(() => artworkOf(header) === expected(false), 5000, "sidebar header after switching to light: " + artworkOf(header))
        tryVerify(() => !isDark(sidebar.color), 5000, "sidebar background after switching to light: " + sidebar.color)

        // Search preview: preview the note in light, then switch to dark while it is shown.
        win.startSearch()
        const field = findChild(win.contentItem, "searchField")
        tryCompare(field, "activeFocus", true)
        field.text = "okapi"
        tryCompare(win, "query", "okapi")
        tryVerify(() => win.selectedSearchResult?.id === noteId
                        && win.searchHits.some(hit => hit.id === indexId))
        keyClick(Qt.Key_Down)
        compare(win.selectedSearchResult?.id, indexId)
        keyClick(Qt.Key_Up)
        compare(win.selectedSearchResult?.id, noteId)
        tryVerify(() => win.searchPreviewNote?.id === noteId)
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

    // The note style (JOPL-0165) follows the scheme in the reader and the editor: link colour,
    // code fill and table borders change without reopening the note.
    function test_noteContentFollowsLiveSchemeSwitch() {
        const markdown = "A [link](https://example.test/).\n\n```sh\nls\n```\n\n| A | B |\n| - | - |\n| 1 | 2 |"
        fixture.reset({
            id: noteId, parent_id: folderId, title: "Known title", body: markdown,
            updated_time: 1711972800000, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        }, {}, [], false)
        win = faristol.createObject(test)
        verify(win)
        service.connectLibrary("fixture", fixture.port)
        tryCompare(win, "serviceLibrary", true)
        tryVerify(() => win.byId.has(folderId))
        win.openBook(win.byId.get(folderId))
        tryVerify(() => win.current?.id === noteId && !win.pending)

        const scroll = findChild(win.contentItem, "readerScroll")
        let bodies = []
        tryVerify(() => (bodies = findVisibleItems(scroll, item => item.objectName === "noteBody")).length === 2)
        const style = bodies[0].noteStyle
        const readerFrame = findVisibleItem(scroll, item => item.objectName === "codeBlock")
        // The presentation of `text` in the first of `documents` that shows it.
        const presentation = (documents, text) => documents.map(document => style.presentationOf(document, text))
            .find(found => Object.keys(found).length) ?? {}
        // The table's header fill and outline are drawn behind the text (NoteTableFrames.qml).
        const tableColors = scope => {
            const header = findVisibleItem(scope, item => item.objectName === "tableHeaderFill")
            const outline = findVisibleItem(scope, item => item.objectName === "tableOutline")
            return header && outline ? String(header.color) + " " + String(outline.border.color) : ""
        }
        const look = (documents, frame, scope) => ({
            link: presentation(documents, "link").foreground,
            table: tableColors(scope),
            fill: String(frame.color)
        })
        const readerDocuments = bodies.map(body => body.textDocument)
        const light = look(readerDocuments, readerFrame, scroll)
        verify(!isDark(light.fill), "light code fill " + light.fill)
        verify(light.link && light.table, "the reader shows the link and the table")
        setScheme("BreezeDark", Qt.ColorScheme.Dark)
        let dark = null
        tryVerify(() => {
            dark = look(readerDocuments, readerFrame, scroll)
            return isDark(dark.fill) && dark.link !== light.link && dark.table !== light.table
        }, 5000, "the reader restyles in dark")
        verify(Qt.colorEqual(dark.link, style.linkColor))

        win.edit(false)
        const editor = findChild(win.contentItem, "draftBody")
        tryVerify(() => win.editing && !!findVisibleItem(editor, item => item.objectName === "codeBlock"))
        const editorFrame = findVisibleItem(editor, item => item.objectName === "codeBlock")
        const editorDocuments = [editor.textArea.textDocument]
        compare(JSON.stringify(look(editorDocuments, editorFrame, editor)), JSON.stringify(dark), "the editor shows the reader's dark style")
        setScheme("BreezeLight", Qt.ColorScheme.Light)
        tryVerify(() => JSON.stringify(look(editorDocuments, editorFrame, editor)) === JSON.stringify(light), 5000,
                  "the editor restyles in light")
        compare(editor.text, markdown, "restyling changes no Markdown")
    }

    // #33: code token colours follow the scheme in the reader and the editor. The highlighter
    // sets no background, so the tokens sit on the code fill.
    function test_codeTokenColoursFollowLiveSchemeSwitch() {
        const css = "a { color: red; }"
        fixture.reset({
            id: noteId, parent_id: folderId, title: "Known title", body: "Intro\n\n```css\n" + css + "\n```",
            updated_time: 1711972800000, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        }, {}, [], false)
        win = faristol.createObject(test)
        verify(win)
        service.connectLibrary("fixture", fixture.port)
        tryCompare(win, "serviceLibrary", true)
        tryVerify(() => win.byId.has(folderId))
        win.openBook(win.byId.get(folderId))
        tryVerify(() => win.current?.id === noteId && !win.pending)

        // The token formats of the first block of `document` that has any. The note is short.
        const tokens = document => {
            for (let block = 0; block < 8; ++block) {
                const formats = CodeHighlighting.layoutFormats(document, block).filter(format => format.length > 0)
                if (formats.length)
                    return formats
            }
            return []
        }
        const colours = document => tokens(document).map(format => String(format.foreground)).join(" ")
        const coloured = (document, label) => {
            const found = tokens(document)
            verify(new Set(found.map(format => String(format.foreground))).size >= 2, label + " has distinct token colours")
            verify(found.every(format => format.hasBackground === false), label + " tokens have no background")
        }

        let reader = null
        tryVerify(() => !!(reader = findVisibleItem(win.contentItem, item =>
            item.textDocument !== undefined && item.text === css)) && colours(reader.textDocument) !== "", 5000, "reader CSS block")
        const readerDocument = reader.textDocument
        coloured(readerDocument, "light reader")
        const light = colours(readerDocument)
        setScheme("BreezeDark", Qt.ColorScheme.Dark)
        tryVerify(() => colours(readerDocument) !== "" && colours(readerDocument) !== light, 5000,
                  "reader token colours after switching to dark: " + colours(readerDocument))
        coloured(readerDocument, "dark reader")
        const dark = colours(readerDocument)
        setScheme("BreezeLight", Qt.ColorScheme.Light)
        tryVerify(() => colours(readerDocument) === light, 5000,
                  "reader token colours after switching back to light: " + colours(readerDocument))

        win.edit(false)
        const editor = findChild(win.contentItem, "draftBody")
        tryVerify(() => win.editing && editor.visible)
        const editorDocument = editor.textArea.textDocument
        tryVerify(() => colours(editorDocument) === light, 5000, "light editor token colours: " + colours(editorDocument))
        coloured(editorDocument, "light editor")
        setScheme("BreezeDark", Qt.ColorScheme.Dark)
        tryVerify(() => colours(editorDocument) === dark, 5000,
                  "editor token colours after switching to dark: " + colours(editorDocument))
        coloured(editorDocument, "dark editor")
        setScheme("BreezeLight", Qt.ColorScheme.Light)
        tryVerify(() => colours(editorDocument) === light, 5000,
                  "editor token colours after switching back to light: " + colours(editorDocument))
        compare(editor.text, "Intro\n\n```css\n" + css + "\n```", "the colours change no Markdown")
    }
}
