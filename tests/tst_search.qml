import QtQuick
import QtTest
import org.kde.kirigami as K
import "../src" as Faristol
import "../src/Sample.js" as Sample

TestCase {
    id: test
    name: "Search"
    when: windowShown

    // connectedtest.cpp exposes the harness objects as context properties.
    // Holding them here lets the tests reach them through the TestCase.
    // qmllint disable unqualified
    readonly property var service: harnessService
    readonly property var fixture: harnessFixture
    readonly property var lib: library
    // qmllint enable unqualified

    property var win
    readonly property string firstNoteId: "11111111111111111111111111111111"
    readonly property string secondNoteId: "44444444444444444444444444444444"
    readonly property string folderId: "22222222222222222222222222222222"
    readonly property string latePassage: "Schedule the premiere before announcing the release."
    readonly property string publishingBody: "Check credits and review captions. ".repeat(20) + latePassage
    readonly property int titleMatchCount: 20

    Component { id: faristol; Faristol.Main {} }
    SignalSpy { id: previewReady; target: test.service; signalName: "notePreviewReady" }
    SignalSpy { id: createdSpy; target: test.lib; signalName: "resourceCreated" }
    Component { id: signalSpy; SignalSpy {} }

    // Each window starts from the default size: a size stored by an earlier test would change the layout.
    // Counts the notes sampleNote() made in this test.
    property int sampleNoteCount: 0

    function init() {
        fixture.clearSettings()
        fixture.clearSearchIndexes()
        sampleNoteCount = 0
    }

    function cleanup() {
        if (win) {
            win.destroy()
            win = null
        }
        fixture.releaseNoteDetails(false)
        fixture.lockSearchIndex(false)
    }

    // Each note is one second older than the one before, so the default newest-first note order
    // (JOPL-0135) keeps the order in which a test makes them.
    function sampleNote(id, title, body) {
        return {id: id, parent_id: "foss-procedures", title: title, body: body,
                updated_time: 1716897780000 - 1000 * ++sampleNoteCount, markup_language: 1}
    }

    // `properties` adds window properties, such as a font.
    function openSample(properties = {}) {
        const books = Sample.books.concat([{id: "foss-procedures", title: "Procedures", parent_id: "foss"}])
        const extraNotes = [sampleNote("publishing", "Publishing checklist", publishingBody)]
        for (let index = 0; index < titleMatchCount; ++index)
            extraNotes.push(sampleNote("run-sheet-" + index, "Premiere run sheet " + (index + 1), "Check the run sheet."))
        openWindow(Object.assign({fixtureBooks: books, fixtureNotes: extraNotes.concat(Sample.notes())}, properties))
    }

    function openWindow(properties) {
        win = faristol.createObject(test, properties)
        verify(win)
        win.requestActivate()
        tryCompare(win, "active", true)
        verify(waitForPolish(win))
        // The sample notes reach the search index on its worker thread (JOPL-0209).
        if (properties.fixtureNotes)
            tryCompare(win, "searchState", "complete")
    }

    function control(name) {
        const item = findChild(win.contentItem, name)
        verify(item, "Missing control: " + name)
        return item
    }

    function visibleItems(root, predicate) {
        if (!root.visible)
            return []
        const items = predicate(root) ? [root] : []
        for (const child of root.children)
            items.push(...visibleItems(child, predicate))
        return items
    }

    function resultRows() {
        return visibleItems(control("searchResultsScroll"), item => item.objectName === "searchResultRow")
    }

    // The row of a result. The list makes rows near its view only (JOPL-0210), so it shows the
    // result first.
    function resultRow(id) {
        control("searchResultsList").positionViewAtIndex(win.searchHits.findIndex(hit => hit.id === id), ListView.Contain)
        const row = () => resultRows().find(item => item.modelData.id === id)
        tryVerify(() => !!row(), 5000, "Result row " + id + " finished loading")
        verify(waitForPolish(win))
        return row()
    }

    function verifyVisibleText(root, text) {
        verify(visibleItems(root, item => item.text === text).length > 0, "Missing visible text: " + text)
    }

    function click(item) {
        verify(item.visible && item.enabled, "Cannot click: " + item.text)
        verify(waitForPolish(win))
        mouseClick(item)
    }

    function tabTo(item) {
        verify(item.visible)
        for (let tabs = 0; tabs < 30 && !item.activeFocus; ++tabs)
            keyClick(Qt.Key_Tab)
        verify(item.activeFocus, "Could not tab to " + item.objectName)
    }

    // The visual highlight, Accessible.selected and the search field's description agree.
    function expectSearchSelection(id) {
        const rows = resultRows()
        const selected = rows.filter(row => row.modelData.id === id)
        compare(selected.length, 1, "One visible row is " + id)
        verify(rows.length > 1, "An unselected row exists to compare")
        for (const row of rows) {
            const expected = row.modelData.id === id
            compare(row.highlighted, expected, row.modelData.id + " highlight")
            compare(row.Accessible.selected, expected, row.modelData.id + " Accessible.selected")
        }
        const position = (win.searchHits.findIndex(hit => hit.id === id) + 1) + " of " + win.searchCount
        compare(control("searchField").Accessible.description,
                [selected[0].text, selected[0].modelData.path, position].filter(part => !!part).join(", "))
    }

    function expectCountText(text) {
        const count = control("searchResultCount")
        tryCompare(count, "text", text)
        compare(count.Accessible.name, text)
    }

    function startSearch() {
        keyClick(Qt.Key_K, Qt.ControlModifier)
        tryCompare(control("searchField"), "activeFocus", true)
    }

    function replaceFocusedText(field, text) {
        verify(field.activeFocus)
        keyClick(Qt.Key_A, Qt.ControlModifier)
        fixture.clipboard = text
        keyClick(Qt.Key_V, Qt.ControlModifier)
        tryCompare(field, "text", text)
    }

    function enterQuery(text) {
        replaceFocusedText(control("searchField"), text)
        tryCompare(win, "query", text.trim())
        const list = control("searchResultsList")
        tryVerify(() => {
            if (!list.visible || !list.count)
                return true
            const rows = list.contentItem.children.filter(row => row.objectName === "searchResultDelegate"
                && !row.pooled && row.y < list.contentY + list.height && row.y + row.height > list.contentY)
            return rows.length > 0 && rows.every(row => row.status === Loader.Ready)
        }, 5000, "The visible search rows finished loading")
    }

    function previewText() {
        const body = control("searchPreviewBody")
        verify(body.visible)
        return body.getText(0, body.length)
    }

    function shown(item) {
        for (let node = item; node; node = node.parent) {
            if (!node.visible)
                return false
        }
        return !!item
    }

    function expectFocus(item, description) {
        tryVerify(() => item.activeFocus, 5000, description + ": focus is on " + win.activeFocusItem)
        verify(shown(item), description + ": the focused control is visible")
    }

    function test_closeSearchFocus_data() {
        return [
            {tag: "Escape in a notebook", notebook: "work", key: true, target: "searchAction"},
            {tag: "Close search in a notebook", notebook: "work", key: false, target: "searchAction"},
            {tag: "Escape in the library", notebook: "", key: true, target: "searchField"},
            {tag: "Close search in the library", notebook: "", key: false, target: "searchField"}
        ]
    }

    function test_closeSearchFocus(data) {
        openWindow({fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        if (data.notebook) {
            win.openBook(win.byId.get(data.notebook))
            tryVerify(() => win.book?.id === data.notebook)
        }
        startSearch()
        enterQuery("gate")
        if (data.key) {
            keyClick(Qt.Key_Escape)
        } else {
            tabTo(control("closeSearch"))
            keyClick(Qt.Key_Space)
        }
        tryCompare(win, "searchActive", false)
        expectFocus(control(data.target), data.tag)
    }

    // JOPL-0128: the preview draws resource images through the same sections as the reader. The
    // sample library reads its attachments from the program.
    function test_previewShowsResourceImages() {
        openWindow({fixtureBooks: Sample.books, fixtureNotes: Sample.notes().concat([
            sampleNote("lost-image", "Lost whiteboard", "![Old sketch](:/ffffffffffffffffffffffffffffffff)")
        ])})
        startSearch()
        enterQuery("whiteboard")
        tryVerify(() => win.searchHits.some(hit => hit.id === "whiteboard"))
        win.selectSearchResult(win.searchHits.find(hit => hit.id === "whiteboard"))
        tryVerify(() => win.searchPreviewNote?.id === "whiteboard")
        const preview = control("searchPreviewScroll")
        let picture
        tryVerify(() => !!(picture = visibleItems(preview, item => item.objectName === "noteImagePicture")[0]), 5000,
                  "The sample image renders in the preview")
        compare(picture.status, Image.Ready)
        compare(picture.implicitWidth, 96)
        compare(picture.Accessible.name, "Desk layout sketch")
        // The image section has a hidden prose text, so read the shown ones.
        compare(visibleItems(preview, item => item.objectName === "searchPreviewBody").map(body => body.getText(0, body.length)),
                ["The sketch from the planning session."])

        win.selectSearchResult(win.searchHits.find(hit => hit.id === "lost-image"))
        tryVerify(() => win.searchPreviewNote?.id === "lost-image")
        tryVerify(() => visibleItems(preview, item => item.objectName === "noteImagePlaceholderName")
                  .some(item => item.text === "Image not available: Old sketch"), 5000, "The missing image shows a placeholder")
        compare(visibleItems(preview, item => item.objectName === "noteImagePicture").length, 0)
    }

    // JOPL-0129: the preview plays the sample video, also from an HTML note's <video> element, and
    // shows cards for the sample PDF and document that hand them to the default application.
    function test_previewShowsVideoAndAttachments() {
        const htmlVideo = sampleNote("html-video", "Clipped tour", "<p>Clip</p><video controls title=\"Clipped tour\">" +
                                     "<source src=\":/" + Sample.attachments.video + "\" type=\"video/webm\"></video><p>End</p>")
        htmlVideo.markup_language = 2
        openWindow({fixtureBooks: Sample.books, fixtureNotes: Sample.notes().concat([htmlVideo])})
        startSearch()
        enterQuery("desktop tour")
        tryVerify(() => win.searchHits.some(hit => hit.id === "tour"))
        win.selectSearchResult(win.searchHits.find(hit => hit.id === "tour"))
        tryVerify(() => win.searchPreviewNote?.id === "tour")
        const preview = control("searchPreviewScroll")
        let player
        tryVerify(() => !!(player = visibleItems(preview, item => item.objectName === "noteVideo")[0]), 5000,
                  "The sample video shows a player in the preview")
        compare(player.name, "desktop-tour.webm")
        tryVerify(() => player.player.duration > 0, 5000, "The video loads")
        verify(waitForPolish(win))
        player.playButton.forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_Space)
        tryVerify(() => player.playing || player.player.position > 0, 5000, "Space plays the video in the preview")
        player.player.stop()

        control("searchField").forceActiveFocus()
        enterQuery("clipped tour")
        tryVerify(() => win.searchHits.some(hit => hit.id === "html-video"))
        win.selectSearchResult(win.searchHits.find(hit => hit.id === "html-video"))
        tryVerify(() => win.searchPreviewNote?.id === "html-video")
        tryVerify(() => visibleItems(preview, item => item.objectName === "noteVideo").length === 1, 5000,
                  "The HTML note's <video> plays in the preview")
        compare(visibleItems(preview, item => item.objectName === "searchPreviewBody").map(body => body.getText(0, body.length).trim()),
                ["Clip", "End"])

        enterQuery("warranty papers")
        tryVerify(() => win.searchHits.some(hit => hit.id === "warranty"))
        win.selectSearchResult(win.searchHits.find(hit => hit.id === "warranty"))
        tryVerify(() => win.searchPreviewNote?.id === "warranty")
        let cards
        tryVerify(() => (cards = visibleItems(preview, item => item.objectName === "noteAttachment")).length === 2, 5000,
                  "The sample PDF and document show cards")
        compare(cards.map(card => card.Accessible.name.split(",")[0]), ["Attachment warranty.pdf", "Attachment inventory.odt"])
        verify(waitForPolish(win))
        click(visibleItems(cards[0], item => item.objectName === "noteAttachmentOpen")[0])
        verify(fixture.handoff.startsWith("file://") && fixture.handoff.endsWith("/warranty.pdf"), fixture.handoff)
    }

    // JOPL-0190: a line that holds only a link to an image resource shows the image, in the preview
    // and the reader. An image that Faristol cannot decode shows a card with its type, size and icon,
    // and Open hands a copy of the file to the default application.
    function test_linkOnlyImageResources() {
        const folder = fixture.makeSyncFolder("")
        fixture.writeSyncFile(folder, "photo.heic", "These bytes are not a picture.")
        openWindow({fixtureBooks: Sample.books.concat([{id: "foss-procedures", title: "Procedures", parent_id: "foss"}]),
                    fixtureNotes: Sample.notes().concat([
            sampleNote("linked-image", "Linked whiteboard", "[whiteboard.png](:/" + Sample.attachments.image + ")")
        ])})
        createdSpy.clear()
        lib.attachFile("file://" + folder + "/photo.heic", 901, "")
        tryCompare(createdSpy, "count", 1)
        const heic = createdSpy.signalArguments[0][1]
        compare(heic.mime, "image/heif")

        startSearch()
        enterQuery("linked whiteboard")
        tryVerify(() => win.searchHits.some(hit => hit.id === "linked-image"))
        win.selectSearchResult(win.searchHits.find(hit => hit.id === "linked-image"))
        tryVerify(() => win.searchPreviewNote?.id === "linked-image")
        const preview = control("searchPreviewScroll")
        let picture
        tryVerify(() => !!(picture = visibleItems(preview, item => item.objectName === "noteImagePicture")[0]), 5000,
                  "The linked image renders in the preview")
        compare(picture.status, Image.Ready)
        compare(picture.implicitWidth, 96)
        compare(visibleItems(preview, item => item.objectName === "noteAttachment").length, 0)

        win.openSearchResult(win.selectedSearchResult)
        tryCompare(win, "searchActive", false)
        tryVerify(() => win.current?.id === "linked-image")
        const reader = control("readerScroll")
        tryVerify(() => visibleItems(reader, item => item.objectName === "noteImagePicture").length === 1, 5000,
                  "The linked image renders in the reader")
        compare(visibleItems(reader, item => item.objectName === "noteAttachment").length, 0)

        win.readNote(sampleNote("linked-heic", "Holiday photo", "[photo.heic](:/" + heic.id + ")"))
        let card
        tryVerify(() => !!(card = visibleItems(reader, item => item.objectName === "noteAttachment")[0]), 5000,
                  "An image that Faristol cannot decode shows a card")
        compare(visibleItems(reader, item => item.objectName === "noteImagePicture").length, 0)
        compare(visibleItems(reader, item => item.objectName === "noteImagePlaceholder").length, 0)
        compare(visibleItems(card, item => item.objectName === "noteAttachmentName")[0].text, "photo.heic")
        const details = visibleItems(card, item => item.objectName === "noteAttachmentDetails")[0].text
        verify(/^.+ · 30 bytes$/.test(details) && details.startsWith(lib.resource(heic.id).type), details)
        compare(lib.resource(heic.id).icon, "image-heif")
        verify(waitForPolish(win))
        click(visibleItems(card, item => item.objectName === "noteAttachmentOpen")[0])
        verify(fixture.handoff.startsWith("file://") && fixture.handoff.endsWith("/photo.heic"), fixture.handoff)
        const copy = fixture.attachmentFile(fixture.handoff)
        verify(copy.exists && !copy.writable, JSON.stringify(copy))
        compare(copy.size, 30)
        compare(win.problem, "")
    }

    // JOPL-0160: the preview draws resource images inside text and list items, like the reader.
    function test_previewShowsInlineResourceImages() {
        const image = Sample.attachments.image
        openWindow({fixtureBooks: Sample.books, fixtureNotes: Sample.notes().concat([
            sampleNote("inline-images", "Inline sketches", "Sketch ![Desk](:/" + image + ") inline\n\n" +
                       "- Item ![Desk again](:/" + image + ")\n- Gone ![Old sketch](:/ffffffffffffffffffffffffffffffff)")
        ])})
        startSearch()
        enterQuery("inline sketches")
        tryVerify(() => win.searchHits.some(hit => hit.id === "inline-images"))
        win.selectSearchResult(win.searchHits.find(hit => hit.id === "inline-images"))
        tryVerify(() => win.searchPreviewNote?.id === "inline-images")
        const body = control("searchPreviewBody")
        const text = () => body.getText(0, body.length)
        tryVerify(() => text().split("\ufffc").length === 3, 5000, "Two inline images: " + text())
        verify(text().includes("Image not available: Old sketch"), text())
        verify(body.positionToRectangle(text().indexOf("\ufffc")).height >= 64)
    }

    // JOPL-0161: an HTML note draws its resource images in the preview and the reader. An image is
    // never wider than the text, and a missing one shows its name.
    function test_htmlNoteShowsResourceImages() {
        const image = Sample.attachments.image
        const note = sampleNote("html-images", "Clipped whiteboard", "<p>Clip <img src=\":/" + image + "\" width=\"4000\"> " +
                                "and <img alt=\"Gone clip\" src=':/ffffffffffffffffffffffffffffffff'></p>")
        note.markup_language = 2
        openWindow({fixtureBooks: Sample.books.concat([{id: "foss-procedures", title: "Procedures", parent_id: "foss"}]),
                    fixtureNotes: Sample.notes().concat([note])})
        startSearch()
        enterQuery("clipped whiteboard")
        tryVerify(() => win.searchHits.some(hit => hit.id === "html-images"))
        win.selectSearchResult(win.searchHits.find(hit => hit.id === "html-images"))
        tryVerify(() => win.searchPreviewNote?.id === "html-images")
        checkHtmlImages(control("searchPreviewBody"), "Preview")

        win.openSearchResult(win.selectedSearchResult)
        tryCompare(win, "searchActive", false)
        tryVerify(() => win.current?.id === "html-images")
        checkHtmlImages(visibleItems(control("readerScroll"), item => item.objectName === "noteBody")[0], "Reader")
    }

    function checkHtmlImages(body, description) {
        const text = () => body.getText(0, body.length)
        tryVerify(() => text().includes("Image not available: Gone clip"), 5000, description + ": " + text())
        const position = text().indexOf("\ufffc")
        verify(position >= 0, description + ": the image is in the text")
        compare(text().split("\ufffc").length, 2, description + ": one image")
        // The 4000 px wide image is scaled down to the text width, keeping its 3:2 shape.
        const imageWidth = () => {
            const box = body.positionToRectangle(position), next = body.positionToRectangle(position + 1)
            return next.y === box.y ? next.x - box.x : body.width - box.x
        }
        tryVerify(() => body.width > 0 && imageWidth() <= body.width + 1 && imageWidth() > body.width / 2, 5000,
                  description + ": image width " + imageWidth() + " in " + body.width)
        verify(body.positionToRectangle(position).height > 64, description + ": the image keeps its shape")
    }

    function test_previewKeyboardScroll() {
        const paragraphs = Array.from({length: 80}, (_, index) => "Paragraph " + index + " of a long preview.")
        openWindow({fixtureBooks: Sample.books, fixtureNotes: [
            sampleNote("long-one", "Lengthy notes one", paragraphs.join("\n\n")),
            sampleNote("long-two", "Lengthy notes two", "Short.")
        ]})
        startSearch()
        enterQuery("lengthy")
        // Both titles match; bm25() ranks the short note first (JOPL-0209).
        compare(win.selectedSearchResult.id, "long-two")
        // Up and Down in the search field still move the selection.
        keyClick(Qt.Key_Down)
        compare(win.selectedSearchResult.id, "long-one")
        keyClick(Qt.Key_Up)
        compare(win.selectedSearchResult.id, "long-two")
        keyClick(Qt.Key_Down)
        compare(win.selectedSearchResult.id, "long-one")
        verify(control("searchField").activeFocus)
        tryVerify(() => win.searchPreviewNote?.id === "long-one")

        const scroll = control("searchPreviewScroll")
        tabTo(scroll)
        const ring = findChild(scroll, "readingFocus")
        verify(ring.border.width > 0, "The focused preview shows focus")
        verify(Qt.colorEqual(ring.border.color, ring.K.Theme.focusColor), "The ring uses the focus color")
        const view = scroll.contentItem
        tryVerify(() => view.contentHeight > 2 * view.height, 5000, "The preview is longer than two screens")
        compare(view.contentY, view.originY)
        const moves = [
            [Qt.Key_Down, y => y > view.originY],
            [Qt.Key_PageDown, (y, before) => y - before > view.height / 2],
            [Qt.Key_Up, (y, before) => y < before],
            [Qt.Key_PageUp, y => y === view.originY],
            [Qt.Key_End, () => view.atYEnd],
            [Qt.Key_Home, y => y === view.originY]
        ]
        for (const [key, expected] of moves) {
            const before = view.contentY
            keyClick(key)
            verify(view.contentY !== before, "Key " + key + " scrolls the preview")
            verify(expected(view.contentY, before), "Key " + key + " scrolls the preview to " + view.contentY)
        }
        compare(win.selectedSearchResult.id, "long-one")
    }

    // Users open the note in the reader to follow its links.
    function test_selectionIsDescribedOnTheField() {
        const books = Sample.books.concat([{id: "foss-procedures", title: "Procedures", parent_id: "foss"}])
        openWindow({fixtureBooks: books, fixtureNotes: [
            sampleNote("long-one", "Lengthy notes one", "One."),
            sampleNote("long-two", "Lengthy notes two", "Two.")
        ]})
        startSearch()
        enterQuery("lengthy")
        const field = control("searchField")
        compare(win.selectedSearchResult.id, "long-one")
        const path = win.selectedSearchResult.path
        verify(!!path, "The sample results have a path")
        compare(field.Accessible.description, "Lengthy notes one, " + path + ", 1 of 2")

        keyClick(Qt.Key_Down)
        compare(win.selectedSearchResult.id, "long-two")
        verify(field.activeFocus, "Focus stays in the search field")
        const selected = resultRows().find(row => row.highlighted)
        compare(field.Accessible.description, selected.text + ", " + selected.modelData.path + ", 2 of 2")
        for (const row of resultRows())
            compare(row.focusPolicy, Qt.NoFocus)

        keyClick(Qt.Key_Up)
        compare(field.Accessible.description, "Lengthy notes one, " + path + ", 1 of 2")
        keyClick(Qt.Key_Escape)
        tryCompare(win, "searchActive", false)
        compare(field.Accessible.description, "")
    }

    function test_previewContentsKinds() {
        openSample()
        startSearch()
        enterQuery("Bravo")
        const bravo = resultRows().find(row => row.modelData.id === "bravo")
        verify(bravo, "The Bravo notebook is a result")
        click(bravo)
        tryCompare(win.selectedSearchResult, "id", "bravo")
        // A list makes the rows when it lays out (JOPL-0215).
        let notebook, note
        tryVerify(() => {
            const rows = visibleItems(control("searchPreviewScroll"), item => item.objectName === "previewContentsRow")
            notebook = rows.find(row => row.modelData?.id === "proc")
            note = rows.find(row => row.modelData?.id === "handoff")
            return !!notebook && !!note
        }, 5000, "The preview lists a child notebook and a note")
        verify(notebook.icon.name.includes("folder"))
        compare(notebook.Accessible.description, "Notebook")
        verify(note.icon.name.includes("document"))
        compare(note.Accessible.description, "Note")
    }

    // JOPL-0215: the preview of a notebook with a child notebook and 20,000 notes makes rows near
    // its view only, in the order and with the text it always showed. The folder is a disposable
    // sync folder in the harness's temporary directory.
    function test_previewContentsMakeRowsNearTheView() {
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"}))
        const item = (title, props) => [title, ""].concat(Object.keys(props).map(key => key + ": " + props[key])).join("\n")
        const shelf = "a".repeat(32), child = "b".repeat(32)
        const book = {created_time: "2026-11-01T09:00:00.000Z", updated_time: "2026-11-01T09:00:00.000Z", encryption_applied: 0, deleted_time: 0, type_: 2}
        fixture.writeSyncFile(path, shelf + ".md", item("Lighthouse shelf", Object.assign({id: shelf, parent_id: ""}, book)))
        fixture.writeSyncFile(path, child + ".md", item("Child", Object.assign({id: child, parent_id: shelf}, book)))
        const noteId = index => "e" + index.toString(16).padStart(31, "0")
        for (let index = 0; index < 20000; ++index) {
            fixture.writeSyncFile(path, noteId(index) + ".md", item("Nested note " + index, {
                id: noteId(index), parent_id: shelf, created_time: "2026-11-01T09:00:00.000Z",
                updated_time: new Date(Date.UTC(2026, 0, 1) + index * 1000).toISOString(),
                is_conflict: 0, markup_language: 1, encryption_applied: 0, deleted_time: 0, type_: 1
            }))
        }
        fixture.setSetting("Connection/syncFolder", path)
        openWindow({})
        tryVerify(() => win.notes.count === 20000, 60000, "The folder library loaded")
        startSearch()
        enterQuery("Lighthouse shelf")
        click(resultRow(shelf))
        tryCompare(win.selectedSearchResult, "id", shelf)
        const preview = control("searchPreviewScroll")
        const rows = () => visibleItems(preview, row => row.objectName === "previewContentsRow")
        const made = () => {
            let count = 0
            const visit = node => {
                if (node.objectName === "previewContentsRow")
                    ++count
                for (const child of node.children)
                    visit(child)
            }
            visit(preview)
            return count
        }
        tryVerify(() => rows().length > 1)
        verify(made() < 100, "The preview made " + made() + " rows for 20,001")
        // The child notebook first, then the notes, newest first.
        const shown = rows().sort((a, b) => a.mapToItem(null, 0, 0).y - b.mapToItem(null, 0, 0).y)
        compare(shown[0].text, "Child")
        compare(shown[0].Accessible.description, "Notebook")
        compare(shown[0].modelData.id, child)
        compare(shown[1].text, "Nested note 19999")
        compare(shown[1].Accessible.description, "Note")
        compare(shown[2].text, "Nested note 19998")
        // Tab steps through the rows in order, scrolling the preview, and Shift+Tab goes back.
        shown[1].forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_Tab)
        tryVerify(() => win.activeFocusItem?.modelData?.id === noteId(19998), 5000, "Tab reaches the next note")
        keyClick(Qt.Key_Backtab)
        keyClick(Qt.Key_Backtab)
        tryVerify(() => win.activeFocusItem?.modelData?.id === child, 5000, "Shift+Tab reaches the child notebook")
        // The end of the preview shows the oldest note and still few rows.
        const flick = preview.contentItem
        flick.contentY = flick.originY + flick.contentHeight - flick.height
        tryVerify(() => rows().some(row => row.modelData?.id === noteId(0)), 5000, "The last note shows at the end")
        verify(made() < 100, "The preview made " + made() + " rows after scrolling")
        const last = rows().find(row => row.modelData.id === noteId(0))
        compare(last.text, "Nested note 0")
        // A click opens the note, as before.
        click(last)
        tryVerify(() => win.current?.id === noteId(0) && !win.searchActive, 10000)
    }

    function test_searchHeadings() {
        openSample()
        startSearch()
        enterQuery("Procedures")
        const groups = visibleItems(control("searchResultsScroll"), item => item.objectName === "searchGroupHeading")
        compare(groups.map(item => item.text), ["Notes", "Notebooks"])
        for (const group of groups) {
            compare(group.Accessible.role, Accessible.Heading)
            compare(group.Accessible.name, group.text)
        }
        const title = control("searchPreviewTitle")
        tryVerify(() => title.visible && title.text.length > 0)
        compare(title.Accessible.role, Accessible.Heading)
        compare(title.Accessible.name, title.text)
    }

    // Group headings and result rows keep the pane inset on both sides inside the list (JOPL-0232).
    function test_searchResultInset() {
        openSample()
        startSearch()
        enterQuery("Procedures")
        verify(waitForPolish(win))
        const list = control("searchResultsList")
        const inset = K.Units.largeSpacing
        const heading = visibleItems(list, item => item.objectName === "searchGroupHeading"
                                                         && item.text === "Notes")[0]
        verify(heading, "The first group heading shows")
        compare(heading.mapToItem(list, 0, 0).x, inset, "The heading starts at the inset")
        const row = resultRows().find(item => item.modelData.id === win.searchHits[0].id)
        verify(row, "The first result row shows")
        compare(row.mapToItem(list, 0, 0).x, inset, "The row starts at the inset")
        compare(row.mapToItem(list, row.width, 0).x, list.width - inset, "The row ends at the inset")
    }

    function test_previewLinksStayInert() {
        openWindow({fixtureBooks: Sample.books, fixtureNotes: [
            sampleNote("linked", "Linked reference", "See [the guide](https://example.test/guide) and [gate](:/gate).")
        ].concat(Sample.notes())})
        startSearch()
        enterQuery("linked reference")
        tryVerify(() => win.searchPreviewNote?.id === "linked")
        const body = control("searchPreviewBody")
        tryVerify(() => body.visible && body.getText(0, body.length).includes("the guide"))
        verify(!body.keyboardLinks)
        compare(body.links.length, 0)
        verify(!findChild(body, "readerLink"), "Preview links take no keyboard focus")
        verify(!body.activeFocusOnTab)
        verify(waitForPolish(win))
        const start = body.getText(0, body.length).indexOf("the guide")
        const link = body.positionToRectangle(start + 1)
        const linkY = link.y + link.height / 2
        compare(body.linkAt(link.x, linkY), "https://example.test/guide")
        mouseMove(body, link.x, linkY)
        compare(fixture.windowCursorShape(win), Qt.IBeamCursor, "Preview links keep the text cursor")
    }

    // The code block treatment and the gaps between sections, as the reader or the preview draws them.
    function sectionStyle(root) {
        verify(waitForPolish(win))
        const blocks = visibleItems(root, item => item.objectName === "codeBlock")
        compare(blocks.length, 1, "One code block")
        const block = blocks[0]
        const accent = visibleItems(block, item => item.objectName === "codeAccent")[0]
        verify(accent, "The code block has an accent bar")
        const label = visibleItems(block, item => item.text === "PY")[0]
        verify(label, "The code block shows its language")
        const code = visibleItems(block, item => item.text === "print(\"ready\")")[0]
        verify(code, "The code block shows its code")
        verify(!Qt.colorEqual(block.color, "transparent"), "The code block has its own fill")
        const sections = visibleItems(root, item => item.objectName === "noteSection")
        compare(sections.length, 3, "Prose, code and prose sections")
        const gaps = []
        for (let index = 1; index < sections.length; ++index) {
            const previous = sections[index - 1]
            gaps.push(sections[index].mapToItem(root, 0, 0).y - previous.mapToItem(root, 0, previous.height).y)
        }
        return {
            gaps: gaps,
            fill: block.color.toString(),
            accentWidth: accent.width,
            accentHeight: accent.height === block.height,
            accentColor: accent.color.toString(),
            labelX: label.mapToItem(block, 0, 0).x,
            codeX: code.mapToItem(block, 0, 0).x,
            codeY: code.mapToItem(block, 0, 0).y - label.mapToItem(block, 0, label.height).y,
            codeFont: code.font.family
        }
    }

    function test_previewMatchesReaderSections() {
        openWindow({fixtureBooks: Sample.books.concat([{id: "foss-procedures", title: "Procedures", parent_id: "foss"}]), fixtureNotes: [
            sampleNote("fenced", "Fenced sample", "Opening prose.\n\n```py\nprint(\"ready\")\n```\n\nClosing prose.")
        ].concat(Sample.notes())})
        startSearch()
        enterQuery("fenced sample")
        tryVerify(() => win.searchPreviewNote?.id === "fenced")
        const preview = sectionStyle(control("searchPreviewScroll"))
        verify(preview.codeX >= preview.accentWidth + K.Units.largeSpacing, "The preview code is inset")
        // A found command can be copied from the preview, as from the reader.
        verify(visibleItems(control("searchPreviewScroll"), item => item.text === "Copy code"
                            && typeof item.clicked === "function").length === 1,
               "The preview has a Copy action")

        keyClick(Qt.Key_Return)
        tryCompare(win, "searchActive", false)
        tryVerify(() => win.current?.id === "fenced")
        const reader = sectionStyle(control("readerScroll"))
        // Fusion's tool button has a label item with the button's text, so only buttons count.
        verify(visibleItems(control("readerScroll"), item => item.text === "Copy code"
                            && typeof item.clicked === "function").length === 1,
               "The reader keeps its Copy action")
        compare(JSON.stringify(preview), JSON.stringify(reader), "The preview draws sections as the reader does")
    }

    function test_ambiguousNotebookPaths() {
        openSample()
        startSearch()
        enterQuery("Procedures")

        expectCountText("3 results")
        const rows = resultRows().filter(row => row.modelData.kind === "notebook")
        const expected = [
            {id: "proc", path: "🦐 Work  ›  Bravo"},
            {id: "foss-procedures", path: "FOSS Dev"}
        ]
        compare(rows.map(row => row.modelData.id), expected.map(notebook => notebook.id))
        for (const notebook of expected) {
            const row = resultRows().find(result => result.modelData.id === notebook.id)
            const previousBook = win.book?.id
            verify(row.text.endsWith("Procedures"))
            verifyVisibleText(row, notebook.path)
            click(row)
            tryCompare(control("searchPreviewPath"), "text", notebook.path + "  ›  Procedures")
            compare(win.book?.id, previousBook)
            click(control("openSearchSelection"))
            tryVerify(() => win.book?.id === notebook.id)
            click(control("backToSearchResults"))
            tryCompare(control("searchField"), "activeFocus", true)
            compare(win.selectedSearchResult.id, notebook.id)
        }
    }

    function test_queryStates() {
        openSample()
        startSearch()
        enterQuery("   ")
        verifyVisibleText(control("searchResultsScroll"), "Enter a note title, notebook name, or phrase.")
        compare(resultRows().length, 0)
        verify(!control("searchResultCount").visible)
        verify(!control("openSearchSelection").visible)

        enterQuery("no matching phrase")
        compare(control("searchResultCount").text, "0 results")
        verifyVisibleText(control("searchResultsScroll"), "No matches.")
        compare(resultRows().length, 0)
        keyClick(Qt.Key_Return)
        verify(win.searchActive)
        compare(win.current, null)
    }

    function test_titleRankingAndPreviewReturn() {
        openSample()
        startSearch()
        enterQuery("premiere")
        expectCountText((titleMatchCount + 1) + " results")
        // The list makes rows near its view only (JOPL-0210), so the order comes from the results.
        const hits = win.searchHits
        compare(hits.length, titleMatchCount + 1)
        compare(hits.slice(0, titleMatchCount).map(hit => hit.id).sort(),
                Array.from({length: titleMatchCount}, (_, index) => "run-sheet-" + index).sort())
        const firstTitle = hits[0].title
        const publishing = resultRow("publishing")
        const excerpt = visibleItems(publishing, item => typeof item.text === "string" && item.text.includes("Schedule the")).pop()
        verify(excerpt, "Publishing checklist needs a result excerpt")
        verify(excerpt.text.startsWith("…"))
        verify(/Schedule the <b><u><font color='[^']+'>premiere<\/font><\/u><\/b> before announcing the release\./.test(excerpt.text),
               "Expected a highlighted premiere in the late passage: " + excerpt.text)

        tryCompare(control("searchPreviewTitle"), "text", firstTitle)
        for (let row = 0; row < titleMatchCount; ++row)
            keyClick(Qt.Key_Down)
        tryCompare(control("searchPreviewTitle"), "text", "Publishing checklist")
        verify(resultRow("publishing").highlighted)
        expectSearchSelection("publishing")
        compare(win.searchPreviewNote.id, "publishing")
        verify(previewText().includes(latePassage))
        compare(win.current, null)

        const resultsView = control("searchResultsScroll").contentItem
        const position = resultsView.contentY
        verify(position > 0, "Scroll before opening so resetting to the top would fail")
        keyClick(Qt.Key_Return)
        tryCompare(win, "searchActive", false)
        compare(win.current.id, "publishing")
        compare(win.book.id, "foss-procedures")
        verify(control("noteBody").visible)

        click(control("backToSearchResults"))
        tryCompare(control("searchField"), "activeFocus", true)
        compare(control("searchField").text, "premiere")
        compare(win.selectedSearchResult.id, "publishing")
        compare(win.searchPreviewNote.id, "publishing")
        verify(resultRows().find(row => row.modelData.id === "publishing").highlighted)
        expectSearchSelection("publishing")
        tryCompare(resultsView, "contentY", position)
    }

    // A search that matches thousands of notes makes result rows near the view only, in the
    // order of the results (JOPL-0210). The results arrive a page at a time as the list scrolls
    // (JOPL-0209).
    function test_broadSearchMakesRowsNearTheView() {
        const notes = Array.from({length: 3000}, (_, index) => sampleNote("bulk-" + index, "Bulk note " + index, "Body"))
        openWindow({fixtureBooks: [{id: "foss-procedures", title: "Procedures"}], fixtureNotes: notes})
        startSearch()
        // Layout can request the next page before enterQuery() returns.
        let firstPageIds
        const recordFirstPage = () => {
            if (firstPageIds === undefined && win.resultsQuery === "bulk")
                firstPageIds = win.searchResults.notes.map(hit => hit.id)
        }
        win.searchResultsChanged.connect(recordFirstPage)
        enterQuery("bulk")
        win.searchResultsChanged.disconnect(recordFirstPage)

        const list = control("searchResultsList")
        expectCountText("3000 results")
        const expectedIds = notes.map(note => note.id)
        compare(firstPageIds, expectedIds.slice(0, win.searchPageSize), "The first delivery contains one page in order")
        const delegates = () => list.contentItem.children.filter(item => item.objectName !== undefined
                                                                 && item.modelData !== undefined).length
        verify(delegates() > 0 && delegates() < 100, "The results made " + delegates() + " rows for 3000")
        tryVerify(() => {
            list.positionViewAtEnd()
            return list.count === 3000
        }, 30000, "Scrolling loads every page")
        compare(win.searchHits.map(hit => hit.id), expectedIds, "Results stay in order as pages load")
        list.positionViewAtEnd()
        verify(waitForPolish(win))
        // A layout pass can finish while the last row's asynchronous Loader is still building.
        tryVerify(() => resultRows().some(row => row.modelData.id === "bulk-2999"),
                  5000, "The last result shows at the end")
        verify(delegates() < 100, "The results made " + delegates() + " rows after scrolling")
    }

    // Until the search index is ready, and when it cannot open, a search finds note titles only
    // and the status says so (JOPL-0209).
    function test_titlesOnlyUntilTheIndexIsReady() {
        verify(fixture.lockSearchIndex(true))
        // The status must need two lines beside the preview. The split width is in grid units,
        // which follow the platform font, and the status text fits in one line there with a
        // narrow platform font (macOS). A 16 pt window font makes the text wider than that line.
        openSample({font: Qt.font({pointSize: 16})})
        compare(lib.searchIndex.ready, false)
        const splitWidth = Math.ceil(48 * K.Units.gridUnit)
        win.width = splitWidth - 1
        tryCompare(win.contentItem, "width", splitWidth - 1)
        startSearch()
        enterQuery("premiere")
        expectCountText(titleMatchCount + " results so far")
        verify(win.searchTitlesOnly)
        verify(!win.searchHits.some(hit => hit.id === "publishing"), "The body match needs the index")
        const message = control("searchLoadMessage")
        verify(message.visible)
        compare(message.text, "Searching note titles only until the search index is ready.")

        const preview = control("searchPreviewScroll")
        tryCompare(preview, "visible", false)
        verify(waitForPolish(win))
        const fullWidth = message.width
        const fullHeight = message.height

        win.width = splitWidth
        tryCompare(win.contentItem, "width", splitWidth)
        tryCompare(preview, "visible", true)
        verify(waitForPolish(win))
        verify(message.visible)
        verify(message.width < fullWidth, "The preview narrows the title-only status")
        tryVerify(() => message.height > fullHeight, 5000, "The title-only status wraps")
        compare(message.actions.length, 0, "An informational status has no Retry action")
    }

    // Typing waits for a pause before it searches, and the search for older text stops: its
    // results never show (JOPL-0209).
    function test_typingStopsTheOlderSearch() {
        openSample()
        startSearch()
        const terms = []
        const results = signalSpy.createObject(test, {target: lib.searchIndex, signalName: "resultsReady"})
        const shownQueries = []
        const record = () => shownQueries.push(win.query)
        win.queryChanged.connect(record)
        const field = control("searchField")
        // One event-loop turn types every prefix, so no result of an earlier one can arrive first.
        const typed = "checklist"
        for (let length = 1; length <= typed.length; ++length)
            field.text = typed.slice(0, length)
        tryCompare(win, "query", typed)
        win.queryChanged.disconnect(record)
        compare(shownQueries, [typed], "Only the last text shows its results")
        for (let index = 0; index < results.count; ++index)
            terms.push(results.signalArguments[index][1])
        verify(terms.every(term => term === "c" || term === typed),
               "Only the first and the last text were searched: " + JSON.stringify(terms))
        compare(win.searchHits.map(hit => hit.id), ["publishing"])
        results.destroy()
    }

    function test_workspaceProportions() {
        openSample()
        win.width = 1240
        tryCompare(win.contentItem, "width", 1240)
        startSearch()
        enterQuery("premiere")
        verify(waitForPolish(win))

        // The field and the results pane are bounded, as in the Search design.
        const field = control("searchField")
        const results = control("searchResultsScroll")
        verify(field.width < win.width / 2, "Search field fills the top bar: " + field.width)
        verify(results.width > win.width * .3 && results.width < win.width * .4,
               "Results pane width is out of proportion: " + results.width)

        // The count is a compact summary, not a display heading.
        const count = control("searchResultCount")
        verify(count.font.bold)
        compare(count.font.pointSize, win.font.pointSize)
        verify(visibleItems(results.parent, item => item.text === "Search results").length === 0)

        // Each row separates the title, the path and the excerpt.
        const row = resultRow("publishing")
        const texts = visibleItems(row.contentItem, item => typeof item.text === "string" && !!item.text)
        compare(texts.length, 3)
        verify(texts[0].font.bold)
        verify(!texts[1].font.bold && !texts[2].font.bold)
        verify(texts[1].font.pointSize < texts[2].font.pointSize, "Path should be smaller than the excerpt")
        verify(String(texts[1].color) !== String(texts[2].color), "Path should be dimmer than the excerpt")

        // The preview has an inset column, a compact swatch and an enabled Open action.
        for (let step = 0; step < titleMatchCount; ++step)
            keyClick(Qt.Key_Down)
        tryCompare(control("searchPreviewTitle"), "text", "Publishing checklist")
        const preview = control("searchPreviewScroll")
        const title = control("searchPreviewTitle")
        const inset = title.mapToItem(preview, 0, 0).x
        verify(inset >= 16, "Preview content sits against the pane edge: " + inset)
        verify(title.width <= preview.width - 2 * inset)
        const swatch = control("searchPreviewSwatch")
        verify(swatch.visible)
        verify(swatch.height <= control("searchPreviewPath").height * 1.5,
               "Notebook swatch is larger than a compact identity mark: " + swatch.height)
        const open = control("openSearchSelection")
        verify(open.visible && open.enabled)
        compare(open.text, "Open note")
    }

    function excerptItem(row) {
        const texts = visibleItems(row.contentItem, item => typeof item.text === "string" && !!item.text)
        verify(texts.length === 3, "Note rows show a title, a path and an excerpt")
        return texts[2]
    }

    function test_readableExcerpts() {
        const books = Sample.books.concat([{id: "foss-procedures", title: "Procedures", parent_id: "foss"}])
        const guide = sampleNote("guide", "Terminal guide",
            "## Setup\n\nRead the [console guide](https://example.com/console-guide \"Guide\") and **check** `PATH` first.\n\n"
            + "~~~sh\nconsole --version\n~~~\n\n| Tool | Use |\n| --- | --- |\n| shell | scripts |")
        const late = sampleNote("late", "Release notes",
            "Words before the passage. ".repeat(40) + "Then open the [deploy console](https://example.com/deploy) to publish.")
        openWindow({fixtureBooks: books, fixtureNotes: [guide, late].concat(Sample.notes())})
        startSearch()
        enterQuery("console")

        const rows = resultRows()
        compare(rows.map(row => row.modelData.id).sort(), ["gate", "guide", "late"])
        for (const row of rows) {
            const excerpt = excerptItem(row)
            const plain = row.modelData.excerpt
            for (const syntax of ["~~~", "```", "](", "https://", "**", "`", "##", "|"])
                verify(!plain.includes(syntax), row.modelData.id + " excerpt shows Markdown syntax " + syntax + ": " + plain)
            verify(excerpt.lineCount <= 2, row.modelData.id + " excerpt uses " + excerpt.lineCount + " lines")
            const ranges = row.modelData.matchRanges.excerpt
            verify(ranges.length > 0, row.modelData.id + " excerpt has no highlighted match")
            for (const range of ranges)
                compare(plain.substr(range.start, range.length).toLowerCase(), "console")
            verify(/<b><u><font color='#[0-9a-f]+'>console<\/font><\/u><\/b>/i.test(excerpt.text),
                   row.modelData.id + " excerpt has no visible highlight: " + excerpt.text)
        }
        const lateExcerpt = rows.find(row => row.modelData.id === "late").modelData.excerpt
        verify(lateExcerpt.startsWith("…"))
        verify(lateExcerpt.includes("Then open the deploy console to publish."), lateExcerpt)
        compare(rows.find(row => row.modelData.id === "gate").modelData.excerpt.indexOf("Drop into a console:"), 0)

        // Ranking and navigation still work from the readable excerpts.
        const guideIndex = win.searchHits.findIndex(result => result.id === "guide")
        while (win.selectedSearchResult.id !== "guide")
            keyClick(Qt.Key_Down)
        compare(win.searchHits.findIndex(result => result.id === "guide"), guideIndex)
        tryCompare(control("searchPreviewTitle"), "text", "Terminal guide")
        keyClick(Qt.Key_Return)
        tryCompare(win, "searchActive", false)
        compare(win.current.id, "guide")
    }

    // JOPL-0175: a search finds and shows the characters that character references stand for.
    function test_characterReferencesInExcerpts() {
        const books = Sample.books.concat([{id: "foss-procedures", title: "Procedures", parent_id: "foss"}])
        const menu = sampleNote("menu", "Summer menu",
            "Fish &amp; rice for the &eacute;t&eacute; menu, tagged &lt;b&gt;bold&lt;/b&gt;, at 5&#x25; off. Keep \\&amp; literal.")
        openWindow({fixtureBooks: books, fixtureNotes: [menu].concat(Sample.notes())})
        startSearch()

        enterQuery("été")
        compare(win.searchResults.notes.map(result => result.id), ["menu"])
        const rows = resultRows()
        compare(rows.length, 1)
        const plain = rows[0].modelData.excerpt
        compare(plain, "Fish & rice for the été menu, tagged <b>bold</b>, at 5% off. Keep &amp; literal.")
        // The decoded <b> shows as text, not as bold markup, beside the highlighted match.
        const shown = excerptItem(rows[0]).text
        verify(shown.includes("Fish &amp; rice") && shown.includes("&lt;b&gt;bold&lt;/b&gt;"), shown)
        verify(/<b><u><font color='#[0-9a-f]+'>été<\/font><\/u><\/b>/i.test(shown), shown)

        // The reference spelling itself is no longer searchable text.
        enterQuery("eacute")
        compare(win.searchResults.notes.length, 0)
    }

    function test_accentInsensitiveMatch() {
        const books = Sample.books.concat([{id: "foss-procedures", title: "Procedures", parent_id: "foss"}])
        const paella = sampleNote("paella", "Sopar de diumenge", "Cal posar el pebrot vermell i l'**arròs** a la paella.")
        // Decomposed text keeps each accent as a separate combining mark.
        const decomposed = sampleNote("decomposed", "Arro\u0300s negre", "Tinta de sípia.")
        openWindow({fixtureBooks: books, fixtureNotes: [paella, decomposed].concat(Sample.notes())})
        startSearch()

        for (const term of ["arros", "arròs", "ARROS", "Arro\u0300s"]) {
            enterQuery(term)
            const results = win.searchResults.notes
            compare(results.map(result => result.id).sort(), ["decomposed", "paella", "rice"], term)
            const rice = results.find(result => result.id === "rice")
            compare(rice.matchRanges.title.map(range => rice.title.substr(range.start, range.length)), ["Arròs"], term)
            const negre = results.find(result => result.id === "decomposed")
            compare(negre.matchRanges.title.map(range => negre.title.substr(range.start, range.length)), ["Arro\u0300s"], term)
            const body = results.find(result => result.id === "paella")
            compare(body.matchRanges.excerpt.map(range => body.excerpt.substr(range.start, range.length)), ["arròs"], term)
            verify(!body.titleMatch)
        }
        const row = resultRows().find(result => result.modelData.id === "rice")
        verify(/<font color='[^']+'>Arròs<\/font>/.test(row.contentItem.children[0].text), row.contentItem.children[0].text)

        enterQuery("sipia")
        compare(win.searchResults.notes.map(result => result.id), ["decomposed"])
    }

    function test_narrowPreviewAndFocus() {
        openSample()
        startSearch()
        enterQuery("premiere")
        const field = control("searchField")
        const open = control("openSearchSelection")
        const results = control("searchResultsScroll")
        const preview = control("searchPreviewScroll")
        const selectedId = win.selectedSearchResult.id
        const previewId = win.searchPreviewNote.id

        tabTo(open)
        win.width = win.minimumWidth
        tryCompare(win.contentItem, "width", win.minimumWidth)
        tryCompare(preview, "visible", false)
        verify(!open.visible)
        tryCompare(field, "activeFocus", true)
        verify(results.visible)
        compare(field.text, "premiere")
        compare(win.selectedSearchResult.id, selectedId)
        compare(win.searchPreviewNote.id, previewId)

        keyClick(Qt.Key_Down)
        tryCompare(control("searchPreviewTitle"), "text", "Premiere run sheet 2")
        const back = control("backFromSearchPreview")
        tabTo(control("showSearchPreview"))
        keyClick(Qt.Key_Space)
        compare(back.visualFocus, true, "Results should show focus immediately after opening Preview with Space")
        tryCompare(results, "visible", false)
        verify(preview.visible)
        verify(control("searchPreviewTitle").visible)
        keyClick(Qt.Key_Space)
        tryCompare(results, "visible", true)
        verify(!preview.visible)
        tryCompare(field, "activeFocus", true)
        compare(field.text, "premiere")
        compare(win.selectedSearchResult.id, "run-sheet-1")

        keyClick(Qt.Key_Down)
        compare(win.selectedSearchResult.id, "run-sheet-2")
        keyClick(Qt.Key_Return)
        tryCompare(win, "searchActive", false)
        compare(win.current.id, "run-sheet-2")
    }

    function connectedNote(id, title, body) {
        return {id: id, parent_id: folderId, title: title, body: body,
                updated_time: 1711972800000, markup_language: 1, encryption_applied: 0,
                is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""}
    }

    function startConnected(first, second) {
        fixture.reset(first, {}, [], false)
        fixture.setSecondNote(second)
        fixture.paginate()
        openWindow({})
    }

    function connectFixture() {
        service.connectLibrary("fixture", fixture.port)
        tryCompare(win, "serviceLibrary", true)
    }

    function requests(method, path) {
        return fixture.requests.filter(request => request.method === method && request.path === path)
    }

    // JOPL-0213: the service searches the bodies itself, so Faristol reads none before a search, and
    // a confirmed edit shows in the next search.
    function test_connectedSearchAndConfirmedEdit() {
        startConnected(connectedNote(firstNoteId, "Premiere handbook", "Publish after reviews are signed off."),
                       connectedNote(secondNoteId, "Publishing checklist", publishingBody))
        connectFixture()
        tryCompare(win, "searchState", "complete")
        compare(fixture.bodiesSent, 0, "Loading the library reads no body")
        startSearch()
        enterQuery("premiere")

        const count = control("searchResultCount")
        compare(count.text, "2 results")
        compare(resultRows().map(row => row.modelData.id), [firstNoteId, secondNoteId])
        verify(!control("searchLoadMessage").visible)
        compare(fixture.bodiesSent, 2, "Search reads the bodies of the shown results only")
        click(control("searchField"))
        keyClick(Qt.Key_Down)
        tryVerify(() => win.searchPreviewNote?.id === secondNoteId)
        compare(control("searchPreviewTitle").text, "Publishing checklist")
        verify(previewText().includes(latePassage))

        // Confirm the old body matches before editing the first note.
        enterQuery("signed off")
        compare(count.text, "1 result")
        compare(resultRows().map(row => row.modelData.id), [firstNoteId])
        keyClick(Qt.Key_Return)
        tryVerify(() => win.current?.id === firstNoteId && !win.pending)
        keyClick(Qt.Key_F2)
        const draft = control("draftBody")
        tryCompare(draft, "visible", true)
        const editedBody = "Confirm final handover with the publisher."
        click(draft)
        replaceFocusedText(draft, editedBody)
        keyClick(Qt.Key_S, Qt.ControlModifier)
        tryVerify(() => !win.editing && !win.pending)
        compare(win.current.id, firstNoteId)
        compare(win.current.body, editedBody)
        compare(fixture.storedNote().body, editedBody)
        compare(requests("PUT", "/notes/" + firstNoteId).length, 1)

        click(control("backToSearchResults"))
        tryCompare(control("searchField"), "activeFocus", true)
        compare(control("searchField").text, "signed off")
        // The save runs the shown search again on the service.
        expectCountText("0 results")
        verifyVisibleText(control("searchResultsScroll"), "No matches.")
        enterQuery("final handover")
        compare(count.text, "1 result")
        compare(resultRows().map(row => row.modelData.id), [firstNoteId])
        compare(fixture.unexpectedConnections, 0)
    }

    readonly property string htmlBody: "<p>Fish &amp; rice with saffron.</p><script>var hiddenScriptWord = 1</script>"
        + "<style>.hiddenStyleWord { color: red }</style><p>Serve warm.</p>"

    // HTML note bodies are read as HTML in both sources: entities decoded, scripts and styles dropped.
    function test_htmlBodyExcerpts_data() {
        return [{tag: "connected", connected: true}, {tag: "sample library", connected: false}]
    }

    function test_htmlBodyExcerpts(data) {
        if (data.connected) {
            const html = Object.assign(connectedNote(secondNoteId, "Dinner plan", htmlBody), {markup_language: 2})
            startConnected(connectedNote(firstNoteId, "Premiere handbook", "Fish & chips on **Friday**."), html)
            connectFixture()
        } else {
            const books = Sample.books.concat([{id: "foss-procedures", title: "Procedures", parent_id: "foss"}])
            const html = Object.assign(sampleNote(secondNoteId, "Dinner plan", htmlBody), {markup_language: 2})
            const markdown = sampleNote(firstNoteId, "Premiere handbook", "Fish & chips on **Friday**.")
            openWindow({fixtureBooks: books, fixtureNotes: [markdown, html].concat(Sample.notes())})
        }
        tryCompare(win, "searchState", "complete")
        startSearch()

        // The service decides which notes match (JOPL-0213); Faristol makes the excerpt from the HTML.
        const term = data.connected ? "saffron" : "fish & rice"
        enterQuery(term)
        compare(win.searchResults.notes.map(result => result.id), [secondNoteId])
        const note = win.searchResults.notes[0]
        verify(note.excerpt.startsWith("Fish & rice with saffron."), note.excerpt)
        compare(note.matchRanges.excerpt.map(range => note.excerpt.substr(range.start, range.length)), [data.connected ? "saffron" : "Fish & rice"])
        for (const hidden of ["&amp;", "hiddenScriptWord", "hiddenStyleWord", "<p>"])
            verify(!note.excerpt.includes(hidden), hidden + " in " + note.excerpt)

        for (const hidden of data.connected ? [] : ["hiddenScriptWord", "hiddenStyleWord", "amp"]) {
            enterQuery(hidden)
            compare(win.searchResults.notes.map(result => result.id), [], hidden)
        }

        // Markdown bodies keep their own readable text.
        enterQuery("fish & chips")
        compare(win.searchResults.notes.map(result => result.id), [firstNoteId])
        compare(win.searchResults.notes[0].excerpt, "Fish & chips on Friday.")
    }

    // Assistive technology reads the role, and hears each change of the accessible name.
    function compareAnnounced(item, role, description) {
        compare(item.Accessible.role, role, description + " role")
        compare(item.Accessible.name, item.text, description + " text")
    }

    function test_statusAndAlertsAreAnnounced() {
        startConnected(connectedNote(firstNoteId, "Premiere handbook", "Publish after reviews are signed off."),
                       connectedNote(secondNoteId, "Publishing checklist", publishingBody))
        connectFixture()
        tryCompare(win, "searchState", "complete")

        const banner = control("problemBanner")
        win.problem = "First problem"
        verify(banner.visible)
        compareAnnounced(banner, Accessible.AlertMessage, "first problem")
        win.problem = "Second problem"
        compare(banner.Accessible.name, "Second problem")
        compareAnnounced(banner, Accessible.AlertMessage, "second problem")
        win.problem = ""

        // A search that fails on the service is an alert (JOPL-0213).
        fixture.setSearchReply(503, '{"error":"Temporary fixture failure"}')
        startSearch()
        replaceFocusedText(control("searchField"), "premiere")
        const count = control("searchResultCount")
        const message = control("searchLoadMessage")
        tryCompare(message, "text", "Some note contents could not be loaded.")
        compareAnnounced(message, Accessible.AlertMessage, "failure")

        const retry = () => visibleItems(message, item => item.text === "Retry"
            && typeof item.clicked === "function")[0]
        tryVerify(() => !!retry(), 5000, "The failure shows a Retry button")
        compare(message.actions.length, 1)
        fixture.clearDetailReplies()
        click(retry())
        tryCompare(count, "text", "2 results")
        compareAnnounced(count, Accessible.StatusBar, "final count")
        tryCompare(message, "visible", false)
        compare(message.actions.length, 0)
    }

    function test_connectedIgnoresLatePreview() {
        const firstBody = "The original draft."
        const secondBody = "The revised draft."
        startConnected(connectedNote(firstNoteId, "Draft one", firstBody),
                       connectedNote(secondNoteId, "Draft two", secondBody))
        connectFixture()
        tryCompare(win, "searchState", "complete")
        // The service lists its results in its own order (JOPL-0213): the first note comes first,
        // so it is initially selected.
        fixture.holdNoteDetails(firstNoteId)
        previewReady.clear()

        startSearch()
        enterQuery("draft")
        compare(win.selectedSearchResult.id, firstNoteId)
        tryCompare(fixture, "heldDetailCount", 1)
        verify(control("searchPreviewLoading").visible)

        keyClick(Qt.Key_Down)
        tryCompare(previewReady, "count", 1)
        compare(previewReady.signalArguments[0][1].id, secondNoteId)
        tryCompare(control("searchPreviewTitle"), "text", "Draft two")
        compare(previewText(), secondBody)
        compare(win.searchPreviewNote.id, secondNoteId)

        fixture.releaseNoteDetails(false)
        tryCompare(previewReady, "count", 2)
        compare(previewReady.signalArguments[1][1].id, firstNoteId)
        compare(win.selectedSearchResult.id, secondNoteId)
        compare(win.searchPreviewNote.id, secondNoteId)
        compare(control("searchPreviewTitle").text, "Draft two")
        compare(previewText(), secondBody)
    }

    function tagNotes() {
        return [
            sampleNote("tagged", "Weekly plan", "Plan the #work week.\n\nSee #work-log too."),
            sampleNote("workshop", "Workshop", "Bring the #workshop kit."),
            sampleNote("coded", "Coded", "Prose only.\n\n```sh\necho #work\n```"),
            sampleNote("again", "Retro", "Close the sprint. #Work done.")
        ]
    }

    function test_tagSearchMatchesWholeTag() {
        openWindow({fixtureBooks: Sample.books.concat([{id: "foss-procedures", title: "Procedures", parent_id: "foss"}]),
                    fixtureNotes: tagNotes().concat(Sample.notes())})
        startSearch()
        enterQuery("#work")
        tryCompare(win.searchResults.notes, "length", 2)
        compare(win.searchResults.notes.map(result => result.id).sort(), ["again", "tagged"])
        compare(win.searchResults.notebooks.length, 0, "A tag search lists no notebooks")
        const tagged = win.searchResults.notes.find(result => result.id === "tagged")
        compare(tagged.matchRanges.excerpt.map(range => tagged.excerpt.substr(range.start, range.length)), ["#work"])
        enterQuery("#workshop")
        compare(win.searchResults.notes.map(result => result.id), ["workshop"])
        enterQuery("#work-log")
        compare(win.searchResults.notes.map(result => result.id), ["tagged"])
    }

    function test_readerTagLinkStartsSearch() {
        openWindow({fixtureBooks: Sample.books.concat([{id: "foss-procedures", title: "Procedures", parent_id: "foss"}]),
                    fixtureNotes: tagNotes().concat(Sample.notes())})
        startSearch()
        enterQuery("weekly plan")
        tryVerify(() => win.searchPreviewNote?.id === "tagged")
        const preview = control("searchPreviewBody")
        tryVerify(() => preview.getText(0, preview.length).includes("#work"))
        compare(preview.links.length, 0, "Preview tags stay inert")
        verify(!findChild(preview, "readerLink"))

        keyClick(Qt.Key_Return)
        tryCompare(win, "searchActive", false)
        tryVerify(() => win.current?.id === "tagged")
        const reader = visibleItems(control("readerScroll"), item => item.objectName === "noteBody")[0]
        // findLinks() assigns a new array after layout, so read reader.links on each try (JOPL-0151).
        tryVerify(() => reader.links.length === 2, 5000, "The reader finds its tag links")
        compare(reader.links.map(link => link.href), ["faristol-tag:work", "faristol-tag:work-log"])
        for (let step = 0; step < 40 && win.activeFocusItem?.objectName !== "readerLink"; ++step)
            keyClick(Qt.Key_Tab)
        compare(win.activeFocusItem.objectName, "readerLink")
        compare(win.activeFocusItem.Accessible.name, "Search for tag #work")
        compare(win.activeFocusItem.Accessible.role, Accessible.Link)
        keyClick(Qt.Key_Return)
        tryCompare(win, "searchActive", true)
        compare(control("searchField").text, "#work")
        tryCompare(win, "query", "#work")
        tryCompare(win.searchResults.notes, "length", 2)
        compare(win.searchResults.notes.map(result => result.id).sort(), ["again", "tagged"])
        tryCompare(control("searchField"), "activeFocus", true)
    }

    function excerptRangeTexts(result) {
        return result.matchRanges.excerpt.map(range => result.excerpt.substr(range.start, range.length))
    }

    function test_excerptsPreferProse() {
        const books = Sample.books.concat([{id: "foss-procedures", title: "Procedures", parent_id: "foss"}])
        const mixed = sampleNote("mixed", "Mixed sample",
            "```py\n" + "settle(ledger)\n".repeat(20) + "```\n\nOnce the ledger is closed, archive it.")
        const codeOnly = sampleNote("code-only", "Deploy steps", "Run the step below.\n\n```sh\nrun quokka-tool now\n```")
        openWindow({fixtureBooks: books, fixtureNotes: [mixed, codeOnly].concat(Sample.notes())})
        startSearch()

        // A title match shows the opening prose, not the first body hit inside PHP code.
        enterQuery("gate")
        const gate = win.searchResults.notes.find(result => result.id === "gate")
        verify(gate.titleMatch)
        compare(gate.excerpt.indexOf("Drop into a console:"), 0, gate.excerpt)
        verify(!gate.excerpt.includes("$v"), gate.excerpt)

        // A body hit in prose wins over earlier hits in fenced code.
        enterQuery("ledger")
        const prose = win.searchResults.notes.find(result => result.id === "mixed")
        verify(prose.excerpt.includes("Once the ledger is closed"), prose.excerpt)
        verify(!prose.excerpt.includes("settle("), prose.excerpt)
        compare(excerptRangeTexts(prose), ["ledger"])

        // A note whose only hit is in code still shows that code with the hit highlighted.
        enterQuery("quokka")
        const code = win.searchResults.notes.find(result => result.id === "code-only")
        verify(code.excerpt.includes("run quokka-tool now"), code.excerpt)
        compare(excerptRangeTexts(code), ["quokka"])
    }

    function matchMarks(root) {
        return visibleItems(root, item => item.objectName === "searchMatch")
    }

    // Each mark sits on the characters of a match in the text that draws it.
    function verifyMarks(text, word, description) {
        const marks = matchMarks(text)
        verify(marks.length > 0, description + ": no match is marked")
        const shown = text.getText(0, text.length).toLowerCase()
        for (const mark of marks) {
            const position = text.positionAt(mark.x + 1, mark.y + mark.height / 2)
            compare(shown.substr(position, word.length), word, description + ": the mark covers the match")
        }
        const theme = marks[0].K.Theme
        for (const mark of marks) {
            const alpha = mark.current ? win.currentMatchAlpha : win.matchAlpha
            verify(Qt.colorEqual(mark.color, Qt.alpha(theme.highlightColor, alpha)), description + ": marks use the theme highlight")
            // The marked text keeps the text color, which must stay readable on the mark.
            const shown = Qt.tint(theme.backgroundColor, mark.color)
            verify(contrast(theme.textColor, shown) >= 4.5,
                   description + ": text on the mark has contrast " + contrast(theme.textColor, shown))
        }
    }

    function selectSearchResultById(id) {
        const target = win.searchHits.findIndex(result => result.id === id)
        verify(target >= 0, "No result " + id)
        const steps = target - win.searchHits.findIndex(result => result.id === win.selectedSearchResult.id)
        for (let step = 0; step < Math.abs(steps); ++step)
            keyClick(steps > 0 ? Qt.Key_Down : Qt.Key_Up)
        compare(win.selectedSearchResult.id, id)
        tryVerify(() => win.searchPreviewNote?.id === id)
        verify(waitForPolish(win))
    }

    // WCAG relative luminance contrast between two colours.
    function contrast(first, second) {
        const channel = value => value <= 0.03928 ? value / 12.92 : Math.pow((value + 0.055) / 1.055, 2.4)
        const luminance = color => 0.2126 * channel(color.r) + 0.7152 * channel(color.g) + 0.0722 * channel(color.b)
        const [light, dark] = [luminance(first), luminance(second)].sort((a, b) => b - a)
        return (light + 0.05) / (dark + 0.05)
    }

    function matchColors(text) {
        const pattern = /<b><u><font color='([^']+)'>/g
        const colors = []
        for (let match = pattern.exec(text); match; match = pattern.exec(text))
            colors.push(Qt.color(match[1]))
        return colors
    }

    // The colour a row is drawn on: its own background, or the first opaque fill behind it.
    function rowBackground(row) {
        if (row.background?.color?.a > 0)
            return row.background.color
        for (let item = row.parent; item; item = item.parent) {
            if (item.color?.a > 0)
                return item.color
        }
        return win.color
    }

    // JOPL-0144: a matched word stays readable in a row that is not selected.
    function test_unselectedMatchesContrastWithRow() {
        const books = Sample.books.concat([{id: "foss-procedures", title: "Procedures", parent_id: "foss"}])
        const linked = sampleNote("linked-console", "Linked console", "Open the [console page](https://example.test/console) **now**.")
        openWindow({fixtureBooks: books, fixtureNotes: [linked].concat(Sample.notes())})
        startSearch()
        enterQuery("console")
        selectSearchResultById("gate")

        const rows = resultRows()
        compare(rows.map(row => row.modelData.id).sort(), ["gate", "linked-console"])
        verify(rows.some(row => !row.highlighted), "One row is not selected")
        for (const row of rows) {
            const background = rowBackground(row)
            const texts = [row.contentItem.children[0].text, excerptItem(row).text]
            const colors = [].concat(...texts.map(text => matchColors(text)))
            verify(colors.length > 0, row.modelData.id + " marks its matches: " + texts)
            for (const color of colors) {
                verify(!Qt.colorEqual(color, background), row.modelData.id + " draws its match in the row background colour " + color)
                if (row.highlighted) {
                    // The selected row keeps its highlighted text colour for matches.
                    verify(Qt.colorEqual(color, row.foreground), row.modelData.id + " selected match " + color)
                } else {
                    verify(contrast(color, background) >= 4.5,
                           row.modelData.id + " match " + color + " on " + background + " has contrast " + contrast(color, background))
                }
            }
        }
    }

    // Find in Note: Ctrl+F in the reader marks a term in the open note and steps through it. A
    // note opened from search starts with the search term; Escape closes the bar, not the note.
    function test_findInNoteWhileReading() {
        const books = Sample.books.concat([{id: "foss-procedures", title: "Procedures", parent_id: "foss"}])
        const filler = "Background prose that does not hold the word.\n\n".repeat(60)
        const late = sampleNote("late-match", "Long procedure",
            filler + "```sh\nrun wombat-sync\n```\n\n" + filler + "Finally wombat again, and Wombat.")
        openWindow({fixtureBooks: books, fixtureNotes: [late].concat(Sample.notes())})
        startSearch()
        enterQuery("wombat")
        selectSearchResultById("late-match")
        keyClick(Qt.Key_Return)
        tryCompare(win, "searchActive", false)
        tryVerify(() => win.current?.id === "late-match" && !win.pending)
        tryVerify(() => win.activeFocusItem?.row?.note?.id === "late-match", 5000, "The opened note's row has the focus")

        keyClick(Qt.Key_F, Qt.ControlModifier)
        const bar = control("readerFindBar")
        tryCompare(bar, "visible", true)
        const field = control("readerFindField")
        tryCompare(field, "activeFocus", true)
        compare(field.text, "wombat", "The bar starts with the search term")
        const status = control("readerFindStatus")
        tryCompare(status, "text", "1 of 3", 5000)
        const view = control("readerScroll").contentItem
        verify(view.contentY > 0, "The reader scrolled to the first match")
        keyClick(Qt.Key_Return)
        compare(status.text, "2 of 3")
        keyClick(Qt.Key_F3)
        compare(status.text, "3 of 3")
        keyClick(Qt.Key_Return, Qt.ShiftModifier)
        compare(status.text, "2 of 3")

        replaceFocusedText(field, "zzqx")
        tryCompare(status, "text", "No matches")

        keyClick(Qt.Key_Escape)
        tryCompare(bar, "visible", false)
        compare(win.current?.id, "late-match", "Escape closes the bar and keeps the note")
        verify(control("readerScroll").activeFocus, "The reader takes the focus back")
        compare(matchMarks(control("readerScroll")).length, 0, "No marks without the bar")
    }

    // Search started inside a notebook can narrow to that notebook and the notebooks below it.
    // It starts in All notebooks, as Ctrl+K is global. The scope applies before the count and the
    // pages, and Back to results keeps it.
    function test_searchScopeNarrowsToTheOpenNotebook() {
        const books = Sample.books.concat([{id: "foss-procedures", title: "Procedures", parent_id: "foss"}])
        const extra = [sampleNote("foss-wombat", "FOSS wombat notes", "Body.")]
        for (let index = 0; index < 60; ++index)
            extra.push(Object.assign(sampleNote("wide-wombat-" + index, "Wombat sheet " + index, "Body."), {parent_id: "proc"}))
        openWindow({fixtureBooks: books, fixtureNotes: extra.concat(Sample.notes())})
        const foss = win.byId.get("foss")
        verify(foss, "The FOSS notebook")
        win.openBook(foss)
        tryVerify(() => win.book?.id === "foss" && !win.pending)
        startSearch()
        const scope = control("searchScope")
        verify(scope.visible, "Search in a notebook offers a scope")
        compare(scope.currentIndex, 0, "Search starts in All notebooks")
        enterQuery("wombat")
        expectCountText("61 results")

        scope.forceActiveFocus()
        scope.activated(1)
        verify(win.searchScoped)
        expectCountText("1 result")
        compare(win.searchHits.map(hit => hit.id), ["foss-wombat"])
        tryCompare(control("searchField"), "activeFocus", true)

        // Back to results keeps the scope.
        tryVerify(() => win.selectedSearchResult?.id === "foss-wombat", 5000, "The scoped result is selected")
        keyClick(Qt.Key_Return)
        tryCompare(win, "searchActive", false)
        tryVerify(() => win.current?.id === "foss-wombat" && !win.pending)
        mouseClick(control("backToSearchResults"))
        tryCompare(win, "searchActive", true)
        verify(win.searchScoped, "Back to results keeps the scope")
        compare(control("searchScope").currentIndex, 1)
        expectCountText("1 result")

        scope.activated(0)
        expectCountText("61 results")
    }

    // From the library shelf, search has no notebook to narrow to.
    function test_searchFromTheShelfHasNoScope() {
        openSample()
        startSearch()
        enterQuery("gate")
        verify(!control("searchScope").visible)
        verify(control("searchScopeLabel").visible)
        compare(control("searchScopeLabel").text, "All notebooks")
    }

    // The status bar names keys that work in search, not F2, which is off there.
    function test_statusHintFollowsSearch() {
        openSample()
        win.openBook(win.byId.get("proc"))
        tryVerify(() => !win.pending && win.canEdit)
        compare(control("shortcutHint").text, "F2  Edit note")
        startSearch()
        compare(control("shortcutHint").text, "Enter  Open · Esc  Close")
        keyClick(Qt.Key_Escape)
        tryCompare(win, "searchActive", false)
        compare(control("shortcutHint").text, "F2  Edit note")
    }

    // A body-only result opens its preview at the first body match, and the preview header steps
    // through the matches. The title and notebook show in the header once they scroll away.
    function test_previewShowsLateBodyMatch() {
        const books = Sample.books.concat([{id: "foss-procedures", title: "Procedures", parent_id: "foss"}])
        const filler = "Background prose that does not hold the word.\n\n".repeat(80)
        const late = sampleNote("late-match", "Long procedure",
            filler + "```sh\nrun wombat-sync\n```\n\n" + filler + "Finally wombat again.")
        openWindow({fixtureBooks: books, fixtureNotes: [late].concat(Sample.notes())})
        startSearch()
        enterQuery("wombat")
        selectSearchResultById("late-match")
        const view = control("searchPreviewScroll").contentItem
        const status = control("searchPreviewMatches")
        tryCompare(status, "text", "1 of 2", 5000)
        verify(view.contentY > 0, "The preview scrolled to the late match")
        const current = () => matchMarks(control("searchPreviewScroll")).filter(mark => mark.current)
        compare(current().length, 1, "One match is the current one")
        let at = current()[0].mapToItem(view.contentItem, 0, 0).y
        verify(at >= view.contentY && at <= view.contentY + view.height, "The current match is in view")
        verify(control("searchPreviewHeading").text.startsWith("Long procedure · "),
               "The header names the note once its title scrolls away: " + control("searchPreviewHeading").text)

        mouseClick(control("nextPreviewMatch"))
        compare(status.text, "2 of 2")
        at = current()[0].mapToItem(view.contentItem, 0, 0).y
        verify(at >= view.contentY && at <= view.contentY + view.height, "The next match is in view")
        mouseClick(control("nextPreviewMatch"))
        compare(status.text, "1 of 2", "Next wraps to the first match")
        mouseClick(control("previousPreviewMatch"))
        compare(status.text, "2 of 2", "Previous wraps to the last match")

        // A title match opens at the top.
        control("searchField").forceActiveFocus()
        enterQuery("qxjzv")
        tryVerify(() => !win.searchPreviewNote)
        enterQuery("long procedure")
        selectSearchResultById("late-match")
        wait(200)
        compare(view.contentY, 0, "A title match keeps the preview at its title")
    }

    // The count and the steps cover every mark in the preview, the title's marks first.
    function test_previewCountsTitleMatches() {
        const books = Sample.books.concat([{id: "foss-procedures", title: "Procedures", parent_id: "foss"}])
        openWindow({fixtureBooks: books, fixtureNotes: Sample.notes()})
        startSearch()
        enterQuery("gate")
        selectSearchResultById("gate")
        const scroll = control("searchPreviewScroll")
        const title = control("searchPreviewTitle")
        const status = control("searchPreviewMatches")
        tryVerify(() => matchMarks(title).length > 0 && matchMarks(scroll).length > matchMarks(title).length, 5000)
        const total = matchMarks(scroll).length
        tryCompare(status, "text", total + " matches", 5000)
        compare(scroll.contentItem.contentY, 0, "A title match keeps the preview at its title")

        mouseClick(control("nextPreviewMatch"))
        compare(status.text, "1 of " + total)
        verify(matchMarks(title)[0].current, "The first step shows the title match")
        mouseClick(control("nextPreviewMatch"))
        compare(status.text, "2 of " + total)
        verify(!matchMarks(title).some(mark => mark.current), "The second step leaves the title")
        compare(matchMarks(scroll).filter(mark => mark.current).length, 1, "One match is the current one")
        mouseClick(control("previousPreviewMatch"))
        compare(status.text, "1 of " + total)
        verify(matchMarks(title)[0].current, "Previous returns to the title match")
    }

    function test_previewMarksMatches() {
        const books = Sample.books.concat([{id: "foss-procedures", title: "Procedures", parent_id: "foss"}])
        const linked = sampleNote("linked-console", "Linked console", "Open the [console page](https://example.test/console) **now**.")
        openWindow({fixtureBooks: books, fixtureNotes: [linked].concat(Sample.notes())})
        startSearch()

        enterQuery("gate")
        selectSearchResultById("gate")
        const title = control("searchPreviewTitle")
        compare(title.text, "Gate a video")
        verifyMarks(title, "gate", "Title")
        const code = visibleItems(control("searchPreviewScroll"), item => item.objectName === "codeBlock")
            .map(block => visibleItems(block, item => item.textFormat === TextEdit.PlainText && matchMarks(item).length)[0])
            .filter(item => !!item)
        compare(code.length, 1, "One code block marks gated")
        verifyMarks(code[0], "gate", "Code")

        enterQuery("console")
        selectSearchResultById("gate")
        compare(matchMarks(title).length, 0, "The title has no console")
        const prose = control("searchPreviewBody")
        verifyMarks(prose, "console", "Prose")

        // Formatting, links and selection survive the marks.
        selectSearchResultById("linked-console")
        const body = control("searchPreviewBody")
        tryVerify(() => body.getText(0, body.length).includes("console page"))
        verifyMarks(body, "console", "Linked prose")
        const linkBox = body.positionToRectangle(body.getText(0, body.length).indexOf("console page") + 2)
        compare(body.linkAt(linkBox.x + 1, linkBox.y + linkBox.height / 2), "https://example.test/console")
        verify(body.text.includes("now"))
        body.select(0, body.length)
        verify(body.selectedText.includes("console page now"), body.selectedText)
        const marksBefore = matchMarks(body).length
        win.font = Qt.font({family: win.font.family, pointSize: win.font.pointSize + 4})
        verify(waitForPolish(win))
        compare(matchMarks(body).length, marksBefore, "The marks follow the new layout")
        compare(body.selectionStart, 0, "Updating the marks keeps the selection")
        compare(body.selectionEnd, body.length)
        compare(win.searchPreviewNote.id, "linked-console", "Updating the marks keeps the preview")

        // The reader shows the note without marks, and returning restores the search.
        keyClick(Qt.Key_Return)
        tryCompare(win, "searchActive", false)
        tryVerify(() => win.current?.id === "linked-console")
        verify(waitForPolish(win))
        compare(matchMarks(control("readerScroll")).length, 0, "The reader marks nothing")
        click(control("backToSearchResults"))
        tryCompare(control("searchField"), "activeFocus", true)
        compare(win.query, "console")
        compare(win.selectedSearchResult.id, "linked-console")
        tryVerify(() => matchMarks(control("searchPreviewBody")).length > 0)
    }
}
