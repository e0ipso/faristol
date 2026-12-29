import QtQuick
import QtQuick.Controls as Controls
import QtTest
import org.kde.kirigami as K
import com.canpicasoft.faristol.markdown
import com.canpicasoft.faristol.library
import "../src" as Faristol

TestCase {
    id: test
    name: "ConnectedReader"
    when: windowShown

    // connectedtest.cpp exposes the harness objects as context properties.
    // Holding them here lets the tests reach them through the TestCase.
    // qmllint disable unqualified
    readonly property var service: harnessService
    readonly property var fixture: harnessFixture
    readonly property var lib: library
    // qmllint enable unqualified

    property var win
    readonly property string noteId: "11111111111111111111111111111111"
    readonly property string folderId: "22222222222222222222222222222222"
    readonly property double detailTime: 1711972800000
    // The tallest window the offscreen test screen allows, close to the 812 px default height.
    readonly property int narrowHeight: 800
    // A short window, still above the 510 px minimum height (JOPL-0146).
    readonly property int shortHeight: 600
    readonly property string fidelityTitle: "  Original title\t "
    readonly property string fidelityBody: " First\u00a0line  \r\n\r\n" +
        "```markdown\r\n\tplugin markup  \r\n```\r\n\r\n" +
        "[Attachment](:/33333333333333333333333333333333) \r\n"

    Component { id: faristol; Faristol.Main {} }
    TextMetrics { id: metrics }
    // Reports the pixel size that a font renders at, for a point-sized or a pixel-sized font.
    Text { id: fontProbe; visible: false; text: "M" }
    FontMetrics { id: bodyMetrics }
    SignalSpy { id: synced; target: test.lib; signalName: "syncFinished" }

    // Each window starts from the default size: a size stored by an earlier test would change the layout.
    function init() {
        fixture.clearSettings()
        fixture.clearSearchIndexes()
    }

    // A test that switches the editor to raw Markdown stores that mode. Put the editor and the
    // stored mode back to formatted text, so later tests open the editor as they expect.
    function cleanup() {
        if (win) {
            const body = findChild(win.contentItem, "draftBody")
            if (body)
                body.mode = "rich"
            win.setTextSizePreference("normal")
            win.destroy()
        }
        fixture.setSetting("Editor/mode", "rich")
    }

    function resetFixture(body, overrides = {}, omitted = [], forbidden = false, title = "Known title") {
        fixture.reset({
            id: noteId, parent_id: folderId, title: title, body: body,
            updated_time: detailTime, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        }, overrides, omitted, forbidden)
    }

    // Main restores the stored or default size on start, so a size set at creation would revert to the default.
    // A test that needs another size stores it in the disposable settings before the window opens.
    function connectFixture(size) {
        if (size) {
            fixture.setSetting("Window/width", size.width)
            fixture.setSetting("Window/height", size.height)
        }
        win = faristol.createObject(test)
        verify(win)
        if (size) {
            compare(win.width, size.width)
            compare(win.height, size.height)
        }
        service.connectLibrary("fixture", fixture.port)
        tryCompare(win, "serviceLibrary", true)
    }

    // A width of 0 keeps the default size and font; another width opens a narrow window with a larger font.
    function connectAtWidth(width, height = narrowHeight) {
        connectFixture(width ? {width: width, height: height} : undefined)
        if (width)
            win.font = Qt.font({family: win.font.family, pointSize: 16})
    }

    function expectWidth(width, description) {
        verify(waitForPolish(win), description)
        compare(win.width, width || win.defaultWidth, description + ": window width")
    }

    function open(body, overrides = {}, omitted = [], forbidden = false) {
        resetFixture(body, overrides, omitted, forbidden)
        connectFixture()
        win.openBook(win.books.rows().find(book => book.id === folderId))
        tryVerify(() => !win.pending && win.current?.id === noteId)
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

    function findVisibleText(item, text) {
        return findVisibleItem(item, child => child.text === text)
    }

    function clickVisibleText(text, propertyName = "text", root = win.contentItem) {
        let item
        tryVerify(() => !!(item = findVisibleItem(root, child =>
            child[propertyName] === text)), 5000, text)
        verify(waitForPolish(win), text)
        mouseClick(item)
    }

    function dialogOverlay(content: Item): Item {
        return content.Controls.Overlay.overlay
    }

    // Opens the open note's More actions menu and returns it; a menu item reads as visible only
    // while its menu is open. Open in Joplin is there (the toolbar keeps the note's main actions).
    function openNoteActions() {
        const overflow = findChild(win.contentItem, "toolbarOverflow")
        verify(overflow && overflow.visible, "More actions shows for the open note")
        const menu = findChild(overflow, "toolbarOverflowMenu")
        verify(waitForPolish(win))
        overflow.clicked()
        tryCompare(menu, "opened", true)
        return menu
    }
    function noteActionItem(menu, name) {
        const found = Array.from({length: menu.count}, (_, index) => menu.itemAt(index)).find(entry => entry?.objectName === name)
        verify(found, "Missing menu item: " + name)
        return found
    }
    function closeNoteActions(menu) {
        menu.close()
        tryCompare(menu, "visible", false)
    }

    function checkHandoff() {
        const menu = openNoteActions()
        const handoff = noteActionItem(menu, "noteHandoff")
        verify(handoff.visible)
        verify(waitForPolish(win))
        mouseClick(handoff)
        tryCompare(fixture, "handoff", "joplin://x-callback-url/openNote?id=" + noteId)
    }

    function editAndSave(body) {
        verify(win.canEdit)
        win.edit(false)
        verify(win.editing)
        findChild(win.contentItem, "draftBody").text = body
        win.save()
        tryCompare(win, "editing", false)
        compare(win.current.body, body)
        compare(fixture.lastWrite.body, body)
        compare(win.current.updated_time, detailTime + 1)
    }

    function test_detailsAndPreflight() {
        open("**Fixture Markdown**")
        compare(win.current.updated_time, detailTime)
        compare(findChild(win.contentItem, "noteDate").text, "Updated " + Qt.formatDate(new Date(detailTime), "d MMMM yyyy"))
        tryVerify(() => !!findChild(win.contentItem, "noteBody"))
        const reader = findChild(win.contentItem, "noteBody")
        reader.selectAll()
        compare(reader.selectedText, "Fixture Markdown")
        editAndSave("Edited Markdown")
    }

    function test_emptyBody() {
        open("")
        compare(win.current.body, "")
        editAndSave("Added to an empty note")
    }

    function openFixtureNotebook() {
        clickVisibleText("Fixture notebook")
        tryVerify(() => !win.pending && win.current?.id === noteId)
    }

    function test_readerMarkdown() {
        resetFixture("A **bold paragraph**.\n\n- First item\n- Second item\n\n" +
                     "[Project page](https://example.test/)\n\n" +
                     "| Name | Value |\n| --- | --- |\n| Status | Ready |")
        connectFixture()
        openFixtureNotebook()

        const date = findChild(win.contentItem, "noteDate")
        verify(findVisibleText(date.parent, "Known title"))
        compare(date.text, "Updated " + Qt.formatDate(new Date(detailTime), "d MMMM yyyy"))
        const reader = findChild(win.contentItem, "noteBody")
        verify(reader.visible)
        const text = reader.getText(0, reader.length)
        const markdown = reader.getFormattedText(0, reader.length)
        verify(text.includes("A bold paragraph."))
        verify(markdown.includes("**bold paragraph**"))
        verify(/[-*] +First item\n[-*] +Second item/.test(markdown), markdown)
        verify(markdown.includes("[Project page](https://example.test/)"), markdown)
        verify(/\| *Status *\| *Ready *\|/.test(markdown), markdown)
    }

    // JOPL-0159: the reader shows underscore emphasis in italic and bold, as Joplin and the editor do.
    function test_readerUnderscoreEmphasis() {
        resetFixture("_one_ and __two__ with a [link](https://example.test/)")
        connectFixture()
        openFixtureNotebook()
        const reader = findChild(win.contentItem, "noteBody")
        verify(reader.visible)
        compare(reader.getText(0, reader.length), "one and two with a link")
        const markdown = reader.getFormattedText(0, reader.length)
        verify(markdown.startsWith("*one* and **two**"), markdown)
        verify(!/_one_|_two_/.test(markdown), "No underline: " + markdown)
        // Links still load as links and stay reachable by keyboard.
        tryVerify(() => reader.links.length === 1)
        compare(reader.links[0].href, "https://example.test/")
    }

    // JOPL-0128: resource images load through GET /resources/:id and /resources/:id/file, stay
    // cached for the session, and a missing resource shows a placeholder with its name.
    // JOPL-0185: the editor then shows the image as the image and the missing one as its source,
    // and keeps the body byte for byte. The library caches the image for every test, so the
    // editor checks are here, after the first fetch.
    function test_readerResourceImages() {
        failOnWarning(/Cannot read resource|Cannot open/)
        const image = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1"
        const lost = "![Lost photo](:/ffffffffffffffffffffffffffffffff)"
        const original = "Sketch with __emphasis__:\r\n\r\n![Desk layout sketch](:/" + image + ")\r\n\r\n" + lost + "\r\n"
        resetFixture(original)
        connectFixture()
        openFixtureNotebook()

        const reader = findChild(win.contentItem, "readerScroll")
        let picture
        tryVerify(() => !!(picture = findVisibleItem(reader, item => item.objectName === "noteImagePicture")), 5000,
                  "The fixture image renders")
        compare(picture.status, Image.Ready)
        compare(picture.implicitWidth, 96)
        compare(picture.Accessible.name, "Desk layout sketch")
        verify(picture.width <= findChild(win.contentItem, "readerColumn").width)
        let missing
        tryVerify(() => !!(missing = findVisibleItem(reader, item => item.objectName === "noteImagePlaceholderName")), 5000,
                  "The missing resource shows a placeholder")
        compare(missing.text, "Image not available: Lost photo")
        verify(!findVisibleItem(reader, item => item.objectName === "noteImagePlaceholderName" && item !== missing),
               "Only the missing resource has a placeholder")

        // A click or Return on the picture opens it in the default application, as an attachment
        // card's Open does.
        compare(picture.Accessible.role, Accessible.Button)
        fixture.handoff = ""
        verify(waitForPolish(win))
        mouseClick(picture)
        tryVerify(() => fixture.handoff.startsWith("file://"), 5000, "The image opens: " + fixture.handoff)
        fixture.handoff = ""
        picture.forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_Return)
        tryVerify(() => fixture.handoff.startsWith("file://"), 5000, "Return opens the image: " + fixture.handoff)

        const files = () => fixture.requests.filter(request => request.path === "/resources/" + image + "/file").length
        compare(files(), 1)
        // Opening the note again uses the cached image.
        win.home()
        openFixtureNotebook()
        tryVerify(() => !!findVisibleItem(reader, item => item.objectName === "noteImagePicture" && item.status === Image.Ready))
        compare(files(), 1, "The image bytes are fetched once per session")

        keyClick(Qt.Key_F2)
        const body = findChild(win.contentItem, "draftBody")
        tryCompare(body, "activeFocus", true)
        const area = findChild(body, "markdownEditorArea")
        tryVerify(() => area.text.split("\ufffc").length === 2, 5000, "The editor shows the image: " + area.text)
        verify(body.formatAt(area.text.indexOf(lost)).source, "the missing image shows as source")
        compare(body.text, original)
        verify(!win.draftChanged)
        compare(findChild(win.contentItem, "draftState").text, "No changes to save")
        // An edit in the first block saves that block again and the image blocks as they were.
        area.cursorPosition = area.text.indexOf("Sketch") + 6
        keyClick(Qt.Key_Exclam)
        keyClick(Qt.Key_S, Qt.ControlModifier)
        tryCompare(win, "editing", false)
        const saved = original.replace("Sketch with __emphasis__", "Sketch! with **emphasis**")
        compare(fixture.storedNote().body, saved)
        compare(win.current.body, saved)
        compare(files(), 1)
    }

    // JOPL-0160: resource images inside a paragraph line and a list item render in the prose text.
    // JOPL-0163: a missing inline image shows its name once the service answers 404.
    function test_readerResourceImagesInline() {
        const image = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1"
        resetFixture("Sketch ![Desk](:/" + image + ") inline\n\n- Item ![Desk again](:/" + image + ")\n" +
                     "- Plain item\n- Gone ![Old sketch](:/ffffffffffffffffffffffffffffffff)\n\n" +
                     "Code `![kept](:/" + image + ")`")
        connectFixture()
        openFixtureNotebook()
        const reader = findChild(win.contentItem, "noteBody")
        const text = () => reader.getText(0, reader.length)
        tryVerify(() => text().split("\ufffc").length === 3, 5000, "Two inline images: " + text())
        tryVerify(() => text().includes("Image not available: Old sketch"), 1000, "The missing image shows its name: " + text())
        verify(fixture.requests.some(request => request.path === "/resources/ffffffffffffffffffffffffffffffff"),
               "The missing image is requested from the service")
        verify(text().includes("![kept](:/" + image + ")"), "Code spans keep their source")
        // Each image is drawn at its own height: the fixture image is 64 px tall.
        for (let position = text().indexOf("\ufffc"); position >= 0; position = text().indexOf("\ufffc", position + 1))
            verify(reader.positionToRectangle(position).height >= 64, "Image line height at " + position)
    }

    // JOPL-0129: a video embed plays in the reader. Its controls take keyboard focus in order and
    // play, pause, seek, mute and change the volume from the keyboard.
    function test_readerVideoAttachment() {
        const video = "b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2"
        resetFixture("Tour:\n\n![desktop-tour.webm](:/" + video + ")\n\nAfter the tour.")
        connectFixture()
        openFixtureNotebook()
        const reader = findChild(win.contentItem, "readerScroll")
        let player
        tryVerify(() => !!(player = findVisibleItem(reader, item => item.objectName === "noteVideo")), 5000,
                  "The fixture video shows a player")
        compare(player.Accessible.name, "Video desktop-tour.webm")
        verify(player.resource.source.startsWith("file://"), player.resource.source)
        verify(player.width <= findChild(win.contentItem, "readerColumn").width)
        verify(!findVisibleItem(reader, item => item.objectName === "noteImagePlaceholderName"), "A video is not a missing image")
        tryVerify(() => player.player.duration > 0 && player.player.seekable, 5000, "The video loads")

        verify(waitForPolish(win))
        player.playButton.forceActiveFocus(Qt.TabFocusReason)
        compare(player.playButton.Accessible.name, "Play desktop-tour.webm")
        keyClick(Qt.Key_Space)
        tryVerify(() => player.playing || player.player.position > 0, 5000, "Space plays the video")
        if (player.playing) {
            keyClick(Qt.Key_Space)
            tryVerify(() => !player.playing, 2000, "Space pauses the video")
        }

        keyClick(Qt.Key_Tab)
        verify(player.seekBar.activeFocus, "Tab reaches the seek bar")
        player.player.setPosition(0)
        tryVerify(() => player.player.position === 0)
        keyClick(Qt.Key_Right)
        tryVerify(() => player.player.position > 0, 2000, "Right seeks forward")
        const position = player.player.position
        keyClick(Qt.Key_Left)
        tryVerify(() => player.player.position < position, 2000, "Left seeks back")

        keyClick(Qt.Key_Tab)
        verify(player.muteButton.activeFocus, "Tab reaches Mute")
        keyClick(Qt.Key_Space)
        tryVerify(() => player.player.audioOutput.muted, 1000, "Space mutes")
        keyClick(Qt.Key_Space)
        tryVerify(() => !player.player.audioOutput.muted, 1000, "Space unmutes")
        keyClick(Qt.Key_Tab)
        verify(player.volumeBar.activeFocus, "Tab reaches the volume")
        const volume = player.player.audioOutput.volume
        keyClick(Qt.Key_Left)
        tryVerify(() => player.player.audioOutput.volume < volume, 1000, "Left lowers the volume")
        compare(player.volumeBar.Accessible.name, "Volume")
        compare(player.seekBar.Accessible.name, "Seek")
    }

    // JOPL-0129: attachment links on their own lines show cards with the file name, type and size.
    // Open hands a read-only session copy to the default application. A note link stays a link.
    function test_readerAttachmentCards() {
        const pdf = "c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3", document = "d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4"
        resetFixture("Keep these together:\n\n- [warranty.pdf](:/" + pdf + ")\n- [inventory.odt](:/" + document + ")\n\n" +
                     "[Other note](:/" + noteId + ")")
        connectFixture()
        openFixtureNotebook()
        const reader = findChild(win.contentItem, "readerScroll")
        const cards = () => findVisibleItems(reader, item => item.objectName === "noteAttachment")
        tryVerify(() => cards().length === 2, 5000, "Two attachment cards")
        const [pdfCard, documentCard] = cards()
        compare(pdfCard.name, "warranty.pdf")
        compare(documentCard.name, "inventory.odt")
        compare(pdfCard.resource.mime, "application/pdf")
        verify(/PDF/.test(pdfCard.details) && /\d/.test(pdfCard.details), pdfCard.details)
        compare(pdfCard.Accessible.name, "Attachment warranty.pdf, " + pdfCard.details)
        verify(!!findChild(pdfCard, "noteAttachmentIcon").source, "The card shows the type's icon")
        const pdfOpen = findChild(pdfCard, "noteAttachmentOpen"), documentOpen = findChild(documentCard, "noteAttachmentOpen")
        compare(pdfOpen.Accessible.name, "Open warranty.pdf")
        compare(documentOpen.Accessible.name, "Open inventory.odt")
        // The note link is not a resource, so it stays text with its link.
        const prose = findVisibleItems(reader, item => item.objectName === "noteBody").map(body => body.getText(0, body.length))
        compare(prose, ["Keep these together:", "Other note"])

        verify(waitForPolish(win))
        mouseClick(pdfOpen)
        verify(fixture.handoff.startsWith("file://") && fixture.handoff.endsWith("/warranty.pdf"), fixture.handoff)
        verify(win.confirmation.length > 0, "Open confirms the handoff")
        documentOpen.forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_Space)
        verify(fixture.handoff.endsWith("/inventory.odt"), "Space on Open hands the document over: " + fixture.handoff)
        compare(fixture.attachmentFile(fixture.handoff), {exists: true, writable: false, size: documentCard.resource.size})
        // Opening again uses the session copy; the file is fetched once.
        compare(fixture.requests.filter(request => request.path === "/resources/" + document + "/file").length, 1)
        // The library opens nothing that is not a loaded video or file.
        verify(!lib.openResource(noteId))
        verify(!lib.openResource("../" + document))
    }

    // JOPL-0183: an attachment link inside a sentence opens the session copy, not a Joplin note.
    // The first click waits for the load; Return on the focused link then opens the loaded copy.
    function test_readerProseAttachmentLink() {
        const pdf = "c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3", missingId = "55555555555555555555555555555555"
        resetFixture("Keep [warranty.pdf](:/" + pdf + ") with the receipt.\n\n[Missing note](:/" + missingId + ")")
        connectFixture()
        openFixtureNotebook()
        const reader = readerText()
        verify(!findVisibleItem(findChild(win.contentItem, "readerScroll"), item => item.objectName === "noteAttachment"),
               "A link inside a sentence stays a link")

        fixture.handoff = ""
        clickNoteLink("warranty.pdf")
        tryVerify(() => fixture.handoff.startsWith("file://") && fixture.handoff.endsWith("/warranty.pdf"), 5000,
                  "The click hands the session copy over: " + fixture.handoff)
        compare(fixture.attachmentFile(fixture.handoff).writable, false)
        compare(win.current.id, noteId)
        const downloads = () => fixture.requests.filter(request => request.path === "/resources/" + pdf + "/file").length
        const downloaded = downloads()

        clickNoteLink("Missing note")
        tryVerify(() => fixture.handoff === "joplin://x-callback-url/openNote?id=" + missingId, 5000,
                  "A missing note still opens in Joplin: " + fixture.handoff)

        tryVerify(() => reader.links.length === 2, 5000, "The reader finds its links")
        for (let step = 0; step < 40 && win.activeFocusItem?.objectName !== "readerLink"; ++step)
            keyClick(Qt.Key_Tab)
        expectFocusedLink(reader, "warranty.pdf", "Tab into the reader")
        fixture.handoff = ""
        keyClick(Qt.Key_Return)
        verify(fixture.handoff.endsWith("/warranty.pdf"), "Return hands the copy over: " + fixture.handoff)
        compare(downloads(), downloaded, "Return opens the copy that is already loaded")
    }

    // JOPL-0184: a video larger than 32 MiB plays from the service. It goes to the session copy as
    // it arrives. An image that large is refused.
    function test_readerLargeAttachments() {
        const video = "e5e5e5e5e5e5e5e5e5e5e5e5e5e5e5e5", image = "f6f6f6f6f6f6f6f6f6f6f6f6f6f6f6f6"
        const size = 48 * 1024 * 1024
        fixture.addLargeAttachment(video, "b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2", "screen-recording.webm", size)
        fixture.addLargeAttachment(image, "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1", "scan.png", size)
        resetFixture("Recording:\n\n![screen-recording.webm](:/" + video + ")\n\n![scan.png](:/" + image + ")\n\nEnd.")
        connectFixture()

        lib.resource(video)
        tryVerify(() => lib.resource(video).state !== "loading", 20000, "The video loads")
        const entry = lib.resource(video)
        compare(entry.state, "ready", entry.reason)
        compare(entry.size, size)
        compare(fixture.attachmentFile(entry.source), {exists: true, writable: false, size: size})

        openFixtureNotebook()
        const reader = findChild(win.contentItem, "readerScroll")
        let player
        tryVerify(() => !!(player = findVisibleItem(reader, item => item.objectName === "noteVideo")), 5000,
                  "The large video shows a player")
        compare(player.Accessible.name, "Video screen-recording.webm")
        tryVerify(() => player.player.duration > 0 && player.player.seekable, 10000, "The large video plays")
        tryVerify(() => lib.resource(image).state === "failed", 20000, "The large image is refused")
        compare(lib.resource(image).reason, "This attachment is too large to show.")
        tryVerify(() => !!findVisibleItem(reader, item => item.objectName === "noteImagePlaceholderName"
                                          && item.text === "Image not available: scan.png"), 5000, "The image shows its placeholder")
    }

    function test_copyCodeBlocks() {
        resetFixture("```js\n  closed  \n\tline two\n```\n\n" +
                     "  ~~~py\n    indented  \n  \tline two\n  ~~~\n\n" +
                     "~~~sh\n  until EOF  \n\n\tlast line  \n")
        connectFixture()
        openFixtureNotebook()

        const blocks = [
            {label: "JS", code: "  closed  \n\tline two"},
            {label: "PY", code: "  indented  \n\tline two"},
            {label: "Shell", code: "  until EOF  \n\n\tlast line  \n"}
        ]
        for (const block of blocks) {
            let copy
            tryVerify(() => !!(copy = findVisibleItem(win.contentItem, item =>
                item.text === "Copy code" && !!findVisibleText(item.parent, block.label))), 5000, block.label)
            // The button is visible before the reader's layouts place it; a click at that point misses it.
            verify(waitForPolish(win), block.label)
            fixture.clipboard = "clipboard before " + block.label
            win.confirmation = ""
            mouseClick(copy)
            tryCompare(fixture, "clipboard", block.code)
            expectConfirmation("Copied")
        }
        expectConfirmationHides()
    }

    // Code is coloured by its fence language. An unlabelled block stays plain and gets no highlighter.
    function test_codeBlockHighlighting() {
        const css = "a { color: red; }"
        const plain = "plain words"
        resetFixture("```css\n" + css + "\n```\n\n```\n" + plain + "\n```\n")
        connectFixture()
        openFixtureNotebook()

        const codeText = text => findVisibleItem(win.contentItem, item =>
            item.textDocument !== undefined && item.text === text)
        let cssText, plainText
        tryVerify(() => !!(cssText = codeText(css)) && !!(plainText = codeText(plain)), 5000)
        const colours = item => CodeHighlighting.layoutFormats(item.textDocument, 0)
            .filter(format => format.length > 0).map(format => String(format.foreground))
        tryVerify(() => new Set(colours(cssText)).size >= 2, 5000, "Distinct CSS token colours")
        verify(findChild(cssText, "codeHighlighter"), "The CSS block has a highlighter")
        compare(colours(plainText), [], "No formats in the unlabelled block")
        compare(findChild(plainText, "codeHighlighter"), null, "The unlabelled block has no highlighter")
    }

    // A confirmation is announced as a status, never takes focus and hides by itself.
    function expectConfirmation(text) {
        const message = findChild(win.contentItem, "confirmation")
        tryCompare(message, "visible", true)
        compare(message.text, text)
        compare(message.Accessible.role, Accessible.StatusBar)
        compare(message.Accessible.name, text)
        verify(!message.activeFocus, "The confirmation takes no focus")
        for (let node = win.activeFocusItem; node; node = node.parent)
            verify(node !== message, "Focus is not inside the confirmation")
    }

    function expectConfirmationHides() {
        tryCompare(findChild(win.contentItem, "confirmation"), "visible", false, 10000)
        compare(win.confirmation, "")
    }

    // JOPL-0177: the confirmation is as wide as its icon and text, so it draws its frame and keeps
    // a short text on one line. A text wider than the window wraps inside the frame.
    function test_confirmationFitsItsText() {
        resetFixture("Body")
        connectFixture()
        const message = findChild(win.contentItem, "confirmation")
        const lineOf = text => findVisibleItem(message, item => item.lineCount !== undefined && item.text === text)
        const reloaded = "Reloaded the current version"
        win.confirm(reloaded)
        expectConfirmation(reloaded)
        verify(waitForPolish(win))
        compare(win.width, win.defaultWidth, "Default window width")
        metrics.font = message.font
        metrics.text = reloaded
        verify(message.width > metrics.advanceWidth, message.width + " px frame for " + metrics.advanceWidth + " px text")
        const shortLine = lineOf(reloaded)
        verify(shortLine.width >= metrics.advanceWidth, shortLine.width + " px label for " + metrics.advanceWidth + " px text")
        compare(shortLine.lineCount, 1)
        verify(message.background.width === message.width && message.background.visible, "The frame is drawn")

        const wide = Array(40).fill("Reloaded").join(" ")
        win.confirm(wide)
        expectConfirmation(wide)
        verify(waitForPolish(win))
        compare(message.width, win.contentItem.width - 2 * K.Units.gridUnit)
        const wrapped = lineOf(wide)
        verify(wrapped.lineCount > 1, "A long text wraps")
        verify(wrapped.mapToItem(message, wrapped.width, 0).x <= message.width - message.rightPadding,
            "The wrapped label stays inside the frame")
    }

    function checkReaderLayout(description) {
        verify(waitForPolish(win), description)
        const column = findChild(win.contentItem, "readerColumn")
        const page = findChild(win.contentItem, "readerPage")
        verify(column.width > 0, description)
        verify(column.width <= 48 * win.textHeight + 1, description + ": reading measure " + column.width)
        verify(column.mapToItem(page, column.width, 0).x <= page.width, description + ": column fits the page")
        const date = findChild(win.contentItem, "noteDate")
        const body = findChild(win.contentItem, "noteBody")
        verify(!Qt.colorEqual(date.color, body.color), description + ": the date is set apart from prose")
        verify(body.selectByMouse, description)
        const block = findVisibleItem(win.contentItem, item => item.objectName === "codeBlock")
        const accent = findVisibleItem(block, item => item.objectName === "codeAccent")
        verify(accent.width >= 2, description)
        compare(accent.height, block.height)
        verify(!Qt.colorEqual(accent.color, block.color), description + ": the accent stands out from the fill")
        verify(!Qt.colorEqual(block.color, page.color), description + ": code has its own fill")
        const code = findVisibleText(block, "  indented\n\tline")
        verify(code, description)
        verify(code.mapToItem(block, 0, 0).x >= accent.width + K.Units.largeSpacing, description + ": code inset")
        verify(block.mapToItem(column, block.width, 0).x <= column.width + 1, description + ": code fits the column")
    }

    function test_readerTypography() {
        resetFixture("Opening paragraph with a [link](https://example.test/).\n\n" +
                     "```py\n  indented\n\tline\n```\n\n" +
                     "| Tier | Term ID |\n| --- | --- |\n| OG | 20237 |")
        connectFixture({width: 720, height: narrowHeight})
        const defaultFont = win.font
        win.font = Qt.font({family: win.font.family, pointSize: 16})
        win.openBook(win.books.rows().find(book => book.id === folderId))
        tryVerify(() => !win.pending && win.current?.id === noteId)
        expectWidth(720, "720 px with a larger font")
        checkReaderLayout("720 px with a larger font")
        win.font = defaultFont
        win.width = 1600
        expectWidth(1600, "Wide window")
        checkReaderLayout("Wide window")
    }

    readonly property string styledBody: "Opening paragraph with a [link](https://example.test/).\n\n" +
        "## Section heading\n\n```py\nprint(\"ready\")\n```\n\n> Quoted line\n\n" +
        "- First bullet\n- Second bullet\n\n1. First step\n2. Second step\n\n" +
        "| Tier | Term |\n| --- | --- |\n| OG | 20237 |\n\n![Pic](https://example.test/pic.png)"
    // Text in each element of styledBody, and the same element in the editor where it differs.
    readonly property var styledElements: [
        {name: "paragraph", text: "Opening paragraph"},
        {name: "link", text: "link"},
        {name: "heading", text: "Section heading"},
        {name: "quote", text: "Quoted line"},
        {name: "first bullet", text: "First bullet"},
        {name: "last bullet", text: "Second bullet"},
        {name: "numbered item", text: "First step"},
        {name: "table cell", text: "OG"},
        // The editor shows images as their source (JOPL-0132), so only the block compares.
        {name: "image", text: "\ufffc", editorText: "![Pic]", blockOnly: true}
    ]

    function findVisibleItems(item, matches, found = []) {
        if (!item.visible)
            return found
        if (matches(item))
            found.push(item)
        for (const child of item.children)
            findVisibleItems(child, matches, found)
        return found
    }

    // The note style's presentation of `text` in the reader's prose.
    function readerPresentation(text) {
        for (const body of findVisibleItems(findChild(win.contentItem, "readerScroll"), item => item.objectName === "noteBody")) {
            const presentation = body.noteStyle.presentationOf(body.textDocument, text)
            if (Object.keys(presentation).length)
                return presentation
        }
        fail("The reader shows " + JSON.stringify(text))
    }

    function editorPresentation(text) {
        const editor = findChild(win.contentItem, "draftBody")
        const presentation = editor.noteStyle.presentationOf(editor.textArea.textDocument, text)
        verify(Object.keys(presentation).length, "The editor shows " + JSON.stringify(text))
        return presentation
    }

    // The visible treatment of the code block in `root`, relative to its frame.
    function codeTreatment(root, codeArea) {
        const frame = findVisibleItem(root, item => item.objectName === "codeBlock")
        verify(frame, "a code block frame")
        const accent = findVisibleItem(frame, item => item.objectName === "codeAccent")
        const label = findVisibleItem(frame, item => item.objectName === "codeLanguage")
        const code = codeArea(frame)
        return {
            fill: String(frame.color),
            accentWidth: accent.width,
            accentHeight: accent.height === frame.height,
            accentColor: String(accent.color),
            label: label.text,
            labelX: label.mapToItem(frame, 0, 0).x,
            codeX: code.x,
            codeY: code.y,
            codeFont: code.family
        }
    }

    function textHeight(textEdit, text) {
        const index = textEdit.getText(0, textEdit.length).indexOf(text)
        verify(index >= 0, text)
        return textEdit.positionToRectangle(index).height
    }

    function test_readerKeepsTextAfterAngleBracketPlaceholders() {
        const markdown = "# File setup\n\n1. Choose <local folder> and continue.\n2. Select the file.\n" +
            "3. Use <file-name> to label it.\n4. Confirm the choice.\n\n" +
            "## Next steps\n\n- Review the result.\n- Keep a copy.\n\n" +
            "Use <strong>this label</strong> here.\n\nLine before<br>Line after\n\n" +
            "Keep `<local folder>` in code, \\<file-name> as escaped text, and [the manual](<manual>) as a link.\n\n" +
            "    Example <file-name>\n\n>     Quoted example <file-name>\n\n" +
            "```text\n<file-name>\n```\n\nFinished."
        open(markdown)
        const parts = findVisibleItems(findChild(win.contentItem, "readerScroll"), item => item.objectName === "noteBody")
        const rendered = parts.map(part => part.getText(0, part.length)).join("\n")
        for (const text of ["Choose <local folder> and continue.", "Select the file.", "Use <file-name> to label it.",
                            "Confirm the choice.", "Next steps", "Review the result.", "Keep a copy.",
                            "Use this label here.", "Line before", "Line after",
                            "Keep <local folder> in code, <file-name> as escaped text, and the manual as a link.",
                            "Example <file-name>", "Quoted example <file-name>", "Finished."])
            verify(rendered.includes(text), text + " is visible in the reader: " + JSON.stringify(rendered))
        verify(readerPresentation("Select the file.").listIndent > 0)
        verify(readerPresentation("Review the result.").listIndent > 0)
        const reader = parts[0]
        verify(reader.getFormattedText(0, reader.length).includes("**this label**"), "paired HTML keeps its formatting")
        tryVerify(() => reader.links.some(link =>
            link.href === "manual" && reader.getText(link.start, link.end) === "the manual"))

        keyClick(Qt.Key_F2)
        const editor = findChild(win.contentItem, "draftBody")
        tryCompare(editor, "activeFocus", true)
        compare(editor.text, markdown, "The original Markdown is preserved")
    }

    // The reader and the editor apply one note style (JOPL-0165): every element has the same
    // block margins, list indent, fonts, colours and table borders, and code blocks have the same
    // fill, accent, label and inset. The style changes no saved Markdown.
    function test_readerAndEditorShareNoteStyle() {
        resetFixture(styledBody)
        connectFixture()
        openFixtureNotebook()
        verify(waitForPolish(win))
        const readerBody = findVisibleItem(findChild(win.contentItem, "readerScroll"), item => item.objectName === "noteBody")
        const style = readerBody.noteStyle
        const reader = {}
        for (const element of styledElements)
            reader[element.name] = readerPresentation(element.text)
        const readerCode = codeTreatment(findChild(win.contentItem, "readerScroll"), frame => {
            const code = findVisibleText(frame, "print(\"ready\")")
            verify(code, "the reader shows the code")
            const origin = code.mapToItem(frame, 0, 0)
            return {x: origin.x, y: origin.y, family: code.font.family}
        })
        const readerHeading = textHeight(readerBody, "Section heading")

        keyClick(Qt.Key_F2)
        const editor = findChild(win.contentItem, "draftBody")
        tryCompare(editor, "activeFocus", true)
        verify(waitForPolish(win))
        compare(editor.text, styledBody, "the style adds nothing to the Markdown")
        for (const element of styledElements) {
            const shown = editorPresentation(element.editorText ?? element.text)
            const read = reader[element.name]
            for (const key of element.blockOnly ? ["topMargin", "bottomMargin", "leftMargin", "rightMargin"] : Object.keys(read))
                compare(shown[key], read[key], element.name + " " + key)
        }
        verify(Qt.colorEqual(reader.link.foreground, style.linkColor), "links take the style's colour")
        verify(reader["first bullet"].listIndent > 0, "lists are indented")
        verify(reader["first bullet"].bottomMargin < reader["last bullet"].bottomMargin, "list items sit closer than blocks")
        verify(reader.quote.leftMargin > 0, "quotes are indented")
        verify(reader["table cell"].tableCellPadding > 0, "table cells have padding")
        compare(reader["table cell"].tableBorder, 0, "Qt Quick draws no table grid; NoteTableFrames draws the table")
        const editorCode = codeTreatment(editor, frame => {
            const area = editor.textArea
            const position = area.text.indexOf("print(")
            verify(position >= 0, "the editor shows the code")
            const box = area.positionToRectangle(position)
            const origin = area.mapToItem(frame, box.x, box.y)
            return {x: origin.x, y: origin.y, family: editorPresentation("print(").fontFamilies.split(",")[0]}
        })
        compare(JSON.stringify(editorCode), JSON.stringify(readerCode), "the editor draws code blocks as the reader does")
        verify(!Qt.colorEqual(readerCode.fill, "transparent") && readerCode.accentWidth >= 2 && readerCode.accentHeight,
               "code has a fill and an accent rule")
        compare(readerCode.label, "PY")

        // Editing restyles the new text and still saves untouched Markdown byte for byte.
        editor.textArea.insert(0, "x")
        editor.textArea.remove(0, 1)
        compare(editor.text, styledBody)

        // A larger font restyles both views.
        const editorHeading = textHeight(editor.textArea, "Section heading")
        const defaultFont = win.font
        win.font = Qt.font({family: win.font.family, pointSize: defaultFont.pointSize * 2})
        tryVerify(() => textHeight(editor.textArea, "Section heading") > editorHeading, 5000, "the editor follows the font size")
        keyClick(Qt.Key_Escape)
        tryCompare(win, "editing", false)
        const resized = findVisibleItem(findChild(win.contentItem, "readerScroll"), item => item.objectName === "noteBody")
        tryVerify(() => textHeight(resized, "Section heading") > readerHeading, 5000, "the reader follows the font size")
        win.font = defaultFont
    }

    // The rendered sizes of the text that the text size changes (issue #71): the window font, the
    // reader's prose and code, the status bar and, after F2, the editor.
    function textSizes() {
        verify(waitForPolish(win))
        const reader = findChild(win.contentItem, "readerScroll")
        let body, code
        tryVerify(() => !!(body = findVisibleItem(reader, item => item.objectName === "noteBody"
                                                  && item.getText(0, item.length).includes("Opening paragraph")))
                  && !!(code = findVisibleText(reader, "print(\"ready\")")), 5000, "the reader shows the note")
        const status = findVisibleItem(findChild(win.contentItem, "statusBar"), item =>
            item.text === win.libraryLabel && item.font !== undefined)
        verify(status, "the status bar shows the library name")
        fontProbe.font = win.font
        return {
            textHeight: win.textHeight,
            windowPixels: fontProbe.fontInfo.pixelSize,
            body: textHeight(body, "Opening paragraph"),
            bodyPoints: body.font.pointSize,
            fixedPoints: body.noteStyle.fixedFont.pointSize,
            code: code.font.pointSize,
            status: status.font.pointSize
        }
    }

    // How the reader lays out its prose, for a failure message: the item's font, the font the
    // platform picks for it, its metrics, and the format of the measured text.
    function readerBodyReport() {
        const reader = findChild(win.contentItem, "readerScroll")
        const body = findVisibleItem(reader, item => item.objectName === "noteBody"
                                     && item.getText(0, item.length).includes("Opening paragraph"))
        fontProbe.font = body.font
        bodyMetrics.font = body.font
        const format = body.noteStyle.presentationOf(body.textDocument, "Opening paragraph")
        return `font ${body.font.family} ${body.font.pointSize} pt, shown at ${fontProbe.fontInfo.family} `
            + `${fontProbe.fontInfo.pointSize} pt ${fontProbe.fontInfo.pixelSize} px, metrics height `
            + `${bodyMetrics.height} line ${bodyMetrics.lineSpacing}, text format ${format.fontPointSize} pt `
            + `${format.fontPixelSize} px, line ${textHeight(body, "Opening paragraph")}`
    }

    function editorSizes() {
        keyClick(Qt.Key_F2)
        const editor = findChild(win.contentItem, "draftBody")
        tryCompare(editor, "activeFocus", true)
        verify(waitForPolish(win))
        const sizes = {
            editorPoints: editor.font.pointSize,
            editor: textHeight(editor.textArea, "Opening paragraph"),
            editorCode: editorPresentation("print(").fontPointSize
        }
        keyClick(Qt.Key_Escape)
        tryCompare(win, "editing", false)
        return sizes
    }

    function expectScaled(scaled, normal, factor, tolerance, description) {
        for (const key of Object.keys(normal)) {
            const ratio = scaled[key] / normal[key]
            verify(Math.abs(ratio - factor) <= tolerance,
                   description + " " + key + ": " + normal[key] + " to " + scaled[key] + " is " + ratio)
        }
    }

    function test_textSizeScalesAllText_data() {
        return [{tag: "desktop font"}, {tag: "pixel font", pixelSize: 20}]
    }

    // Very big makes all text 1.3 times the Normal size at once, and Normal is the desktop font,
    // a pixel-sized one included (issue #71).
    function test_textSizeScalesAllText(data) {
        resetFixture("Opening paragraph with plain words.\n\n```py\nprint(\"ready\")\n```\n")
        connectFixture()
        if (data.pixelSize)
            win.baseFont = Qt.font({family: win.baseFont.family, pixelSize: data.pixelSize})
        openFixtureNotebook()
        compare(win.textSize, "normal")

        const normal = textSizes()
        const normalEditor = editorSizes()
        if (data.pixelSize) {
            compare(win.font.pixelSize, data.pixelSize, "Normal keeps the pixel size")
            compare(normal.windowPixels, data.pixelSize)
        } else {
            compare(win.font.family, K.Theme.defaultFont.family, "Normal is the desktop font")
            compare(win.font.pointSize, K.Theme.defaultFont.pointSize, "Normal is the desktop font size")
            compare(normal.bodyPoints, K.Theme.defaultFont.pointSize)
            compare(normalEditor.editorPoints, K.Theme.defaultFont.pointSize)
        }
        compare(normal.fixedPoints, K.Theme.fixedWidthFont.pointSize)
        compare(normal.code, K.Theme.fixedWidthFont.pointSize)

        const normalReport = readerBodyReport()
        win.setTextSizePreference("veryBig")
        const big = textSizes()
        const bigReport = readerBodyReport()
        // Font sizes scale exactly; line heights round to whole pixels.
        expectScaled({bodyPoints: big.bodyPoints, fixedPoints: big.fixedPoints, code: big.code},
                     {bodyPoints: normal.bodyPoints, fixedPoints: normal.fixedPoints, code: normal.code},
                     1.3, 0.01, "Very big")
        // The status bar uses the small font. The offscreen platform's small font sets no size of its
        // own, so at Normal the label takes the window font's size; compare the step to the small font.
        fuzzyCompare(big.status, K.Theme.smallFont.pointSize * 1.3, 0.01)
        // Some platforms (macOS) draw a font at a whole pixel size, so the drawn size is within one
        // pixel of the requested size, and line heights follow the drawn size.
        const report = " (Normal: " + normalReport + "; Very big: " + bigReport + ")"
        verify(Math.abs(big.windowPixels - normal.windowPixels * 1.3) <= 1,
               "Very big draws the window font at " + big.windowPixels + " px" + report)
        const drawnStep = big.windowPixels / normal.windowPixels
        expectScaled({textHeight: big.textHeight, body: big.body}, {textHeight: normal.textHeight, body: normal.body},
                     drawnStep, 0.1, "Very big" + report)
        if (data.pixelSize)
            compare(big.windowPixels, Math.round(data.pixelSize * 1.3), "A pixel font grows by the step too")
        const bigEditor = editorSizes()
        expectScaled({editorPoints: bigEditor.editorPoints, editorCode: bigEditor.editorCode},
                     {editorPoints: normalEditor.editorPoints, editorCode: normalEditor.editorCode},
                     1.3, 0.01, "Very big editor")
        expectScaled({editor: bigEditor.editor}, {editor: normalEditor.editor}, drawnStep, 0.1, "Very big editor")

        win.setTextSizePreference("normal")
        const restored = textSizes()
        for (const key of Object.keys(normal))
            compare(restored[key], normal[key], "Normal again: " + key)
    }

    function clickNoteLink(label) {
        const reader = findChild(win.contentItem, "noteBody")
        verify(waitForPolish(win))
        const start = reader.getText(0, reader.length).indexOf(label)
        verify(start >= 0, label)
        const rect = reader.positionToRectangle(start + 1)
        const y = rect.y + rect.height / 2
        verify(reader.linkAt(rect.x, y), label)
        mouseClick(reader, rect.x, y)
    }

    function test_handoffBySource_data() {
        return [
            {tag: "fixture", source: LibrarySource.Fixture, handoff: false},
            {tag: "folder", source: LibrarySource.Folder, handoff: true},
            {tag: "service", source: LibrarySource.Service, handoff: true}
        ]
    }

    // Open in Joplin needs only a real Joplin note ID, not the Web Clipper service.
    function test_handoffBySource(data) {
        const missingId = "55555555555555555555555555555555"
        const missingUrl = "joplin://x-callback-url/openNote?id=" + missingId
        const body = "[Missing note](:/" + missingId + ")"
        resetFixture(body)
        if (data.source === LibrarySource.Service) {
            connectFixture()
            openFixtureNotebook()
        } else {
            if (data.source === LibrarySource.Folder) {
                // The same notebook and note as a sync folder that Faristol opens at start.
                const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"}))
                fixture.writeSyncFile(path, folderId + ".md", syncItem("Fixture notebook", "", {
                    id: folderId, parent_id: "", created_time: "2026-11-01T09:00:00.000Z",
                    updated_time: "2026-11-01T09:00:00.000Z", deleted_time: 0, encryption_applied: 0, type_: 2
                }))
                fixture.writeSyncFile(path, noteId + ".md", syncItem("Known title", body, {
                    id: noteId, parent_id: folderId, created_time: "2026-11-01T09:00:00.000Z",
                    updated_time: "2026-11-02T09:00:00.000Z", is_conflict: 0, is_todo: 0, markup_language: 1,
                    encryption_applied: 0, deleted_time: 0, type_: 1
                }))
                fixture.setSetting("Connection/syncFolder", path)
                win = faristol.createObject(test)
            } else {
                win = faristol.createObject(test, {
                    fixtureBooks: [{id: folderId, parent_id: "", title: "Fixture notebook"}],
                    fixtureNotes: [{id: noteId, parent_id: folderId, title: "Known title", body: body,
                                    updated_time: detailTime, markup_language: 1}]
                })
            }
            verify(win)
            tryVerify(() => win.librarySource === data.source && win.books.count === 1 && win.notes.count === 1, 5000,
                      "The library loads")
            win.openBook(win.books.at(0))
            tryVerify(() => !win.pending && win.current?.id === noteId)
        }
        compare(win.librarySource, data.source)
        const actions = openNoteActions()
        compare(noteActionItem(actions, "noteHandoff").visible, data.handoff)
        closeNoteActions(actions)

        fixture.handoff = ""
        clickNoteLink("Missing note")
        // The library looks the ID up as an attachment first, so the handoff can come later (JOPL-0183).
        if (data.handoff)
            tryVerify(() => fixture.handoff === missingUrl, 5000, "Handoff: " + fixture.handoff)
        compare(fixture.handoff, data.handoff ? missingUrl : "")
        compare(win.current.id, noteId)
        if (data.handoff)
            checkHandoff()
    }

    function test_internalLinks() {
        const targetId = "44444444444444444444444444444444"
        const targetNotebook = "33333333333333333333333333333333"
        const missingId = "55555555555555555555555555555555"
        resetFixture("[Referenced note](:/" + targetId + ")\n\n[Missing note](:/" + missingId + ")")
        fixture.setSecondNote(Object.assign(fixture.storedNote(), {
            id: targetId, parent_id: targetNotebook, title: "Referenced note", body: "Target notebook content"
        }))
        connectFixture()
        openFixtureNotebook()

        clickNoteLink("Missing note")
        // The library looks the ID up as an attachment first, so the handoff can come later (JOPL-0183).
        tryVerify(() => fixture.handoff === "joplin://x-callback-url/openNote?id=" + missingId, 5000, fixture.handoff)
        compare(win.current.id, noteId)
        clickNoteLink("Referenced note")
        tryVerify(() => !win.pending && win.current?.id === targetId)
        compare(win.book.id, targetNotebook)
        compare(win.current.body, "Target notebook content")
        compare(fixture.handoff, "joplin://x-callback-url/openNote?id=" + missingId)
    }

    // JOPL-0189: a notebook with the open note and a note to link, with a draft of the open note.
    readonly property string linkedNoteId: "44444444444444444444444444444444"
    function editWithNoteToLink(text) {
        resetFixture(text)
        fixture.setSecondNote(Object.assign(fixture.storedNote(), {
            id: linkedNoteId, parent_id: folderId, title: "Referenced note", body: "Target content",
            updated_time: detailTime - 1
        }))
        connectFixture()
        clickVisibleText("Fixture notebook")
        tryVerify(() => !win.pending && !!win.current)
        if (win.current.id !== noteId)
            win.openNote(win.notes.rows().find(note => note.id === noteId))
        tryVerify(() => !win.pending && win.current?.id === noteId)
        win.edit(false)
        verify(win.editing)
        const body = findChild(win.contentItem, "draftBody")
        tryCompare(body, "activeFocus", true)
        return body
    }

    function sidebarNoteDrag(id) {
        let source
        tryVerify(() => !!(source = findVisibleItem(win.contentItem, item =>
            item.objectName === "sidebarNoteDrag" && item.noteId === id)), 5000, "the sidebar lists note " + id)
        return source
    }

    // The point of a text position in the editor, for a drop there.
    function textPoint(area, position) {
        const place = area.positionToRectangle(position)
        return {x: place.x + 1, y: place.y + place.height / 2}
    }

    // JOPL-0189: a note row dragged from the sidebar into the draft inserts the note's title as a link
    // at the drop point. One Undo removes it, the draft saves the Joplin link, and the reader opens it.
    function test_dragNoteFromSidebarLinksIt() {
        const body = editWithNoteToLink("See here")
        const area = findChild(body, "markdownEditorArea")
        // The main search stays hidden while a draft is open.
        win.startSearch()
        verify(!win.searchActive)

        const source = sidebarNoteDrag(linkedNoteId)
        verify(source.enabled, "the drag works while the row is disabled for the draft")
        verify(!source.parent.item.enabled)
        const link = "[Referenced note](:/" + linkedNoteId + ")"
        compare(source.mimeData["text/plain"], link)
        const position = area.text.indexOf("here")
        verify(waitForPolish(win))
        const point = textPoint(area, position)

        // The editor shows where the note goes while it is dragged over the text.
        verify(fixture.dragMimeData(area, point.x, point.y, source.mimeData, false))
        compare(body.noteDropPosition, position)
        verify(findChild(body, "noteDropCaret").visible)
        fixture.leaveDrag(area)
        compare(body.noteDropPosition, -1)
        compare(body.text, "See here")

        verify(fixture.dragMimeData(area, point.x, point.y, source.mimeData, true))
        compare(body.noteDropPosition, -1)
        compare(body.text, "See " + link + "here")
        compare(area.cursorPosition, position + "Referenced note".length)
        tryCompare(area, "activeFocus", true)
        wait(0)
        keyClick(Qt.Key_Z, Qt.ControlModifier)
        compare(body.text, "See here", "one Undo removes the dropped link")

        verify(fixture.dragMimeData(area, point.x, point.y, source.mimeData, true))
        compare(body.text, "See " + link + "here")
        wait(0)
        // Text typed after the link is not part of it.
        keyClick(Qt.Key_Space)
        wait(0)
        compare(body.text, "See " + link + " here")
        compare(body.formatAt(position + "Referenced note".length).link, "")
        win.save()
        tryCompare(win, "editing", false)
        compare(fixture.lastWrite.body, "See " + link + " here")
        clickNoteLink("Referenced note")
        tryVerify(() => !win.pending && win.current?.id === linkedNoteId)
    }

    // JOPL-0189: a drag past the platform drag distance starts the note drag; a short click on a
    // row opens the note as before.
    function test_sidebarRowClickIsNotADrag() {
        resetFixture("Text")
        fixture.setSecondNote(Object.assign(fixture.storedNote(), {
            id: linkedNoteId, parent_id: folderId, title: "Referenced note", body: "Target content"
        }))
        connectFixture()
        clickVisibleText("Fixture notebook")
        tryVerify(() => !win.pending && !!win.current)
        const target = win.current.id === noteId ? linkedNoteId : noteId
        const source = sidebarNoteDrag(target)
        const row = source.parent.item
        verify(row.enabled)
        verify(waitForPolish(win))
        mousePress(row, row.width / 2, row.height / 2)
        mouseMove(row, row.width / 2 + 1, row.height / 2 + 1, -1, Qt.LeftButton)
        verify(!source.dragging, "a move under the drag distance is no drag")
        mouseRelease(row, row.width / 2 + 1, row.height / 2 + 1)
        tryVerify(() => !win.pending && win.current?.id === target)
        verify(!source.dragging)

        // Past the drag distance the row's note is dragged instead, and the row is not clicked. The
        // offscreen platform drops nowhere; test_dragNoteFromSidebarLinksIt sends the drop.
        const other = sidebarNoteDrag(target === noteId ? linkedNoteId : noteId)
        const otherRow = other.parent.item
        verify(waitForPolish(win))
        mousePress(otherRow, 10, otherRow.height / 2)
        mouseMove(otherRow, 40, otherRow.height / 2, -1, Qt.LeftButton)
        mouseMove(otherRow, 80, otherRow.height / 2, -1, Qt.LeftButton)
        verify(other.dragging, "a move past the drag distance drags the note")
        mouseRelease(otherRow, 80, otherRow.height / 2)
        tryVerify(() => !other.dragging)
        wait(50)
        compare(win.current.id, target, "the drag did not click the row")
    }

    // JOPL-0189: the link picker finds notes as the main search does. Without a mouse, Enter on a
    // result inserts its link at the caret; a result dragged into the text links it there.
    function test_linkPickerFindsNotes() {
        const body = editWithNoteToLink("Start")
        const area = findChild(body, "markdownEditorArea")
        const bar = findChild(win.contentItem, "formatBar")
        const dialog = findChild(bar, "linkDialog")
        const search = findChild(bar, "linkNoteSearch")
        const results = findChild(bar, "linkNoteResults")
        const link = "[Referenced note](:/" + linkedNoteId + ")"
        function pickByKeyboard() {
            area.cursorPosition = area.length
            keyClick(Qt.Key_K, Qt.ControlModifier)
            tryCompare(dialog, "opened", true)
            tryCompare(findChild(bar, "linkTarget"), "activeFocus", true)
            keyClick(Qt.Key_Tab)
            tryCompare(search, "activeFocus", true)
            for (const character of "referenced")
                keyClick(character)
            tryCompare(results, "count", 1)
            compare(search.Accessible.description, "Referenced note, Fixture notebook, 1 of 1")
            keyClick(Qt.Key_Return)
            tryCompare(dialog, "visible", false)
            compare(body.text, "Start" + link)
            tryCompare(area, "activeFocus", true)
            wait(0)
        }
        pickByKeyboard()
        keyClick(Qt.Key_Z, Qt.ControlModifier)
        compare(body.text, "Start", "one Undo removes the picked link")
        pickByKeyboard()
        for (const character of " more")
            keyClick(character)
        wait(0)
        compare(body.text, "Start" + link + " more")
        compare(body.formatAt(area.length - 1).link, "")
        keyClick(Qt.Key_Z, Qt.ControlModifier)
        compare(body.text, "Start" + link)

        // A result dragged from the picker into the text.
        keyClick(Qt.Key_K, Qt.ControlModifier)
        tryCompare(dialog, "opened", true)
        search.forceActiveFocus()
        search.text = "Target content"
        tryCompare(results, "count", 1)
        let source
        tryVerify(() => !!(source = findChild(results, "linkNoteDrag")))
        compare(source.noteId, linkedNoteId)
        verify(waitForPolish(win))
        const row = source.parent
        const rowY = row.height / 2
        function startPickerDrag() {
            verify(dialog.modal)
            mousePress(row, 10, rowY)
            mouseMove(row, 40, rowY, -1, Qt.LeftButton)
            mouseMove(row, 80, rowY, -1, Qt.LeftButton)
            verify(source.dragging, "the picker row starts a drag")
            verify(!dialog.modal && dialog.dim, "the editor can receive the drag")
        }
        startPickerDrag()
        mouseRelease(row, 80, rowY)
        tryCompare(dialog, "modal", true)
        verify(dialog.opened, "a cancelled drag leaves the picker open")
        tryCompare(search, "activeFocus", true)

        startPickerDrag()
        const point = textPoint(area, 0)
        const accepted = fixture.dragMimeData(area, point.x, point.y, source.mimeData, true)
        mouseRelease(area, point.x, point.y)
        verify(accepted, "the editor accepts the picker drop")
        compare(body.text, link + "Start" + link)
        tryCompare(dialog, "visible", false)
        tryCompare(area, "activeFocus", true)

        // A click on a result links the selection to the note.
        area.select(area.text.indexOf("tar"), area.text.indexOf("tar") + 3)
        keyClick(Qt.Key_K, Qt.ControlModifier)
        tryCompare(dialog, "opened", true)
        search.text = "referenced"
        tryCompare(results, "count", 1)
        let result
        tryVerify(() => !!(result = findChild(results, "linkNoteResult")))
        verify(waitForPolish(win))
        mouseClick(result)
        tryCompare(dialog, "visible", false)
        const linkedStart = "S[tar](:/" + linkedNoteId + ")t"
        compare(body.text, link + linkedStart + link)
        win.save()
        tryCompare(win, "editing", false)
        compare(fixture.lastWrite.body, link + linkedStart + link)
    }

    // JOPL-0187, JOPL-0197 and JOPL-0199 in the window: link syntax typed in the draft and a link
    // made in the link dialog both end at their label, each Undo after typing past the new link
    // changes the text, and the note saves both links.
    function test_typedAndDialogLinksSave() {
        resetFixture("See docs")
        connectFixture()
        openFixtureNotebook()
        keyClick(Qt.Key_F2)
        const body = findChild(win.contentItem, "draftBody")
        tryCompare(body, "activeFocus", true)
        const area = findChild(body, "markdownEditorArea")
        const typed = "See docs [Faristol](https://example.org)"

        area.cursorPosition = area.length
        for (const character of " [Faristol](https://example.org)")
            keyClick(character)
        wait(0)
        compare(body.text, typed)
        compare(body.formatAt(area.text.indexOf("Faristol")).link, "https://example.org")
        for (const character of " now")
            keyClick(character)
        wait(0)
        compare(body.text, typed + " now")
        compare(body.formatAt(area.length - 1).link, "", "text typed after a typed link is plain")

        // The link dialog, with the keyboard, links the word at the caret.
        area.cursorPosition = area.text.indexOf("docs") + 1
        keyClick(Qt.Key_K, Qt.ControlModifier)
        const bar = findChild(win.contentItem, "formatBar")
        const dialog = findChild(bar, "linkDialog")
        tryCompare(dialog, "opened", true)
        const target = findChild(bar, "linkTarget")
        tryCompare(target, "activeFocus", true)
        for (const character of "https://example.test/docs")
            keyClick(character)
        keyClick(Qt.Key_Return)
        tryCompare(dialog, "visible", false)
        tryCompare(area, "activeFocus", true)
        const linked = "See [docs](https://example.test/docs) [Faristol](https://example.org) now"
        compare(body.text, linked)
        compare(body.formatAt(area.text.indexOf("docs")).link, "https://example.test/docs")
        // The caret at the end of the label, where JOPL-0197 ends the link.
        area.cursorPosition = area.text.indexOf("docs") + "docs".length
        wait(0)
        keyClick(Qt.Key_Exclam)
        wait(0)
        const extended = "See [docs](https://example.test/docs)! [Faristol](https://example.org) now"
        compare(body.text, extended, "text typed after the dialog's link is plain")

        keyClick(Qt.Key_Z, Qt.ControlModifier)
        wait(0)
        compare(body.text, linked, "the first Undo removes the typed text")
        keyClick(Qt.Key_Z, Qt.ControlModifier)
        wait(0)
        compare(body.text, typed + " now", "the second Undo removes the dialog's link")
        keyClick(Qt.Key_Z, Qt.ControlModifier | Qt.ShiftModifier)
        keyClick(Qt.Key_Z, Qt.ControlModifier | Qt.ShiftModifier)
        wait(0)
        compare(body.text, extended, "two Redo steps bring back the link and the typed text")

        keyClick(Qt.Key_S, Qt.ControlModifier)
        tryCompare(win, "editing", false)
        compare(fixture.lastWrite.body, extended)
        compare(fixture.storedNote().body, extended)
    }

    // Shared with the search preview test: each key scrolls the focused reading area.
    function checkKeyboardScroll(scroll, description) {
        const ring = findChild(scroll, "readingFocus")
        verify(ring.border.width > 0, description + ": the focused area shows focus")
        verify(Qt.colorEqual(ring.border.color, ring.K.Theme.focusColor), description + ": the ring uses the focus color")
        const view = scroll.contentItem
        verify(view.contentHeight > 2 * view.height, description + ": the note is longer than two screens")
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
            verify(view.contentY !== before, description + ": key " + key + " scrolls")
            verify(expected(view.contentY, before), description + ": key " + key + " scrolls to " + view.contentY)
        }
        verify(win.activeFocusItem === scroll, description + ": the area keeps focus")
    }

    function readerText() {
        return findVisibleItem(win.contentItem, item => item.objectName === "noteBody")
    }

    function test_linkHoverCursor_data() {
        return [
            {tag: "Markdown", markup: 1, body: "Plain text and a [project link](https://example.test/)."},
            {tag: "HTML", markup: 2, body: '<p>Plain text and a <a href="https://example.test/">project link</a>.</p>'}
        ]
    }

    function test_linkHoverCursor(data) {
        open(data.body, {markup_language: data.markup})
        const reader = readerText()
        verify(reader)
        verify(waitForPolish(win))
        const start = reader.getText(0, reader.length).indexOf("project link")
        verify(start >= 0)
        const link = reader.positionToRectangle(start + 1)
        const linkY = link.y + link.height / 2
        compare(reader.linkAt(link.x, linkY), "https://example.test/")
        mouseMove(reader, link.x, linkY)
        tryVerify(() => fixture.windowCursorShape(win) === Qt.PointingHandCursor, 5000,
                  "Hovering over the link shows the hand cursor")

        const plain = reader.positionToRectangle(1)
        mouseMove(reader, plain.x, plain.y + plain.height / 2)
        tryVerify(() => fixture.windowCursorShape(win) === Qt.IBeamCursor, 5000,
                  "Moving back onto plain text restores the text cursor")
    }

    function expectFocusedLink(reader, label, description) {
        tryVerify(() => win.activeFocusItem?.objectName === "readerLink", 5000,
                  description + ": focus is on " + win.activeFocusItem)
        const link = win.activeFocusItem
        compare(link.Accessible.name, label, description)
        const ring = findChild(link, "linkFocus")
        verify(ring.visible, description + ": the focused link shows focus")
        verify(ring.border.width > 0, description)
        verify(Qt.colorEqual(ring.border.color, ring.K.Theme.focusColor), description + ": the ring uses the focus color")
        const start = reader.positionToRectangle(reader.text.length ? reader.links.find(range => range.href === link.href).start : 0)
        const topLeft = link.mapToItem(reader, 0, 0)
        verify(topLeft.x <= start.x && topLeft.x + link.width > start.x && topLeft.y <= start.y
               && topLeft.y + link.height >= start.y + start.height, description + ": the ring surrounds the link")
    }

    // At 720 x 600 px the reader column wraps "Project page" at its space; it stays one link.
    function test_keyboardLinks_data() {
        return [{tag: "default width", width: 0}, {tag: "720 px with a larger font", width: 720},
                {tag: "720 x 600 px with a larger font", width: 720, height: shortHeight}]
    }

    function test_keyboardLinks(data) {
        const targetId = "44444444444444444444444444444444"
        const missingId = "55555555555555555555555555555555"
        resetFixture("Read [Referenced note](:/" + targetId + ") and [Project page](https://example.test/page).\n\n"
                     + "[Missing note](:/" + missingId + ")")
        fixture.setSecondNote(Object.assign(fixture.storedNote(), {
            id: targetId, parent_id: "33333333333333333333333333333333", title: "Referenced note", body: "Target content"
        }))
        connectAtWidth(data.width, data.height)
        openFixtureNotebook()
        expectWidth(data.width, data.tag)
        const reader = readerText()
        verify(reader)
        // findLinks() assigns a new array after layout, so read reader.links on each try.
        // tryCompare(reader.links, ...) would keep polling the empty array it started with (JOPL-0148).
        tryVerify(() => reader.links.length === 3, 5000, data.tag + ": the reader finds its links")
        compare(reader.links.map(range => reader.getText(range.start, range.end)),
                ["Referenced note", "Project page", "Missing note"])

        for (let step = 0; step < 40 && win.activeFocusItem?.objectName !== "readerLink"; ++step)
            keyClick(Qt.Key_Tab)
        expectFocusedLink(reader, "Referenced note", "Tab into the reader")
        keyClick(Qt.Key_Tab)
        expectFocusedLink(reader, "Project page", "Tab")
        keyClick(Qt.Key_Tab)
        expectFocusedLink(reader, "Missing note", "Tab")
        keyClick(Qt.Key_Backtab)
        expectFocusedLink(reader, "Project page", "Shift+Tab")

        fixture.handoff = ""
        keyClick(Qt.Key_Return)
        compare(fixture.handoff, "https://example.test/page")
        compare(win.current.id, noteId)
        keyClick(Qt.Key_Tab)
        keyClick(Qt.Key_Enter)
        tryVerify(() => fixture.handoff === "joplin://x-callback-url/openNote?id=" + missingId, 5000, fixture.handoff)

        keyClick(Qt.Key_Backtab)
        keyClick(Qt.Key_Backtab)
        expectFocusedLink(reader, "Referenced note", "Shift+Tab")
        keyClick(Qt.Key_Return)
        tryVerify(() => !win.pending && win.current?.id === targetId)
        compare(win.current.body, "Target content")
    }

    function test_readerKeyboardScroll_data() {
        return [{tag: "default width", width: 0}, {tag: "720 px with a larger font", width: 720}]
    }

    function test_readerKeyboardScroll(data) {
        const paragraphs = Array.from({length: 80}, (_, index) => "Paragraph " + index + " of a long note.")
        resetFixture(paragraphs.join("\n\n"))
        connectAtWidth(data.width)
        openFixtureNotebook()
        expectWidth(data.width, data.tag)
        const scroll = findChild(win.contentItem, "readerScroll")
        for (let step = 0; step < 40 && !(win.activeFocusItem === scroll); ++step)
            keyClick(Qt.Key_Tab)
        verify(win.activeFocusItem === scroll, "The reader is in the tab order")
        checkKeyboardScroll(scroll, data.tag)
    }

    // The window's own Shortcut objects, which findChild does not reach.
    function shortcutNamed(name) {
        for (let i = 0; i < win.contentData.length; ++i) {
            if (win.contentData[i].objectName === name)
                return win.contentData[i]
        }
        return null
    }

    function checkShortcutTooltip(name, shortcutName) {
        const control = findChild(win.contentItem, name)
        verify(control?.visible, name)
        const shortcut = shortcutNamed(shortcutName)
        verify(shortcut, shortcutName)
        verify(shortcut.nativeText.length > 0, shortcutName)
        verify(control.Controls.ToolTip.text.includes(shortcut.nativeText),
               name + " tooltip \"" + control.Controls.ToolTip.text + "\" names " + shortcut.nativeText)
        return control
    }

    function test_shortcutTooltips() {
        resetFixture("Original Markdown")
        connectFixture()
        openFixtureNotebook()
        const search = checkShortcutTooltip("searchAction", "searchShortcut")
        checkShortcutTooltip("newNoteAction", "newShortcut")
        checkShortcutTooltip("editNoteAction", "editShortcut")

        // Keyboard focus shows the tooltip, as hovering does.
        for (let step = 0; step < 40 && !search.activeFocus; ++step)
            keyClick(Qt.Key_Tab)
        verify(search.visualFocus)
        tryVerify(() => search.Controls.ToolTip.visible)

        // The tooltip follows the shortcut's sequence.
        shortcutNamed("searchShortcut").sequence = "Ctrl+J"
        verify(search.Controls.ToolTip.text.includes(fixture.nativeShortcut("Ctrl+J")), search.Controls.ToolTip.text)

        keyClick(Qt.Key_F2)
        tryCompare(win, "editing", true)
        checkShortcutTooltip("saveDraft", "saveShortcut")
    }

    function test_editorShortcuts() {
        resetFixture("Original Markdown")
        connectFixture()
        openFixtureNotebook()

        const body = findChild(win.contentItem, "draftBody")
        keyClick(Qt.Key_F2)
        tryCompare(body, "activeFocus", true)
        compare(body.text, "Original Markdown")

        // Ctrl+Shift+M switches to raw Markdown and back while the editor or the format bar has
        // the focus, and does nothing from the title field.
        const modeKey = () => keyClick(Qt.Key_M, Qt.ControlModifier | Qt.ShiftModifier)
        modeKey()
        verify(body.rawMode, "Ctrl+Shift+M in the editor shows raw Markdown")
        tryCompare(findChild(body, "markdownSourceArea"), "activeFocus", true)
        modeKey()
        verify(!body.rawMode, "Ctrl+Shift+M in raw Markdown goes back to formatted text")
        tryCompare(findChild(body, "markdownEditorArea"), "activeFocus", true)
        const modeButton = findChild(win.contentItem, "markdownModeButton")
        modeButton.forceActiveFocus()
        tryCompare(modeButton, "activeFocus", true)
        modeKey()
        verify(body.rawMode, "Ctrl+Shift+M in the format bar shows raw Markdown")
        modeKey()
        verify(!body.rawMode, "Ctrl+Shift+M switches back")
        const draftTitle = findChild(win.contentItem, "draftTitle")
        draftTitle.forceActiveFocus()
        tryCompare(draftTitle, "activeFocus", true)
        modeKey()
        verify(!body.rawMode, "Ctrl+Shift+M in the title field does not switch the mode")
        compare(body.text, "Original Markdown")
        verify(!win.draftChanged, "switching the mode is not a change")

        body.forceActiveFocus()
        body.text = "Edited **Markdown**"
        keyClick(Qt.Key_S, Qt.ControlModifier)
        tryCompare(win, "editing", false)
        compare(win.current.id, noteId)
        compare(win.current.body, "Edited **Markdown**")
        compare(fixture.lastWrite.body, "Edited **Markdown**")

        const title = findChild(win.contentItem, "draftTitle")
        keyClick(Qt.Key_N, Qt.ControlModifier)
        tryCompare(body, "activeFocus", true)
        compare(title.text, "")
        compare(body.text, "")
        title.text = "Created with the keyboard"
        body.text = "New Markdown"
        keyClick(Qt.Key_S, Qt.ControlModifier)
        tryCompare(win, "editing", false)
        verify(win.current.id !== noteId)
        compare(win.current.parent_id, folderId)
        compare(win.current.title, "Created with the keyboard")
        compare(win.current.body, "New Markdown")
        compare(fixture.createdNoteCount, 1)
    }

    function draftAction(name) {
        const action = findChild(win.contentItem, name)
        verify(action, name)
        return action
    }

    function checkDraftWorkspace(description) {
        verify(waitForPolish(win), description)
        const page = findChild(win.contentItem, "readerPage")
        const column = findChild(win.contentItem, "draftColumn")
        const title = findChild(win.contentItem, "draftTitle")
        const body = findChild(win.contentItem, "draftBody")
        const tools = findChild(win.contentItem, "draftTools")
        verify(column.visible, description)
        verify(column.width > 0 && column.width <= 48 * win.textHeight + 1, description + ": draft measure " + column.width)
        verify(column.mapToItem(page, column.width, 0).x <= page.width, description + ": draft fits the page")
        // The title keeps the reader's title scale when the window is at least 800 px tall. In a
        // shorter window it shrinks, so the source keeps the work area (JOPL-0146).
        if (win.height >= narrowHeight)
            compare(title.font.pixelSize, Math.round(win.textHeight * 3.4), description + ": reader title scale")
        else
            verify(title.font.pixelSize <= Math.round(win.textHeight * 3.4), description + ": title scale at most the reader's")
        verify(body.leftPadding >= 2 * K.Units.largeSpacing, description + ": padded source")
        verify(body.topPadding >= K.Units.largeSpacing, description + ": padded source")
        verify(body.height > title.height, description + ": the source has the work area")
        verify(tools.width >= column.width - 1, description + ": room for authoring controls")
        verify(tools.mapToItem(column, 0, 0).y < body.mapToItem(column, 0, 0).y, description + ": tools above the source")
        compare(findChild(win.contentItem, "draftContext").text, "Editing in Fixture notebook")
        for (const name of ["cancelDraft", "saveDraft", "draftState"]) {
            const item = draftAction(name)
            verify(item.visible, description + ": " + name)
            const right = item.mapToItem(win.contentItem, item.width, item.height)
            verify(right.x <= win.width + 1 && right.y <= win.height + 1, description + ": " + name + " fits the window")
        }
        verify(!findVisibleText(win.contentItem, "Search"), description + ": no disabled navigation")
        // In a narrow window the sidebar opens over the draft on demand (JOPL-0203).
        if (win.narrow)
            keyClick(Qt.Key_F9)
        const selected = findVisibleItem(win.contentItem, item => item instanceof Controls.ItemDelegate
                                         && item.text === "Known title")
        verify(selected && selected.highlighted && selected.enabled, description + ": the edited note stays selected")
        if (win.narrow) {
            keyClick(Qt.Key_Escape)
            tryCompare(win, "sidebarOverlayOpen", false)
            verify(win.editing, description + ": Escape closes the sidebar, not the draft")
        }

        title.forceActiveFocus()
        const frame = findChild(title, "draftTitleFrame")
        const focusColor = String(frame.border.color)
        verify(frame.border.color.a > 0 && frame.border.width >= 2, description + ": visible title focus")
        // Tab goes from the title through the formatting bar to the note text (JOPL-0046).
        const bar = findChild(win.contentItem, "formatBar")
        let controls = 0
        for (let step = 0; step < 20 && !body.activeFocus; ++step) {
            keyClick(Qt.Key_Tab)
            if (body.activeFocus)
                break
            const focused = win.activeFocusItem
            verify(bar.within(focused, bar), description + ": Tab reaches " + focused + " in the formatting bar")
            verify(focused.visualFocus, description + ": visible focus on " + focused.objectName)
            const right = focused.mapToItem(win.contentItem, focused.width, focused.height)
            verify(right.x <= win.width + 1 && right.y <= win.height + 1, description + ": " + focused.objectName + " fits the window")
            ++controls
        }
        verify(controls >= 9, description + ": " + controls + " formatting controls take the focus")
        tryCompare(body, "activeFocus", true)
        verify(!Qt.colorEqual(frame.border.color, focusColor), description + ": focus leaves the title")
        verify(body.height > title.height, description + ": the formatting bar leaves the source the work area")
    }

    function test_draftWorkspace_data() {
        return [{tag: "default width", width: 0}, {tag: "720 px with a larger font", width: 720},
                {tag: "720 x 600 px with a larger font", width: 720, height: shortHeight}]
    }

    function test_draftWorkspace(data) {
        resetFixture("Original Markdown")
        connectAtWidth(data.width, data.height)
        openFixtureNotebook()
        expectWidth(data.width, data.tag)
        keyClick(Qt.Key_F2)
        const body = findChild(win.contentItem, "draftBody")
        tryCompare(body, "activeFocus", true)
        const state = draftAction("draftState")
        const save = draftAction("saveDraft")
        compare(state.text, "No changes to save")
        verify(!save.enabled)
        checkDraftWorkspace(data.tag)

        body.text = "Changed Markdown"
        compare(state.text, "Unsaved changes")
        verify(save.enabled)
        const title = findChild(win.contentItem, "draftTitle")
        title.text = "  "
        compare(state.text, "Unsaved changes", "an empty title comes from the body")
        verify(save.enabled)
        body.text = " "
        compare(state.text, "Write something to save")
        verify(!save.enabled)
        body.text = "Changed Markdown"
        title.text = "Known title"
        keyClick(Qt.Key_S, Qt.ControlModifier)
        compare(state.text, "Saving…")
        verify(!save.enabled)
        verify(!draftAction("cancelDraft").enabled)
        tryCompare(win, "editing", false)
        compare(fixture.storedNote().body, "Changed Markdown")

        keyClick(Qt.Key_N, Qt.ControlModifier)
        tryCompare(body, "activeFocus", true)
        compare(findChild(win.contentItem, "draftContext").text, "New note in Fixture notebook")
        compare(state.text, "Write something to save")
        verify(!save.enabled)
        const sidebarNotes = findChild(win.contentItem, "sidebarList")
        verify(!findVisibleItem(sidebarNotes, item => item instanceof Controls.ItemDelegate && item.highlighted))
        title.text = "Draft title"
        compare(state.text, "Not saved yet")
        verify(save.enabled)
        keyClick(Qt.Key_Escape)
        tryVerify(() => !!findVisibleText(dialogOverlay(win.contentItem), "Discard"))
        clickVisibleText("Discard", "text", dialogOverlay(win.contentItem))
        tryCompare(win, "editing", false)
        compare(fixture.createdNoteCount, 0)
    }

    // The formatting bar works with the mouse and the keyboard in the window, and the note saves the
    // Markdown it shows (JOPL-0046).
    function test_formatBar_data() {
        return [{tag: "default width", width: 0}, {tag: "720 px with a larger font", width: 720}]
    }

    function test_formatBar(data) {
        resetFixture("Plain words here\n\nSecond line")
        connectAtWidth(data.width)
        openFixtureNotebook()
        expectWidth(data.width, data.tag)
        keyClick(Qt.Key_F2)
        const body = findChild(win.contentItem, "draftBody")
        tryCompare(body, "activeFocus", true)
        const area = findChild(body, "markdownEditorArea")
        const bold = findChild(win.contentItem, "formatBold")
        verify(waitForPolish(win))
        verify(bold.visible && bold.width > 0, data.tag)

        area.select(area.text.indexOf("words"), area.text.indexOf("words") + 5)
        mouseClick(bold)
        compare(body.text, "Plain **words** here\n\nSecond line")
        tryCompare(area, "activeFocus", true)
        verify(bold.checked, data.tag + ": bold shows as active for the selection")

        area.cursorPosition = area.text.indexOf("Second") + 1
        keyClick(Qt.Key_8, Qt.ControlModifier | Qt.ShiftModifier)
        compare(body.text, "Plain **words** here\n\n- Second line")

        // Escape closes the link dialog without leaving the draft.
        keyClick(Qt.Key_K, Qt.ControlModifier)
        const link = findChild(findChild(win.contentItem, "formatBar"), "linkDialog")
        tryCompare(link, "opened", true)
        keyClick(Qt.Key_Escape)
        tryCompare(link, "visible", false)
        verify(win.editing, data.tag + ": Escape closed only the dialog")
        tryCompare(area, "activeFocus", true)

        keyClick(Qt.Key_S, Qt.ControlModifier)
        tryCompare(win, "editing", false)
        compare(fixture.storedNote().body, "Plain **words** here\n\n- Second line")
    }

    // JOPL-0048: Ctrl+F finds text typed since the last save. Escape closes find without leaving the
    // draft, and every find control is reachable by keyboard at the narrow, larger-font width.
    function test_findInDraft_data() {
        return [{tag: "default width", width: 0}, {tag: "720 px with a larger font", width: 720}]
    }

    function test_findInDraft(data) {
        resetFixture("Saved words here\n\nSecond line")
        connectAtWidth(data.width)
        openFixtureNotebook()
        expectWidth(data.width, data.tag)
        keyClick(Qt.Key_F2)
        const body = findChild(win.contentItem, "draftBody")
        tryCompare(body, "activeFocus", true)
        const area = findChild(body, "markdownEditorArea")
        area.cursorPosition = area.length
        for (const character of " unsaved term")
            keyClick(character)
        const draft = "Saved words here\n\nSecond line unsaved term"
        compare(body.text, draft)

        // From the title too, Ctrl+F opens find for the note text.
        findChild(win.contentItem, "draftTitle").forceActiveFocus()
        keyClick(Qt.Key_F, Qt.ControlModifier)
        const bar = findChild(body, "markdownFindBar")
        verify(bar.opened, data.tag)
        tryCompare(bar.field, "activeFocus", true)
        for (const character of "TERM")
            keyClick(character)
        compare(bar.matches.length, 1)
        compare(area.selectedText, "term")
        compare(findChild(bar, "findStatus").text, "1 of 1")
        verify(waitForPolish(win))
        const mark = findVisibleItem(area, item => item.objectName === "findMatch")
        verify(mark && mark.width > 0, data.tag + ": the match is marked")

        // Every control is in the window and in the tab order, after the field's Clear search button.
        const names = ["findPrevious", "findNext", "findCase", "findClose"]
        for (const name of names) {
            const control = findChild(bar, name)
            for (let step = 0; step < 3 && !control.activeFocus; ++step)
                keyClick(Qt.Key_Tab)
            verify(control.activeFocus, data.tag + ": Tab reaches " + name)
            const right = control.mapToItem(win.contentItem, control.width, control.height)
            verify(control.visible && control.width > 0 && right.x <= win.width && right.y <= win.height,
                   data.tag + ": " + name + " shows in the window")
        }
        keyClick(Qt.Key_Space)
        verify(!bar.opened, data.tag + ": Close find")
        tryCompare(area, "activeFocus", true)
        verify(win.editing)

        keyClick(Qt.Key_F, Qt.ControlModifier)
        tryCompare(bar.field, "activeFocus", true)
        compare(bar.field.text, "term", "the selected match is the term")
        bar.field.selectAll()
        for (const character of "absent")
            keyClick(character)
        compare(findChild(bar, "findStatus").text, "No matches")
        keyClick(Qt.Key_Escape)
        verify(!bar.opened)
        tryCompare(area, "activeFocus", true)
        verify(win.editing, data.tag + ": Escape closed only find")
        compare(body.text, draft)

        // With the focus in the note text, Escape closes find before it cancels the draft.
        keyClick(Qt.Key_F, Qt.ControlModifier)
        verify(bar.opened)
        area.forceActiveFocus()
        keyClick(Qt.Key_Escape)
        verify(!bar.opened)
        verify(win.editing)
        verify(area.canUndo, "find keeps the undo history")
        compare(body.text, draft)

        keyClick(Qt.Key_S, Qt.ControlModifier)
        tryCompare(win, "editing", false)
        compare(fixture.storedNote().body, draft)
    }

    function test_draftEditorNames() {
        resetFixture("Original Markdown")
        connectFixture()
        openFixtureNotebook()
        keyClick(Qt.Key_F2)
        const title = findChild(win.contentItem, "draftTitle")
        const body = findChild(win.contentItem, "draftBody")
        tryCompare(body, "activeFocus", true)
        compare(title.Accessible.name, "Note title")
        compare(title.Accessible.name, title.placeholderText)
        compare(body.Accessible.name, "Note text")
        // The labeled Markdown source button shows the mode, so no caption repeats the name.
        verify(!findVisibleText(findChild(win.contentItem, "draftTools"), body.Accessible.name), "no caption beside the format bar")
        compare(body.placeholderText, "Write your note…")
    }

    // A note saves without a typed title: the title comes from the start of the body, and the
    // field shows it before Save. A typed title wins.
    function test_newNoteTitleFromBody() {
        resetFixture("Original Markdown")
        connectFixture()
        openFixtureNotebook()
        const title = findChild(win.contentItem, "draftTitle")
        const body = findChild(win.contentItem, "draftBody")
        const save = draftAction("saveDraft")
        keyClick(Qt.Key_N, Qt.ControlModifier)
        tryCompare(body, "activeFocus", true)
        compare(title.placeholderText, "Note title")
        compare(title.Accessible.description, "")
        verify(!title.font.italic)

        body.text = "Groceries for **Saturday**\n\n- eggs\n- leeks"
        compare(title.placeholderText, "Groceries for Saturday")
        verify(title.font.italic, "the title from the body is in italics")
        compare(title.Accessible.name, "Note title")
        verify(title.Accessible.description.includes("Groceries for Saturday"))
        compare(draftAction("draftState").text, "Not saved yet")
        title.text = "Typed"
        compare(title.placeholderText, "Note title")
        verify(!title.font.italic)
        title.text = ""
        verify(save.enabled)
        keyClick(Qt.Key_S, Qt.ControlModifier)
        tryCompare(win, "editing", false)
        compare(fixture.createdNoteCount, 1)
        compare(win.current.title, "Groceries for Saturday")
        compare(win.current.body, "Groceries for **Saturday**\n\n- eggs\n- leeks")
        // The reader shows the first line only as the title.
        compare(win.readerBodyNote.body, "\n- eggs\n- leeks")
        compare(win.current.body, "Groceries for **Saturday**\n\n- eggs\n- leeks", "the stored body keeps the line")
    }

    function openFidelityNote() {
        resetFixture(fidelityBody, {}, [], false, fidelityTitle)
        connectFixture()
        openFixtureNotebook()
        compare(win.current.title, fidelityTitle)
        compare(win.current.body, fidelityBody)
    }

    // The editor shows formatting, shows a video as its source, and writes only the edited block
    // again (JOPL-0132).
    function test_editorKeepsVideoSource() {
        const video = ":/b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2"
        const html = "<video src=\"" + video + "\" controls></video>"
        const image = "![Desk tour](" + video + ")"
        const rest = "\r\n\r\n" + html + "\r\n\r\nWatch " + image + " first.\r\n"
        resetFixture("Intro with __emphasis__" + rest)
        connectFixture()
        openFixtureNotebook()
        keyClick(Qt.Key_F2)
        const body = findChild(win.contentItem, "draftBody")
        tryCompare(body, "activeFocus", true)
        const area = findChild(body, "markdownEditorArea")
        verify(area.text.indexOf("__") < 0, "emphasis shows formatted")
        verify(body.formatAt(area.text.indexOf(html)).source, "the video HTML shows as source")
        verify(body.formatAt(area.text.indexOf(image)).source, "the video image syntax shows as source")
        verify(!win.draftChanged)
        compare(findChild(win.contentItem, "draftState").text, "No changes to save")

        area.cursorPosition = area.text.indexOf("Intro") + 5
        keyClick(Qt.Key_Exclam)
        verify(win.draftChanged)
        keyClick(Qt.Key_S, Qt.ControlModifier)
        tryCompare(win, "editing", false)
        compare(fixture.storedNote().body, "Intro! with **emphasis**" + rest)
        compare(win.current.body, "Intro! with **emphasis**" + rest)
    }

    // JOPL-0174: joining a letter to bold text that ends in punctuation saves Markdown that the
    // reader still shows as bold, not as literal asterisks.
    function test_editorSavesEmphasisNextToPunctuation() {
        resetFixture("**(foo)** bar")
        connectFixture()
        openFixtureNotebook()
        keyClick(Qt.Key_F2)
        const body = findChild(win.contentItem, "draftBody")
        tryCompare(body, "activeFocus", true)
        const area = findChild(body, "markdownEditorArea")
        compare(area.text, "(foo) bar")

        area.cursorPosition = area.text.indexOf("bar")
        keyClick(Qt.Key_Backspace)
        compare(area.text, "(foo)bar")
        keyClick(Qt.Key_S, Qt.ControlModifier)
        tryCompare(win, "editing", false)
        compare(fixture.storedNote().body, "**(foo)**&#98;ar")

        const reader = findChild(win.contentItem, "noteBody")
        tryCompare(reader, "visible", true)
        compare(reader.getText(0, reader.length), "(foo)bar", "the reader shows no literal asterisks")
        const markdown = reader.getFormattedText(0, reader.length)
        verify(markdown.startsWith("**(foo)**"), "(foo) stays bold: " + markdown)
    }

    function test_editorFidelityCancel() {
        openFidelityNote()
        const body = findChild(win.contentItem, "draftBody")
        const overlay = dialogOverlay(win.contentItem)

        keyClick(Qt.Key_F2)
        tryCompare(body, "activeFocus", true)
        verify(!win.draftChanged)
        verify(!win.canSave)
        clickVisibleText("Cancel")
        tryCompare(win, "editing", false)
        verify(!findVisibleText(overlay, "Discard"))

        keyClick(Qt.Key_F2)
        tryCompare(body, "activeFocus", true)
        body.text = "Unsaved change"
        clickVisibleText("Cancel")
        tryVerify(() => !!findVisibleText(overlay, "Discard"))
        verify(win.editing)
        compare(body.text, "Unsaved change")
        clickVisibleText("Discard", "text", overlay)
        tryCompare(win, "editing", false)
        compare(fixture.lastWrite, {})
        compare(fixture.storedNote().title, fidelityTitle)
        compare(fixture.storedNote().body, fidelityBody)
    }

    // F2 opens a note taller than the editor at its first block, with the caret at the start, also
    // when the same note opens again after the caret went to its end (JOPL-0181).
    function test_editorOpensAtTheTop() {
        let longBody = "First paragraph"
        for (let line = 1; line <= 60; ++line)
            longBody += "\n\nLine " + line
        resetFixture(longBody)
        connectFixture()
        openFixtureNotebook()
        const body = findChild(win.contentItem, "draftBody")
        const area = body.textArea
        const flickable = area.parent.parent as Flickable
        verify(flickable)
        for (const round of ["first", "again"]) {
            keyClick(Qt.Key_F2)
            tryCompare(body, "activeFocus", true)
            verify(waitForPolish(win))
            verify(flickable.contentHeight > flickable.height, "the note is taller than the editor")
            compare(area.cursorPosition, 0, round)
            compare(flickable.contentY, 0, round)
            verify(!area.canUndo, round)
            area.cursorPosition = area.length
            tryVerify(() => flickable.contentY > 0, 1000, "the view follows the caret to the end")
            clickVisibleText("Cancel")
            tryCompare(win, "editing", false)
        }
        compare(fixture.lastWrite, {})
    }

    function test_editorFidelitySave_data() {
        return [
            {tag: "title only", field: "draftTitle", input: "  Revised title  ", write: {title: "Revised title"}},
            {tag: "body only", field: "draftBody", input: " Updated line  \n\n\tMore Markdown  \n",
                write: {body: " Updated line  \n\n\tMore Markdown  \n"}}
        ]
    }

    function test_editorFidelitySave(data) {
        openFidelityNote()
        keyClick(Qt.Key_F2)
        tryCompare(findChild(win.contentItem, "draftBody"), "activeFocus", true)
        findChild(win.contentItem, data.field).text = data.input
        keyClick(Qt.Key_S, Qt.ControlModifier)
        tryCompare(win, "editing", false)

        const writes = fixture.requests.filter(request => request.method === "PUT")
        compare(writes.map(request => request.path), ["/notes/" + noteId])
        compare(writes[0].body, data.write)
        const title = data.write.title ?? fidelityTitle
        const body = data.write.body ?? fidelityBody
        const stored = fixture.storedNote()
        compare(stored.title, title)
        compare(stored.body, body)
        compare(win.current.title, title)
        compare(win.current.body, body)
    }

    // The body field's name follows the mode. The labeled mode button shows it, so the format row
    // has no separate caption.
    function expectMode(body, raw, description) {
        compare(body.rawMode, raw, description)
        compare(body.Accessible.name, raw ? "Markdown source" : "Note text", description + ": accessible name")
        const mode = findChild(win.contentItem, "markdownModeButton")
        compare(mode.checked, raw, description + ": mode button")
        compare(mode.display, findChild(win.contentItem, "formatBar").modeLabelShown
                ? Controls.AbstractButton.TextBesideIcon : Controls.AbstractButton.IconOnly,
                description + ": the mode button shows its label while the row has room")
        const tools = findChild(win.contentItem, "draftTools")
        verify(!Array.from(tools.children).some(item => item.objectName !== "formatBar" && item.visible
                                                 && typeof item.text === "string"), description + ": no caption")
        tryCompare(raw ? findChild(body, "markdownSourceArea") : findChild(body, "markdownEditorArea"),
                   "activeFocus", true, 5000, description)
    }

    // Issue #44: switching between formatted text and raw Markdown keeps an untouched body byte for
    // byte, and the next edit opens in the last mode the writer chose. A raw edit makes the draft
    // dirty and keeps the bytes of the lines it does not change.
    function test_rawModeFidelity() {
        openFidelityNote()
        const body = findChild(win.contentItem, "draftBody")
        const source = findChild(body, "markdownSourceArea")
        const overlay = dialogOverlay(win.contentItem)
        const modeKey = () => keyClick(Qt.Key_M, Qt.ControlModifier | Qt.ShiftModifier)
        const storedMode = () => fixture.settingsValues()["Editor/mode"]

        // Two switches and Cancel: no change and no discard prompt.
        keyClick(Qt.Key_F2)
        tryCompare(body, "activeFocus", true)
        expectMode(body, false, "a new edit")
        modeKey()
        expectMode(body, true, "after one switch")
        verify(source.text.includes("\tplugin markup  \n"), "raw Markdown shows the source: " + JSON.stringify(source.text))
        modeKey()
        expectMode(body, false, "after two switches")
        compare(body.text, fidelityBody)
        verify(!win.draftChanged, "two switches are not a change")
        clickVisibleText("Cancel")
        tryCompare(win, "editing", false)
        verify(!findVisibleText(overlay, "Discard"), "Cancel after switching asks nothing")

        // Two switches and a title edit: the save writes only the title, and the body stays.
        keyClick(Qt.Key_F2)
        tryCompare(body, "activeFocus", true)
        modeKey()
        modeKey()
        expectMode(body, false, "before the title edit")
        findChild(win.contentItem, "draftTitle").text = "Revised title"
        keyClick(Qt.Key_S, Qt.ControlModifier)
        tryCompare(win, "editing", false)
        compare(fixture.lastWrite.body, undefined, "an unchanged body is not sent")
        compare(fixture.storedNote().body, fidelityBody)

        // Each switch stores the mode.
        keyClick(Qt.Key_F2)
        tryCompare(body, "activeFocus", true)
        modeKey()
        expectMode(body, true, "switched to raw Markdown")
        tryVerify(() => storedMode() === "raw", 5000, "the raw mode is stored")
        modeKey()
        expectMode(body, false, "switched back")
        tryVerify(() => storedMode() === "rich", 5000, "the formatted mode is stored")
        modeKey()
        expectMode(body, true, "switched to raw Markdown again")
        tryVerify(() => storedMode() === "raw", 5000, "the raw mode is stored again")
        clickVisibleText("Cancel")
        tryCompare(win, "editing", false)
        verify(!findVisibleText(overlay, "Discard"))

        // The next edit opens in raw Markdown. A raw edit of one line is a change, and Save writes
        // it with the other lines byte for byte.
        keyClick(Qt.Key_F2)
        tryCompare(win, "editing", true)
        expectMode(body, true, "the next edit")
        compare(body.text, fidelityBody)
        verify(!win.draftChanged, "opening in raw Markdown is not a change")
        source.cursorPosition = source.text.indexOf("Attachment]") + "Attachment".length
        keyClick(Qt.Key_S)
        const edited = fidelityBody.replace("[Attachment]", "[Attachments]")
        compare(body.text, edited)
        verify(win.draftChanged, "a raw edit is a change")
        clickVisibleText("Cancel")
        tryVerify(() => !!findVisibleText(overlay, "Discard"), 5000, "Cancel after a raw edit asks to discard")
        clickVisibleText("Cancel", "text", overlay)
        tryVerify(() => !findVisibleText(overlay, "Discard"))
        verify(win.editing)
        compare(body.text, edited)
        source.forceActiveFocus()
        keyClick(Qt.Key_S, Qt.ControlModifier)
        tryCompare(win, "editing", false)
        compare(fixture.lastWrite.body, edited)
        compare(fixture.storedNote().body, edited)
        compare(win.current.body, edited)
    }

    // Issue #44: a raw edit stays in the draft when the save fails, so the writer can save again.
    // The body has a link, whose formatted text changes while the save disables the editor.
    function test_rawEditSurvivesRejectedSave() {
        open("First line with a [link](https://example.test/)\n\nSecond line")
        keyClick(Qt.Key_F2)
        const body = findChild(win.contentItem, "draftBody")
        tryCompare(body, "activeFocus", true)
        keyClick(Qt.Key_M, Qt.ControlModifier | Qt.ShiftModifier)
        verify(body.rawMode)
        const source = findChild(body, "markdownSourceArea")
        source.cursorPosition = source.text.indexOf("Second")
        keyClick(Qt.Key_X)
        const edited = "First line with a [link](https://example.test/)\n\nxSecond line"
        compare(body.text, edited)

        fixture.setToken("other-token")
        keyClick(Qt.Key_S, Qt.ControlModifier)
        tryVerify(() => !win.pending && win.problem !== "", 5000, "the save fails")
        verify(win.editing)
        compare(body.text, edited, "the raw edit stays in the draft")
        compare(source.text, edited, "the raw edit stays on screen")
    }

    // The open note's sidebar row, which takes focus after Save.
    function expectReaderFocus(description) {
        tryVerify(() => win.activeFocusItem?.row?.note?.id === noteId, 5000,
                  description + ": focus is on " + win.activeFocusItem)
        for (let node = win.activeFocusItem; node; node = node.parent)
            verify(node.visible, description + ": the focused row is visible")
        verify(win.activeFocusItem.highlighted, description + ": the focused row is the open note")
    }

    function test_leaveEditorFocus_data() {
        return [
            {tag: "Save", change: true, leave: "save"},
            // With the sidebar hidden or narrow, Save gives the focus to the reader (JOPL-0206).
            {tag: "Save, sidebar hidden", change: true, leave: "save", hideSidebar: true},
            {tag: "Save, narrow window", change: true, leave: "save", width: 720},
            {tag: "Cancel", change: false, leave: "cancel"},
            {tag: "Discard", change: true, leave: "discard"}
        ]
    }

    function test_leaveEditorFocus(data) {
        resetFixture("Original Markdown")
        if (data.hideSidebar)
            fixture.setSetting("Layout/showSidebar", false)
        connectFixture(data.width ? {width: data.width, height: narrowHeight} : undefined)
        openFixtureNotebook()
        const body = findChild(win.contentItem, "draftBody")
        keyClick(Qt.Key_F2)
        tryCompare(body, "activeFocus", true)
        if (data.change)
            body.text = "Changed Markdown"
        if (data.leave === "save") {
            keyClick(Qt.Key_S, Qt.ControlModifier)
        } else {
            keyClick(Qt.Key_Escape)
            if (data.leave === "discard") {
                const overlay = dialogOverlay(win.contentItem)
                tryVerify(() => !!findVisibleText(overlay, "Discard"))
                clickVisibleText("Discard", "text", overlay)
            }
        }
        tryCompare(win, "editing", false)
        if (data.hideSidebar || data.width) {
            verify(!win.sidebarShown, data.tag + ": the sidebar is hidden")
            expectNoteFocus(data.tag)
        } else {
            expectReaderFocus(data.tag)
        }
    }

    // The reader of the open note, which takes focus after Save while the sidebar is hidden.
    function expectNoteFocus(description) {
        const reader = findChild(win.contentItem, "readerScroll")
        tryVerify(() => win.activeFocusItem === reader, 5000,
                  description + ": focus is on " + win.activeFocusItem)
        verify(win.shown(win.activeFocusItem), description + ": the focused reader is visible")
    }

    function test_discardDraft_data() {
        return [{tag: "Cancel button", closeWindow: false}, {tag: "window close", closeWindow: true}]
    }

    function test_discardDraft(data) {
        resetFixture("Original Markdown")
        connectFixture()
        openFixtureNotebook()
        const body = findChild(win.contentItem, "draftBody")
        keyClick(Qt.Key_F2)
        tryCompare(body, "activeFocus", true)
        body.text = "Unsaved draft"
        const overlay = dialogOverlay(win.contentItem)
        const attemptLeave = () => {
            if (data.closeWindow)
                win.close()
            else
                clickVisibleText("Cancel")
            tryVerify(() => !!findVisibleText(overlay, "Discard"))
            verify(win.visible)
            verify(win.editing)
        }

        attemptLeave()
        clickVisibleText("Cancel", "text", overlay)
        tryVerify(() => !findVisibleText(overlay, "Discard"))
        compare(body.text, "Unsaved draft")
        verify(win.editing)
        attemptLeave()
        clickVisibleText("Discard", "text", overlay)
        tryCompare(win, "editing", false)
        tryCompare(win, "visible", !data.closeWindow)
        compare(fixture.storedNote().body, "Original Markdown")
    }

    // The control that opens the service dialog: the first-run action when no library is open
    // (JOPL-0104), otherwise the toolbar action, which reads "Joplin connection" while connected.
    function connectionOpenerText() {
        if (win.firstRun)
            return "Connect to Joplin service"
        return win.serviceLibrary ? "Joplin connection" : "Connect Joplin"
    }
    // Inside a notebook or a draft, the service's connection action is in the application menu.
    function openConnectionOpener() {
        if (!win.firstRun && (win.book || win.editing)) {
            const button = findChild(win.contentItem, "appMenuButton")
            const menu = findChild(button, "appMenu")
            verify(waitForPolish(win))
            mouseClick(button)
            tryCompare(menu, "opened", true)
            const entry = Array.from({length: menu.count}, (_, index) => menu.itemAt(index))
                .find(item => item?.objectName === "appMenuConnection")
            verify(entry && entry.visible, "The application menu offers the connection")
            compare(entry.text, connectionOpenerText())
            mouseClick(entry)
            tryCompare(menu, "visible", false)
        } else {
            clickVisibleText(connectionOpenerText())
        }
    }

    function connectThroughDialog(token, initial) {
        compare(win.firstRun, initial, "Only the first connection starts from the first-run state")
        openConnectionOpener()
        const overlay = dialogOverlay(win.contentItem)
        const tokenField = () => findVisibleItem(overlay, item => item.objectName === "connectionTokenField")
        tryVerify(() => !!tokenField())
        const port = findVisibleItem(overlay, item => item instanceof Controls.SpinBox)
        verify(port)
        if (initial)
            port.value = fixture.port
        else
            verify(!port.enabled)
        compare(port.value, fixture.port)
        tokenField().text = token
        clickVisibleText("Connect", "text", overlay)
        tryVerify(() => !tokenField())
        verify(win.serviceLibrary)
        tryCompare(win, "searchState", "complete")
    }

    readonly property string unavailableProblem: "Joplin’s Web Clipper service did not answer on this port."
    readonly property string rejectedProblem: "Joplin rejected the request. Check the authorization token and try again."

    function connectionPopup() {
        for (let i = 0; i < win.contentData.length; ++i) {
            const child = win.contentData[i]
            if (child instanceof Controls.Dialog && child.title === "Connect to local Joplin")
                return child
        }
        return null
    }

    function openConnectionDialog() {
        openConnectionOpener()
        const popup = connectionPopup()
        verify(popup)
        tryCompare(popup, "opened", true)
        const overlay = dialogOverlay(win.contentItem)
        const tokenField = findVisibleItem(overlay, item => item.objectName === "connectionTokenField")
        verify(tokenField)
        const port = findVisibleItem(overlay, item => item instanceof Controls.SpinBox)
        verify(port)
        return {popup: popup, overlay: overlay, tokenField: tokenField, port: port}
    }

    function submitConnection(dialog, token, port) {
        dialog.port.value = port
        dialog.tokenField.text = token
        clickVisibleText("Connect", "text", dialog.overlay)
    }

    // A sync folder with one notebook and one note, written as Joplin's File system sync target does.
    readonly property string folderBook: "f123456789abcdef0123456789abcdef"
    readonly property string folderNote: "e123456789abcdef0123456789abcdef"

    function syncItem(title, body, props) {
        const lines = [title, ""]
        if (body)
            lines.push(body, "")
        for (const key of Object.keys(props))
            lines.push(key + ": " + props[key])
        return lines.join("\n")
    }

    // Opens a window on a configured sync folder, as Faristol does at start.
    function openFolderWindow() {
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"}))
        fixture.writeSyncFile(path, folderBook + ".md", syncItem("Field notes", "", {
            id: folderBook, parent_id: "", created_time: "2026-11-01T09:00:00.000Z",
            updated_time: "2026-11-01T09:00:00.000Z", deleted_time: 0, encryption_applied: 0, type_: 2
        }))
        fixture.writeSyncFile(path, folderNote + ".md", syncItem("Trail log", "Folder body", {
            id: folderNote, parent_id: folderBook, created_time: "2026-11-01T09:00:00.000Z",
            updated_time: "2026-11-02T09:00:00.000Z", is_conflict: 0, is_todo: 0, markup_language: 1,
            encryption_applied: 0, deleted_time: 0, type_: 1
        }))
        fixture.setSetting("Connection/syncFolder", path)
        win = faristol.createObject(test)
        verify(win)
        tryVerify(() => win.librarySource === LibrarySource.Folder && win.notes.count === 1, 5000, "The sync folder library loads")
        return path
    }

    // The library source that was open before the connection attempt is still the one shown.
    // None is the first-run state (JOPL-0104); Folder is the sync folder library (JOPL-0098).
    function verifyLibrarySource(source) {
        verify(!win.serviceLibrary)
        compare(win.librarySource, source)
        compare(win.firstRun, source === LibrarySource.None)
        compare(findChild(win.contentItem, "firstRun").visible, source === LibrarySource.None, "First-run state visibility")
        verify(!findVisibleText(win.contentItem, "Sample library"), "No sample library")
        if (source === LibrarySource.None) {
            compare(win.books.count, 0)
            compare(win.notes.count, 0)
        } else {
            compare(win.sourceName, "Sync folder")
            compare(win.books.rows().map(row => row.id), [folderBook])
            compare(win.notes.rows().map(row => row.id), [folderNote])
            verify(!win.books.rows().some(row => row.id === folderId), "No service notebook")
        }
    }

    function waitForDialogProblem(dialog, problem, source = LibrarySource.None) {
        tryVerify(() => !win.pending && !!findVisibleText(dialog.overlay, problem), 10000, problem)
        verify(dialog.popup.opened)
        verifyLibrarySource(source)
        compare(win.problem, "")
    }

    function closeConnectionDialog(dialog, escape) {
        if (escape) {
            dialog.tokenField.forceActiveFocus()
            keyClick(Qt.Key_Escape)
        } else {
            clickVisibleText("Cancel", "text", dialog.overlay)
        }
        tryCompare(dialog.popup, "visible", false)
    }

    function test_connectDialogFailureAndRetry_data() {
        return [
            {tag: "unavailable service", token: "fixture", closedPort: true, problem: unavailableProblem},
            {tag: "rejected token", token: "rejected", closedPort: false, problem: rejectedProblem}
        ]
    }

    function test_connectDialogFailureAndRetry(data) {
        resetFixture("Original Markdown")
        win = faristol.createObject(test)
        verify(win)
        const dialog = openConnectionDialog()
        submitConnection(dialog, data.token, data.closedPort ? fixture.closedPort : fixture.port)
        waitForDialogProblem(dialog, data.problem)
        verify(dialog.tokenField.visible)
        compare(dialog.tokenField.text, data.token)

        submitConnection(dialog, "fixture", fixture.port)
        tryCompare(dialog.popup, "visible", false)
        verify(win.serviceLibrary)
        compare(win.connectedPort, fixture.port)
        compare(win.problem, "")
        tryCompare(win, "searchState", "complete")
        verify(!!win.books.rows().find(book => book.id === folderId))
    }

    function test_closingConnectDialogClearsTokenAndProblem_data() {
        return [{tag: "cancel", escape: false}, {tag: "escape", escape: true}]
    }

    function test_closingConnectDialogClearsTokenAndProblem(data) {
        resetFixture("Original Markdown")
        win = faristol.createObject(test)
        verify(win)
        let dialog = openConnectionDialog()
        submitConnection(dialog, "rejected", fixture.port)
        waitForDialogProblem(dialog, rejectedProblem)
        compare(dialog.tokenField.text, "rejected")

        closeConnectionDialog(dialog, data.escape)
        compare(dialog.tokenField.text, "")
        verifyLibrarySource(LibrarySource.None)

        dialog = openConnectionDialog()
        compare(dialog.tokenField.text, "")
        verify(!findVisibleText(dialog.overlay, rejectedProblem))
        verifyLibrarySource(LibrarySource.None)
    }

    function test_failedConnectionKeepsTheSyncFolder_data() {
        return [
            {tag: "unavailable service, cancel", token: "fixture", closedPort: true, problem: unavailableProblem, escape: false},
            {tag: "rejected token, escape", token: "rejected", closedPort: false, problem: rejectedProblem, escape: true}
        ]
    }

    // A failed or cancelled connection leaves the sync folder library open (JOPL-0098).
    function test_failedConnectionKeepsTheSyncFolder(data) {
        resetFixture("Original Markdown")
        const path = openFolderWindow()
        verifyLibrarySource(LibrarySource.Folder)
        const dialog = openConnectionDialog()
        submitConnection(dialog, data.token, data.closedPort ? fixture.closedPort : fixture.port)
        waitForDialogProblem(dialog, data.problem, LibrarySource.Folder)

        closeConnectionDialog(dialog, data.escape)
        verifyLibrarySource(LibrarySource.Folder)
        compare(win.problem, "")
        compare(fixture.settingsValues()["Connection/syncFolder"], path)
    }

    function test_recoverDraftAfterRejectedSave() {
        resetFixture("Original Markdown")
        win = faristol.createObject(test)
        verify(win)
        connectThroughDialog("fixture", true)
        openFixtureNotebook()
        keyClick(Qt.Key_F2)
        const body = findChild(win.contentItem, "draftBody")
        tryCompare(body, "activeFocus", true)
        body.text = "Recover this draft"

        fixture.setToken("corrected-token")
        keyClick(Qt.Key_S, Qt.ControlModifier)
        tryVerify(() => !win.pending && /rejected.*token/i.test(win.problem))
        verify(win.editing)
        verify(!findChild(win.contentItem, "confirmation").visible, "A failed save is not confirmed")
        compare(win.confirmation, "")
        compare(body.text, "Recover this draft")
        compare(fixture.storedNote().body, "Original Markdown")

        connectThroughDialog("corrected-token", false)
        verify(win.editing)
        compare(win.current.id, noteId)
        compare(win.book.id, folderId)
        compare(body.text, "Recover this draft")
        keyClick(Qt.Key_S, Qt.ControlModifier)
        tryCompare(win, "editing", false)
        expectConfirmation("Saved")
        compare(win.current.id, noteId)
        compare(win.current.body, "Recover this draft")
        expectConfirmationHides()
        const writes = fixture.requests.filter(request => request.method === "PUT")
        compare(writes.map(request => request.path), ["/notes/" + noteId])
    }

    function test_apiUpdateSettlesBeforeDesktopSave() {
        open("Original Markdown")
        const original = win.current
        const body = findChild(win.contentItem, "draftBody")
        win.edit(false)
        tryCompare(win, "editing", true)
        body.text = "My desktop draft"

        const path = "/notes/" + noteId
        const reads = () => fixture.requests.filter(request => request.method === "GET" && request.path === path).length
        const writes = () => fixture.requests.filter(request => request.method === "PUT" && request.path === path).length
        const priorReads = reads()
        const accepted = fixture.queueApiNoteUpdate(win.viewLibrary, original, {title: "API title"})
        fixture.holdNoteDetails(noteId)
        let stale
        try {
            win.save()
            stale = fixture.queueApiNoteUpdate(win.viewLibrary, original, {title: "Stale API title"})
            tryCompare(win, "pending", true)
            tryVerify(() => reads() === priorReads + 1)
            compare(writes(), 0)
            fixture.releaseNoteDetails(false)
            fixture.holdNoteDetails(noteId)
            tryVerify(() => reads() === priorReads + 2)
            compare(writes(), 1)
            compare(fixture.apiNoteResult(accepted).status, undefined)
            compare(fixture.apiNoteResult(stale).status, undefined)
            verify(win.pending)
        } finally {
            fixture.releaseNoteDetails(false)
        }

        tryVerify(() => !win.pending && win.saveConflicted)
        tryVerify(() => fixture.apiNoteResult(stale).status === "StaleRevision")
        const confirmed = fixture.apiNoteResult(accepted)
        compare(confirmed.id, accepted)
        compare(confirmed.status, "Confirmed")
        compare(confirmed.note.title, "API title")
        verify(/^"[a-f0-9]{64}"$/.test(confirmed.etag))
        compare(fixture.apiNoteResult(stale).id, stale)
        compare(writes(), 1)
        compare(fixture.storedNote().title, "API title")
        compare(win.notes.get(noteId).title, "API title")
        compare(body.text, "My desktop draft")
        win.reloadNote()
        tryVerify(() => !win.pending && !!win.reloadedDraft)
        compare(win.current.title, "API title")
        win.reapplyDraft()
        compare(body.text, "My desktop draft")
        const title = findChild(win.contentItem, "draftTitle")
        compare(title.text, original.title)
        title.text = confirmed.note.title
        win.save()
        tryVerify(() => !win.pending && !win.editing)
        compare(fixture.storedNote().title, "API title")
        compare(fixture.storedNote().body, "My desktop draft")
    }

    function test_apiUpdateChecksFreshStateAndRequiresReadback() {
        open("Original Markdown")
        const original = win.current
        const stale = fixture.queueApiNoteUpdate(win.viewLibrary, original, {body: "Stale API draft"})
        fixture.editStoredNote({body: "Written independently in Joplin"})
        tryVerify(() => fixture.apiNoteResult(stale).status === "StaleRevision")
        compare(fixture.requests.filter(request => request.method === "PUT").length, 0)
        compare(fixture.storedNote().body, "Written independently in Joplin")

        // Model a successful-looking PUT response without a persisted write.
        const current = Object.assign({}, original, {body: fixture.storedNote().body, updated_time: fixture.storedNote().updated_time})
        fixture.setWriteReply("", false)
        const lost = fixture.queueApiNoteUpdate(win.viewLibrary, current, {title: "Unconfirmed title"})
        tryVerify(() => fixture.apiNoteResult(lost).status === "WriteUnconfirmed")
        compare(fixture.requests.filter(request => request.method === "PUT").length, 1)
        compare(fixture.apiNoteResult(lost).etag, "")
        compare(win.notes.get(noteId).title, original.title)
        compare(fixture.storedNote().body, "Written independently in Joplin")
    }

    // A save that finds a newer version offers Reload, keeps the draft and writes nothing (JOPL-0136).
    function test_reloadAfterSaveConflict() {
        resetFixture("Original Markdown")
        connectFixture()
        openFixtureNotebook()
        keyClick(Qt.Key_F2)
        const body = findChild(win.contentItem, "draftBody")
        tryCompare(body, "activeFocus", true)
        body.text = "My draft"

        fixture.editStoredNote({body: "Changed in Joplin"})
        keyClick(Qt.Key_S, Qt.ControlModifier)
        tryVerify(() => !win.pending && /changed in Joplin.*Reload/i.test(win.problem))
        verify(win.editing)
        compare(body.text, "My draft")
        compare(fixture.storedNote().body, "Changed in Joplin")

        clickVisibleText("Reload")
        tryVerify(() => !win.pending && body.text === "Changed in Joplin")
        verify(win.editing)
        compare(win.problem, "")
        compare(win.current.body, "Changed in Joplin")
        compare(win.current.updated_time, detailTime + 1)
        compare(win.draftChanged, false)
        verify(findChild(win.contentItem, "reloadedDraftNotice").visible)

        fixture.clipboard = "clipboard before copy"
        clickVisibleText("Copy draft")
        tryCompare(fixture, "clipboard", "My draft")
        compare(fixture.requests.filter(request => request.method === "PUT").length, 0, "No write before the next save")

        clickVisibleText("Reapply draft")
        compare(body.text, "My draft")
        verify(!findChild(win.contentItem, "reloadedDraftNotice").visible)
        compare(fixture.requests.filter(request => request.method === "PUT").length, 0, "Reapplying does not save")

        keyClick(Qt.Key_S, Qt.ControlModifier)
        tryCompare(win, "editing", false)
        compare(win.current.body, "My draft")
        compare(fixture.storedNote().body, "My draft")
        compare(fixture.requests.filter(request => request.method === "PUT").length, 1)
    }

    function syncService() {
        tryCompare(lib, "canSync", true)
        synced.clear()
        lib.sync()
        tryCompare(synced, "count", 1)
        return synced.signalArguments[0][0]
    }
    readonly property string plansId: "33333333333333333333333333333333"
    readonly property string secondId: "44444444444444444444444444444444"
    // Opens the fixture notebook, with a second note, on the note `id`.
    function openForSync(id) {
        failOnWarning(/TypeError|ReferenceError/)
        resetFixture("Original Markdown")
        fixture.setNotebookList([{id: folderId, title: "Fixture notebook", parent_id: ""}, {id: plansId, title: "Plans", parent_id: ""}])
        fixture.setSecondNote({
            id: secondId, parent_id: folderId, title: "Second note", body: "Second body", updated_time: detailTime + 1,
            markup_language: 1, encryption_applied: 0, is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        })
        connectFixture()
        tryCompare(lib, "canSync", true)
        win.openNoteInNotebook(win.notes.get(id))
        tryVerify(() => !win.pending && win.current?.id === id)
    }
    function removeStoredNote() {
        fixture.listStoredNote(false)
        fixture.setDetailReply(noteId, 404, '{"error":"Note not found"}')
    }

    function test_syncUpdatesTheOpenNote() {
        openForSync(noteId)
        const banner = findChild(win.contentItem, "problemBanner")
        const body = findChild(win.contentItem, "draftBody")
        fixture.editStoredNote({title: "Changed title", body: "Changed in Joplin", parent_id: plansId})
        compare(syncService(), "")
        tryVerify(() => win.current?.body === "Changed in Joplin")
        compare(win.current.title, "Changed title")
        compare(win.book.id, plansId)

        // The note changed, but it cannot be read. The next sync reads it again.
        fixture.setDetailReply(noteId, 500, "{}")
        fixture.editStoredNote({title: "Changed later"})
        compare(syncService(), "")
        tryVerify(() => banner.visible)
        fixture.clearDetailReplies()
        compare(syncService(), "")
        tryVerify(() => win.current.title === "Changed later" && !banner.visible)

        win.edit(false)
        body.text = "My draft"
        const version = win.current
        fixture.editStoredNote({body: "Changed again"})
        compare(syncService(), "")
        tryVerify(() => win.saveConflicted)
        compare(win.current, version)
        win.save()
        tryVerify(() => !win.pending && /changed in Joplin/.test(win.problem), 5000, win.problem)
        removeStoredNote()
        compare(syncService(), "")
        tryVerify(() => win.draftNoteRemoved)
        verify(win.editing)
        compare(body.text, "My draft")
        compare(fixture.requests.filter(request => request.method === "PUT").length, 0, "Save writes nothing")
        win.discardDraft()
        tryVerify(() => !win.current)
        compare(banner.text, "“Changed later” was removed outside Faristol, so the note closed.")
    }

    // The reply to an open can be older than the change that a sync reports meanwhile.
    function test_syncDuringAnOpen() {
        openForSync(secondId)
        fixture.holdNoteDetails(noteId)
        win.openNoteInNotebook(win.notes.get(noteId))
        tryCompare(fixture, "heldDetailCount", 1)
        fixture.editStoredNote({title: "Changed title", body: "Changed in Joplin"})
        compare(syncService(), "")
        verify(win.pending && !win.current)
        fixture.releaseNoteDetails(false)
        tryVerify(() => win.current?.body === "Changed in Joplin")
        compare(win.current.title, "Changed title")
        compare(win.notes.get(noteId).title, "Changed title")
        compare(win.problem, "")
    }

    function visibleArtwork(title) {
        let jacket
        tryVerify(() => {
            if (win.onShelf) {
                const shelf = findChild(win.contentItem, "shelf")
                const card = findVisibleItem(shelf, item =>
                    item.artwork && item.modelData && item.Accessible.name === title)
                jacket = card ? findVisibleItem(card, item => item instanceof Faristol.Jacket) : null
            } else {
                const heading = findChild(win.contentItem, "sidebarTitle")
                const banner = findChild(win.contentItem, "sidebarJacket")
                jacket = heading?.Accessible.name === title && banner?.visible ? banner : null
            }
            return !!jacket
        }, 5000, title)
        return [jacket.motif, String(jacket.paper), String(jacket.ink), String(jacket.spot)]
    }

    function test_notebookArtworkFollowsId() {
        const title = "Fixture notebook"
        const renamed = "Zebra notebook"
        resetFixture("Notebook content")
        connectFixture()

        compare(win.books.at(0).id, folderId)
        const artwork = visibleArtwork(title)
        verify(artwork[0] !== visibleArtwork("Unused notebook")[0])
        clickVisibleText(title)
        tryCompare(win, "pending", false)
        compare(win.book.id, folderId)
        verify(!win.onShelf)
        compare(visibleArtwork(title), artwork)

        fixture.renameNotebook(renamed)
        service.connectLibrary("fixture", fixture.port)
        tryVerify(() => win.onShelf && win.books.at(1)?.title === renamed)
        compare(win.books.at(1).id, folderId)
        compare(visibleArtwork(renamed), artwork)
        clickVisibleText(renamed)
        tryCompare(win, "pending", false)
        compare(win.book.id, folderId)
        verify(!win.onShelf)
        compare(visibleArtwork(renamed), artwork)
    }

    function test_searchSwatchMatchesNotebookArtwork() {
        const title = "Fixture notebook"
        resetFixture("Swatch passage okapi")
        connectFixture()
        tryCompare(win, "searchState", "complete")

        const shelfArtwork = visibleArtwork(title)
        clickVisibleText(title)
        tryCompare(win, "pending", false)
        compare(win.book.id, folderId)
        verify(!win.onShelf)
        const sidebarArtwork = visibleArtwork(title)
        compare(sidebarArtwork, shelfArtwork)

        keyClick(Qt.Key_K, Qt.ControlModifier)
        const field = findChild(win.contentItem, "searchField")
        tryCompare(field, "activeFocus", true)
        field.text = "okapi"
        tryCompare(win, "query", "okapi")
        compare(win.searchResults.notes.map(result => result.id), [noteId])
        keyClick(Qt.Key_Down)
        tryVerify(() => win.selectedSearchResult?.id === noteId)
        tryVerify(() => win.previewBook?.id === folderId)

        const swatch = findChild(win.contentItem, "searchPreviewSwatch")
        verify(swatch)
        tryVerify(() => swatch.visible)
        compare([swatch.motif, String(swatch.paper), String(swatch.ink), String(swatch.spot)], shelfArtwork)
    }

    function test_notebookArtworkSurvivesMove() {
        const archiveId = "33333333333333333333333333333333"
        const label = "🦊 Fixture notebook"
        resetFixture("Notebook content")
        fixture.setNotebookList([
            {id: folderId, title: "Fixture notebook", parent_id: "", icon: '{"emoji":"🦊"}', deleted_time: 0},
            {id: archiveId, title: "Archive", parent_id: "", icon: "", deleted_time: 0}
        ])
        connectFixture()

        compare(win.emoji(win.byId.get(folderId)), "🦊")
        const artwork = visibleArtwork(label)
        verify(artwork[0] !== visibleArtwork("Archive")[0])

        verify(fixture.moveNotebook(folderId, archiveId))
        service.connectLibrary("fixture", fixture.port)
        tryVerify(() => win.byId.get(folderId)?.parent_id === archiveId)
        compare(win.emoji(win.byId.get(folderId)), "🦊")
        clickVisibleText("Archive")
        tryCompare(win, "pending", false)
        compare(win.book.id, archiveId)
        compare(visibleArtwork(label), artwork)
        clickVisibleText(label)
        tryVerify(() => !win.pending && win.current?.id === noteId)
        compare(win.book.id, folderId)
        compare(win.book.parent_id, archiveId)
        verify(!win.onShelf)
        compare(visibleArtwork(label), artwork)
    }

    // The service library follows the stored sort orders (JOPL-0135) with the notebook and note
    // times the service lists (JOPL-0156). Each time order differs from the title order.
    function test_serviceLibraryFollowsTheSortOrder() {
        const archiveId = "33333333333333333333333333333333"
        const newerId = "44444444444444444444444444444444"
        fixture.reset({
            id: noteId, parent_id: folderId, title: "Known title", body: "Older body",
            created_time: detailTime - 1000, updated_time: detailTime, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        }, {}, [], false)
        fixture.setNotebookList([
            {id: folderId, title: "Fixture notebook", parent_id: "", icon: "", deleted_time: 0,
             created_time: detailTime - 3000, updated_time: detailTime - 1000},
            {id: archiveId, title: "Archive", parent_id: "", icon: "", deleted_time: 0,
             created_time: detailTime - 2000, updated_time: detailTime - 2000}
        ])
        fixture.setSecondNote({
            id: newerId, parent_id: folderId, title: "Aardvark notes", body: "Newer body",
            created_time: detailTime - 2000, updated_time: detailTime + 1, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        })
        fixture.setSetting("Shelf/notebookOrder", "title-desc")
        fixture.setSetting("Shelf/noteOrder", "updated-asc")
        connectFixture()
        tryCompare(win, "pending", false)
        compare(win.subbooks(null).map(book => book.id), [folderId, archiveId])
        const notebook = win.byId.get(folderId)
        compare(win.children(notebook).map(note => note.id), [noteId, newerId])
        win.setSortPreference("noteOrder", "updated-desc")
        compare(win.children(notebook).map(note => note.id), [newerId, noteId])
        win.setSortPreference("noteOrder", "title-desc")
        compare(win.children(notebook).map(note => note.id), [noteId, newerId])
        win.setSortPreference("noteOrder", "title-asc")
        compare(win.children(notebook).map(note => note.id), [newerId, noteId])
        win.setSortPreference("noteOrder", "created-desc")
        compare(win.children(notebook).map(note => note.id), [noteId, newerId], "Note creation time")
        win.setSortPreference("noteOrder", "created-asc")
        compare(win.children(notebook).map(note => note.id), [newerId, noteId], "Note creation time")
        win.setSortPreference("notebookOrder", "title-asc")
        compare(win.subbooks(null).map(book => book.id), [archiveId, folderId])
        win.setSortPreference("notebookOrder", "updated-desc")
        compare(win.subbooks(null).map(book => book.id), [folderId, archiveId], "Notebook update time")
        win.setSortPreference("notebookOrder", "updated-asc")
        compare(win.subbooks(null).map(book => book.id), [archiveId, folderId], "Notebook update time")
        win.setSortPreference("notebookOrder", "created-asc")
        compare(win.subbooks(null).map(book => book.id), [folderId, archiveId], "Notebook creation time")
        win.setSortPreference("notebookOrder", "created-desc")
        compare(win.subbooks(null).map(book => book.id), [archiveId, folderId], "Notebook creation time")
    }

    function test_resumeUsesLastReadNote() {
        const newerId = "44444444444444444444444444444444"
        const olderBody = "Text of the older note"
        resetFixture(olderBody)
        fixture.setSecondNote({
            id: newerId, parent_id: folderId, title: "Newer note", body: "Text of the newer note",
            updated_time: detailTime + 1, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        })
        connectFixture()

        compare(win.notes.rows().map(note => note.id), [newerId, noteId])
        compare(win.resumeNote, null)
        verify(!findVisibleItem(win.contentItem, item => item.resumeLabel !== undefined))

        clickVisibleText("Fixture notebook")
        tryVerify(() => !win.pending && win.current?.id === newerId)
        clickVisibleText("Known title")
        tryVerify(() => !win.pending && win.current?.id === noteId)
        clickVisibleText("Library")
        tryCompare(win, "onShelf", true)
        clickVisibleText("Resume · Known title", "resumeLabel")
        tryVerify(() => !win.pending && win.current?.id === noteId)
        compare(win.book.id, folderId)
        compare(win.current.body, olderBody)
    }

    // JOPL-0188: Resume survives a restart, separately for the sync folder and the Joplin service.
    // The folder also holds a note with the service note's ID, so a note read in one library never
    // shows Resume in the other. A stored ID whose note is gone shows no Resume.
    function test_resumeSurvivesRestartPerLibrary() {
        resetFixture("Service body")
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"}))
        fixture.writeSyncFile(path, folderBook + ".md", syncItem("Field notes", "", {
            id: folderBook, parent_id: "", created_time: "2026-11-01T09:00:00.000Z",
            updated_time: "2026-11-01T09:00:00.000Z", deleted_time: 0, encryption_applied: 0, type_: 2
        }))
        for (const [id, title] of [[folderNote, "Trail log"], [noteId, "Same ID"]]) {
            fixture.writeSyncFile(path, id + ".md", syncItem(title, "Folder body", {
                id: id, parent_id: folderBook, created_time: "2026-11-01T09:00:00.000Z",
                updated_time: "2026-11-02T09:00:00.000Z", is_conflict: 0, is_todo: 0, markup_language: 1,
                encryption_applied: 0, deleted_time: 0, type_: 1
            }))
        }
        fixture.setSetting("Connection/syncFolder", path)
        // A restart: a new window on the same disposable settings opens the stored folder.
        const restart = () => {
            if (win) {
                const old = win
                win = null
                old.destroy()
                wait(0)
            }
            win = faristol.createObject(test)
            verify(win)
            tryVerify(() => win.librarySource === LibrarySource.Folder && win.notes.count === 2, 5000, "The sync folder library loads")
        }
        const connect = () => {
            service.connectLibrary("fixture", fixture.port)
            tryVerify(() => win.serviceLibrary && !win.pending, 5000, "The service library loads")
        }
        const read = id => {
            win.openNoteInNotebook(win.notes.rows().find(note => note.id === id))
            tryVerify(() => !win.pending && win.current?.id === id, 5000, "Reads " + id)
        }
        const storedResume = () => {
            const stored = fixture.settingsValues()
            return Object.keys(stored).filter(key => key.startsWith("Resume/")).sort().map(key => ({key: key, id: stored[key]}))
        }

        restart()
        compare(win.resumeNote, null, "Nothing read yet")
        read(folderNote)
        restart()
        compare(win.resumeNote?.id, folderNote, "Folder Resume after a restart")

        connect()
        compare(win.resumeNote, null, "The folder's note is not the service's Resume")
        read(noteId)
        restart()
        compare(win.resumeNote?.id, folderNote, "The service's note is not the folder's Resume")
        connect()
        compare(win.resumeNote?.id, noteId, "Service Resume after a restart")

        // One note ID per library, and nothing else, is stored.
        const resume = storedResume()
        compare(resume.length, 2)
        compare(resume.map(entry => entry.id).sort(), [folderNote, noteId].sort())

        // A stored note that is gone is ignored.
        const serviceKey = resume.find(entry => entry.key.includes("service")).key
        fixture.setSetting(serviceKey, "99999999999999999999999999999999")
        restart()
        compare(win.resumeNote?.id, folderNote)
        connect()
        compare(win.resumeNote, null, "A missing note shows no Resume")
        compare(win.lastReadId, "")
        verify(!findVisibleItem(win.contentItem, item => item.resumeLabel !== undefined))
    }

    function test_noteOpenRetry() {
        const body = "Recovered fixture content"
        resetFixture(body, {}, [], true)
        connectFixture()
        clickVisibleText("Fixture notebook")

        const retry = findChild(win.contentItem, "noteOpenRetry")
        tryCompare(retry, "activeFocus", true)
        verify(findVisibleText(retry.parent, "Known title"))
        verify(!findVisibleText(retry.parent, "Empty notebook"))
        verify(!findVisibleText(retry.parent, "Write the first note"))

        resetFixture(body)
        keyClick(Qt.Key_Space)
        tryCompare(retry, "visible", false)
        tryVerify(() => !!findChild(win.contentItem, "noteBody")?.visible)
        const reader = findChild(win.contentItem, "noteBody")
        reader.selectAll()
        compare(reader.selectedText, body)

        clickVisibleText("Library")
        tryCompare(win, "onShelf", true)
        resetFixture(body, {}, [], true)
        clickVisibleText("Fixture notebook")
        tryCompare(retry, "visible", true)
        clickVisibleText("Library")
        tryCompare(win, "onShelf", true)
        verify(!retry.visible)
        verify(!win.noteOpenFailed)

        clickVisibleText("Unused notebook")
        verify(findVisibleText(retry.parent, "Empty notebook"))
        clickVisibleText("Write the first note")
        tryCompare(findChild(win.contentItem, "draftTitle"), "visible", true)
    }

    function test_openMovedNote_data() {
        const unlistedId = "55555555555555555555555555555555"
        return [
            {tag: "cached notebook", id: "33333333333333333333333333333333", cached: true, title: "Unused notebook"},
            {tag: "uncached notebook", id: unlistedId, cached: false, title: "Moved notebook"},
            {tag: "unresolved notebook", id: unlistedId, cached: false, title: ""}
        ]
    }

    function test_openMovedNote(data) {
        const body = "Moved note body"
        resetFixture(body)
        connectFixture()
        tryCompare(win, "searchState", "complete")
        compare(win.byId.has(data.id), data.cached)
        compare(win.notes.rows().find(note => note.id === noteId).parent_id, folderId)

        resetFixture(body, {parent_id: data.id})
        if (!data.cached && data.title)
            fixture.setUnlistedNotebook(data.id, data.title)

        findChild(win.contentItem, "searchField").text = "Known title"
        clickVisibleText("Open note")
        tryCompare(win, "pending", false)

        compare(win.current.id, noteId)
        compare(win.notes.rows().find(note => note.id === noteId).parent_id, data.id)
        const lookedUp = fixture.requests.some(request =>
            request.method === "GET" && request.path === "/folders/" + data.id)
        compare(lookedUp, !data.cached)
        if (data.title) {
            compare(win.book.id, data.id)
            compare(win.book.title, data.title)
            compare(win.problem, "")
        } else {
            compare(win.book, null)
            verify(!!win.problem)
        }
    }

    // JOPL-0213: the service searches the notes as they are now, so a note that moved after the
    // library listed it shows under its new notebook, which the window looks up when needed.
    function test_searchMovedNote_data() {
        return [
            {tag: "listed notebook", id: "33333333333333333333333333333333", title: "Unused notebook"},
            {tag: "unlisted notebook", id: "55555555555555555555555555555555", title: "Moved notebook"}
        ]
    }

    function test_searchMovedNote(data) {
        const body = "relocated passage okapi"
        resetFixture(body, {parent_id: data.id})
        if (data.title !== "Unused notebook")
            fixture.setUnlistedNotebook(data.id, data.title)
        connectFixture()
        tryCompare(win, "searchState", "complete")

        findChild(win.contentItem, "searchField").text = "okapi"
        tryCompare(win, "query", "okapi")
        tryVerify(() => win.searchResults.notes.length === 1)
        compare(win.searchResults.notes[0].id, noteId)
        compare(win.searchResults.notes[0].notebookId, data.id)
        tryVerify(() => win.byId.get(data.id)?.title === data.title)
        compare(win.books.rows().filter(book => book.id === data.id).length, 1)
        tryVerify(() => win.searchResults.notes[0]?.path.includes(data.title), 5000, "The result shows its notebook")
    }

    // JOPL-0213: a note deleted after the library listed it is not a search result.
    function test_searchDeletedNote() {
        const deletedId = "44444444444444444444444444444444"
        resetFixture("kept passage okapi")
        fixture.setSecondNote({
            id: deletedId, parent_id: folderId, title: "Deleted okapi", body: "gone passage okapi",
            updated_time: detailTime, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        })
        fixture.setDetailReply(deletedId, 404, '{"error":"Note not found"}')
        connectFixture()
        tryCompare(win, "searchState", "complete")

        findChild(win.contentItem, "searchField").text = "okapi"
        tryCompare(win, "query", "okapi")
        compare(win.searchResults.notes.map(result => result.id), [noteId])
        compare(findChild(win.contentItem, "searchLoadMessage").visible, false)
    }

    function test_serviceSearchFailure_data() {
        return [
            {tag: "transient", status: 503, body: '{"error":"Temporary fixture failure"}'},
            {tag: "malformed", status: 200, body: "{"}
        ]
    }

    // JOPL-0213: a failed search on the service shows the warning with Retry, which runs it again.
    function test_serviceSearchFailure(data) {
        resetFixture("unreachable passage okapi")
        connectFixture()
        tryCompare(win, "searchState", "complete")
        fixture.setSearchReply(data.status, data.body)

        findChild(win.contentItem, "searchField").text = "okapi"
        tryCompare(win, "query", "okapi")
        tryCompare(win, "searchState", "failed")
        tryCompare(findChild(win.contentItem, "searchLoadMessage"), "visible", true)
        compare(win.searchResults.notes.length, 0)

        fixture.clearDetailReplies()
        win.retrySearch()
        tryCompare(win, "searchState", "complete")
        tryVerify(() => win.searchResults.notes.map(result => result.id).join() === noteId)
        compare(findChild(win.contentItem, "searchLoadMessage").visible, false)
        // The service returns the bodies of the results it found.
        verify(fixture.requests.filter(request => request.path === "/search").every(request => request.fields.split(",").includes("body")))
    }

    function test_bodySearchAfterOpen_data() {
        return [
            {tag: "transient detail failure", forbidden: true, overrides: {}, matches: [noteId]},
            {tag: "confirmed lock", forbidden: false, overrides: {is_locked: 1}, matches: []}
        ]
    }

    function test_bodySearchAfterOpen(data) {
        const body = "late passage zebrafish"
        resetFixture(body)
        connectFixture()
        tryCompare(win, "searchState", "complete")

        const searchField = findChild(win.contentItem, "searchField")
        searchField.text = "zebrafish"
        tryCompare(win, "query", "zebrafish")
        compare(win.searchResults.notes.map(result => result.id), [noteId])
        win.closeSearch()

        resetFixture(body, data.overrides, [], data.forbidden)
        openFixtureNotebook()
        compare(win.noteOpenFailed, data.forbidden)
        if (data.forbidden)
            resetFixture(body)

        win.home()
        searchField.text = "zebrafish"
        tryCompare(win, "query", "zebrafish")
        compare(win.searchState, "complete")
        // The opened note reaches the search index on its worker thread (JOPL-0209).
        tryVerify(() => win.searchResults.notes.map(result => result.id).join() === data.matches.join())
    }

    function test_invalid_data() {
        const cases = [{tag: "wrong ID", field: "id", value: folderId}]
        const fields = {
            id: 1, parent_id: 1, title: false, body: {}, updated_time: "1711972800000",
            markup_language: "1", encryption_applied: false, is_locked: "0", deleted_time: 0.1, share_id: 1
        }
        for (const field in fields) {
            cases.push({tag: "missing " + field, field: field, missing: true})
            cases.push({tag: "wrong type " + field, field: field, value: fields[field]})
        }
        return cases
    }

    function test_invalid(data) {
        const overrides = data.missing ? {} : {[data.field]: data.value}
        open("Must not be shown", overrides, data.missing ? [data.field] : [])
        compare(win.current.title, "Known title")
        verify(!!win.problem)
        verify(!win.canEdit)
        compare(win.current.body, undefined)
        checkHandoff()
    }

    function test_restricted_data() {
        return [
            {tag: "locked body refused", overrides: {is_locked: 1}, forbidden: true, hidden: true},
            {tag: "locked body returned", overrides: {is_locked: 1}, hidden: true},
            {tag: "encrypted", overrides: {encryption_applied: 1}, hidden: true},
            {tag: "unsupported markup", overrides: {markup_language: 3}, hidden: true},
            {tag: "HTML", overrides: {markup_language: 2}, hidden: false},
            {tag: "shared", overrides: {share_id: "shared-notebook"}, hidden: false},
            {tag: "deleted", overrides: {deleted_time: detailTime}, hidden: false}
        ]
    }

    function test_restricted(data) {
        open("Fixture content", data.overrides, [], !!data.forbidden)
        verify(!win.canEdit)
        compare(win.current.body, data.hidden ? undefined : "Fixture content")
        verify(!findVisibleText(win.contentItem, "Edit note").enabled)
        keyClick(Qt.Key_F2)
        verify(!win.editing)
        checkHandoff()
    }

    // JOPL-0133: drops a file from the file manager at the end of the editor text.
    function dropAtEnd(file) {
        // The drop point comes from the editor's layout.
        verify(waitForPolish(win))
        const area = findChild(win.contentItem, "markdownEditorArea")
        const end = area.positionToRectangle(area.length)
        return fixture.dragFiles(area, end.x + 1, end.y + end.height / 2, [String(fixture.attachmentFileUrl(file))], true)
    }

    function linkedResource(text, file) {
        const match = new RegExp("\\[" + file.replace(".", "\\.") + "\\]\\(:/([0-9a-f]{32})\\)").exec(text)
        verify(match, file + " is linked in " + JSON.stringify(text))
        return match[1]
    }

    // The dropped 96 x 64 image shows in the reader.
    function verifyReaderImage() {
        let picture
        tryVerify(() => !!(picture = findVisibleItems(win.contentItem, child => child.objectName === "noteImagePicture")
                           .find(child => child.status === Image.Ready && child.sourceSize.width === 96)), 5000,
                  "The dropped image renders in the reader")
    }

    // The dropped document shows as an attachment card in the reader (JOPL-0133, JOPL-0191), and
    // Open hands the file over.
    function verifyReaderCard(file, mime) {
        const reader = findChild(win.contentItem, "readerScroll")
        let card
        tryVerify(() => !!(card = findVisibleItems(reader, item => item.objectName === "noteAttachment")
                           .find(item => item.name === file)), 5000, "The dropped " + file + " shows as a card")
        tryVerify(() => card.resource?.mime === mime, 5000, "The card reads the resource: " + JSON.stringify(card.resource))
        compare(card.Accessible.name, "Attachment " + file + ", " + card.details)
        fixture.handoff = ""
        verify(waitForPolish(win))
        mouseClick(findChild(card, "noteAttachmentOpen"))
        tryVerify(() => fixture.handoff.startsWith("file://") && fixture.handoff.endsWith("/" + file), 5000,
                  "Open hands the dropped file over: " + fixture.handoff)
    }

    // JOPL-0133: a file dropped on the editor of a service note is sent as POST /resources and
    // linked where it was dropped. After the save, the reader loads the image from Joplin.
    function test_dropAttachesThroughTheService() {
        open("Service draft")
        win.edit(false)
        const body = findChild(win.contentItem, "draftBody")
        verify(dropAtEnd("whiteboard.png"))
        verify(win.attaching)
        tryVerify(() => !win.attaching, 5000, win.problem)
        compare(win.problem, "")
        const image = linkedResource(body.text, "whiteboard.png")
        compare(body.text, "Service draft\n\n![whiteboard.png](:/" + image + ")")
        const stored = fixture.createdResource(image)
        compare(stored.title, "whiteboard.png")
        compare(stored.mime, "image/png")
        compare(stored.file_extension, "png")
        compare(stored.sha256, fixture.attachmentHash("whiteboard.png"))
        compare(fixture.requests.filter(request => request.method === "POST" && request.path === "/resources").length, 1)

        verify(dropAtEnd("warranty.pdf"))
        tryVerify(() => !win.attaching, 5000, win.problem)
        const pdf = linkedResource(body.text, "warranty.pdf")
        compare(fixture.createdResource(pdf).sha256, fixture.attachmentHash("warranty.pdf"))
        compare(fixture.createdResource(pdf).mime, "application/pdf")

        const saved = body.text
        win.save()
        tryCompare(win, "editing", false)
        compare(fixture.lastWrite.body, saved)
        verifyReaderImage()
        verifyReaderCard("warranty.pdf", "application/pdf")
    }

    // Issue #44: a file dropped on raw Markdown goes in as a Markdown link on a line of its own at
    // the drop position. The mode cannot switch while the file is being attached.
    function test_dropInRawMode() {
        open("Service draft\n\nLast line")
        win.edit(false)
        const body = findChild(win.contentItem, "draftBody")
        const modeButton = findChild(win.contentItem, "markdownModeButton")
        verify(waitForPolish(win))
        mouseClick(modeButton)
        verify(body.rawMode)
        const source = findChild(body, "markdownSourceArea")
        tryCompare(source, "activeFocus", true)
        const dropAt = (position, file, offset) => {
            verify(waitForPolish(win))
            const place = source.positionToRectangle(position)
            return fixture.dragFiles(source, place.x + offset, place.y + place.height / 2,
                                     [String(fixture.attachmentFileUrl(file))], true)
        }

        // At the end of the first line.
        verify(dropAt("Service draft".length, "whiteboard.png", 1))
        verify(win.attaching)
        verify(!body.canToggleMode, "the mode cannot switch while a file is attaching")
        verify(!modeButton.enabled, "the mode button is off while a file is attaching")
        body.toggleMode()
        verify(body.rawMode, "toggleMode() does nothing while a file is attaching")
        tryVerify(() => !win.attaching, 5000, win.problem)
        compare(win.problem, "")
        verify(body.canToggleMode)
        verify(modeButton.enabled)
        const image = linkedResource(body.text, "whiteboard.png")
        compare(body.text, "Service draft\n![whiteboard.png](:/" + image + ")\n\nLast line")
        compare(fixture.createdResource(image).mime, "image/png")

        // At the start of the last line.
        verify(dropAt(source.text.indexOf("Last line"), "warranty.pdf", 0))
        tryVerify(() => !win.attaching, 5000, win.problem)
        const pdf = linkedResource(body.text, "warranty.pdf")
        compare(body.text, "Service draft\n![whiteboard.png](:/" + image + ")\n\n[warranty.pdf](:/" + pdf + ")\nLast line")
        compare(fixture.createdResource(pdf).mime, "application/pdf")

        const saved = body.text
        win.save()
        tryCompare(win, "editing", false)
        compare(fixture.lastWrite.body, saved)
    }

    // JOPL-0133: when Joplin refuses the file, the draft stays as it was and the error shows.
    function test_failedServiceDropKeepsTheDraft() {
        open("Service draft")
        win.edit(false)
        const body = findChild(win.contentItem, "draftBody")
        body.text = "Unsaved words"
        fixture.setResourceReply(500)
        verify(dropAtEnd("inventory.odt"))
        tryVerify(() => !win.attaching, 5000)
        compare(win.problem, "Joplin returned HTTP 500. Check Joplin and try again.")
        verify(findVisibleItem(win.contentItem, item => item.objectName === "problemBanner"), "The error banner shows")
        verify(win.editing)
        compare(body.text, "Unsaved words")
        verify(win.canSave, "The draft can still be saved")
        fixture.setResourceReply(200)
    }

    // JOPL-0133: the in-memory fixture library keeps a dropped file for the session, so the
    // reader shows it after the save.
    function test_dropAttachesToTheFixtureLibrary() {
        win = faristol.createObject(test, {
            fixtureBooks: [{id: folderId, parent_id: "", title: "Fixture notebook"}],
            fixtureNotes: [{id: noteId, parent_id: folderId, title: "Sample", body: "Sample draft", updated_time: detailTime,
                            markup_language: 1, is_todo: 0}]
        })
        verify(win)
        tryCompare(win, "librarySource", LibrarySource.Fixture)
        openFixtureNotebook()
        win.edit(false)
        verify(win.editing)
        const body = findChild(win.contentItem, "draftBody")
        verify(dropAtEnd("whiteboard.png"))
        tryVerify(() => !win.attaching, 5000, win.problem)
        compare(win.problem, "")
        const image = linkedResource(body.text, "whiteboard.png")
        compare(body.text, "Sample draft\n\n![whiteboard.png](:/" + image + ")")
        win.save()
        tryCompare(win, "editing", false)
        compare(win.current.body, "Sample draft\n\n![whiteboard.png](:/" + image + ")")
        verifyReaderImage()
    }
}
