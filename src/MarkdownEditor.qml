pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as C
import org.kde.kirigami as K
import com.canpicasoft.faristol.markdown
import "NoteLink.js" as NoteLink

// Edits a Markdown note body as formatted text: headings, emphasis, lists, links, code and tables
// show as the reader shows them. Video and HTML show as their source (JOPL-0132). An image dropped
// in this session shows as the image (JOPL-0133), as does a resource image of the body once it loads
// from `resources` (JOPL-0185); other images show as their source. Source blocks the writer does not
// change save byte for byte, so an untouched note keeps its body. Raw Markdown mode shows the body
// as plain source instead (issue #44).
FocusScope {
    id: editor
    // "rich" edits the body as formatted text; "raw" edits its Markdown source in the note's
    // fixed-width font, with no formatting commands. Setting the mode before a new body keeps a raw
    // edit from loading the formatted document that it does not show.
    property string mode: "rich"
    readonly property bool rawMode: editor.mode === "raw"
    // The owner is adding files, whose links a switch would lose.
    property bool busy: false
    readonly property bool canToggleMode: editor.enabled && !editor.loading && !editor.busy
    // The writer switched the mode; see toggleMode().
    signal modeToggled()
    // The area of the current mode and its scroll view.
    readonly property C.TextArea activeArea: editor.rawMode ? sourceArea : area
    readonly property Item activeScroll: editor.rawMode ? sourceScroll : scroll
    // Switches between formatted text and raw Markdown. The caret keeps its place in proportion to
    // the text, and Undo starts again in the new mode.
    // Whether `area` has the focus from the keyboard (Tab, Shift+Tab or a shortcut such as F2),
    // which the editing frame shows. Focus from a click shows only the caret.
    function keyboardFocus(area: Item): bool {
        return area.activeFocus && (area.focusReason === Qt.TabFocusReason
            || area.focusReason === Qt.BacktabFocusReason || area.focusReason === Qt.ShortcutFocusReason)
    }
    function toggleMode() {
        if (!editor.canToggleMode)
            return
        const fraction = editor.activeArea.cursorPosition / Math.max(1, editor.activeArea.length)
        findBar.close()
        editor.mode = editor.rawMode ? "rich" : "raw"
        const shown = editor.activeArea
        shown.cursorPosition = editor.loading ? 0 : Math.round(fraction * shown.length)
        if (!editor.rawMode)
            Qt.callLater(editor.showResourceImages)
        shown.forceActiveFocus()
        editor.modeToggled()
    }
    // The note body as Markdown. Setting it loads the editor; editing updates it.
    property string text
    property alias savedText: markdownDocument.savedMarkdown
    readonly property alias differsFromSaved: markdownDocument.differsFromSaved
    // A new body, and the editor when it shows again, open at the start of the body with the view at
    // the top (JOPL-0181). Edits come back as text the document already holds, so they keep the caret.
    onTextChanged: {
        // The document compares strings in C++ when it receives a body.
        if (editor.documentWriting)
            return
        markdownDocument.markdown = text
        findBar.close()
        editor.showStart()
    }
    onVisibleChanged: {
        if (visible)
            editor.showStart()
        else
            findBar.close()
    }
    function showStart() {
        editor.forgetCaret()
        if (!editor.rawMode && markdownDocument.charactersBefore > 0)
            markdownDocument.moveWindow(0, -1)
        editor.activeArea.cursorPosition = 0
        const flickable = editor.activeScroll.contentItem as Flickable
        if (flickable)
            flickable.contentY = 0
    }
    // The end of the body, with the caret after its last character.
    function showEnd() {
        editor.forgetCaret()
        if (!editor.rawMode && markdownDocument.charactersAfter > 0)
            markdownDocument.moveWindow(editor.text.length, -1)
        editor.activeArea.cursorPosition = editor.activeArea.length
        const flickable = editor.activeScroll.contentItem as Flickable
        if (flickable)
            flickable.contentY = Math.max(0, flickable.contentHeight - flickable.height)
    }

    // A long body shows a window of its text, the chunks near the view (JOPL-0216). The window moves
    // when the view comes within a view's height of its first or last line, and the note's scroll bar
    // spans the whole body: the text outside the window counts at the window's height per character.
    readonly property bool windowed: markdownDocument.windowed
    property real charHeight: 0
    readonly property real heightBefore: markdownDocument.charactersBefore * editor.charHeight
    readonly property real heightAfter: markdownDocument.charactersAfter * editor.charHeight
    readonly property int windowLength: editor.text.length - markdownDocument.charactersBefore - markdownDocument.charactersAfter
    function measureWindow() {
        editor.charHeight = markdownDocument.windowed && !markdownDocument.loading && editor.windowLength > 0
            ? area.height / editor.windowLength : 0
    }
    // Where the caret stopped when its text left the window, or -1. While the caret is still there, the
    // next key goes to the caret's own place, which the window moves back to.
    property int parkedCaret: -1
    function forgetCaret() {
        if (editor.parkedCaret < 0)
            return
        editor.parkedCaret = -1
        markdownDocument.forgetCaret()
    }
    function restoreCaret() {
        if (editor.parkedCaret < 0)
            return
        const parked = editor.parkedCaret === area.cursorPosition && area.selectionStart === area.selectionEnd
        editor.parkedCaret = -1
        const position = parked ? markdownDocument.restoreCaret() : -1
        if (position >= 0)
            area.cursorPosition = position
        else
            markdownDocument.forgetCaret()
    }
    function prepareKeyPress(key: int, modifiers: int, text: string): bool {
        // Give the KDE style the Menu key first. For text entry, let TextArea handle the key
        // before the style's handler tries to create its context menu.
        area.Keys.priority = key === Qt.Key_Menu ? Keys.BeforeItem : Keys.AfterItem
        if (editor.windowed && modifiers === Qt.ControlModifier && (key === Qt.Key_Home || key === Qt.Key_End)) {
            if (key === Qt.Key_Home)
                editor.showStart()
            else
                editor.showEnd()
            return true
        }
        editor.restoreCaret()
        if (editor.tableKey(key, modifiers))
            return true
        if (text === ")")
            Qt.callLater(editor.linkTypedSyntax)
        return area.selectionStart === area.selectionEnd && !area.overwriteMode
            && !(modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))
            && markdownDocument.typeAfterLink(area.cursorPosition, text)
    }
    // The Markdown offset in the body of a text position in the window.
    function offsetOf(position: int): int {
        return markdownDocument.charactersBefore + Math.round(editor.windowLength * position / Math.max(1, area.length))
    }
    function followView() {
        const flickable = scroll.contentItem as Flickable
        if (!flickable || editor.rawMode || !markdownDocument.windowed || markdownDocument.loading || noteBar.pressed)
            return
        const top = flickable.contentY
        const bottom = top + flickable.height
        const up = markdownDocument.charactersBefore > 0 && top < flickable.height
        const down = markdownDocument.charactersAfter > 0 && bottom > flickable.contentHeight - flickable.height
        if (!up && !down)
            return
        // The window centres on the edge of the view that comes near its end, and the text at the top
        // of the view stays where it is.
        const edge = area.positionAt(area.width / 2, up ? top : bottom)
        const anchor = area.positionAt(area.leftPadding, Math.max(0, top))
        const shift = area.positionToRectangle(anchor).y - top
        const caret = editor.parkedCaret < 0 ? area.cursorPosition : -1
        const moved = markdownDocument.moveWindow(editor.offsetOf(edge), anchor, caret)
        if (moved.anchor === undefined)
            return
        if (moved.anchor >= 0)
            flickable.contentY = area.positionToRectangle(moved.anchor).y - shift
        if (editor.parkedCaret >= 0 || moved.caret < 0)
            editor.parkedCaret = area.cursorPosition
    }
    // Moves the window to the body's Markdown offset. A caret whose text leaves waits; see parkedCaret.
    function moveWindowTo(offset: int): var {
        const caret = editor.parkedCaret < 0 ? area.cursorPosition : -1
        const moved = markdownDocument.moveWindow(offset, -1, caret)
        if (moved.anchor !== undefined && (editor.parkedCaret >= 0 || moved.caret < 0))
            editor.parkedCaret = area.cursorPosition
        return moved
    }
    // Scrolls to the fraction of the whole body that the note's scroll bar shows. The caret stays.
    function scrollTo(position: real) {
        const flickable = scroll.contentItem as Flickable
        if (!flickable || editor.charHeight <= 0)
            return
        const end = () => Math.max(0, flickable.contentHeight - flickable.height)
        if (position <= 0 || position + noteBar.size >= 1) {
            const top = position <= 0
            if (top ? markdownDocument.charactersBefore > 0 : markdownDocument.charactersAfter > 0)
                editor.moveWindowTo(top ? 0 : editor.text.length)
            flickable.contentY = top ? 0 : end()
            return
        }
        const y = position * noteBar.total - editor.heightBefore
        if (y >= 0 && y <= end()) {
            flickable.contentY = y
            return
        }
        const offset = y < 0 ? (position * noteBar.total) / editor.charHeight
            : markdownDocument.charactersBefore + editor.windowLength + (y - flickable.contentHeight) / editor.charHeight
        const moved = editor.moveWindowTo(Math.round(offset))
        flickable.contentY = moved.target !== undefined ? Math.min(area.positionToRectangle(moved.target).y, end())
            : Math.max(0, Math.min(y, end()))
    }
    property alias placeholderText: area.placeholderText
    property alias leftPadding: area.leftPadding
    property alias rightPadding: area.rightPadding
    property alias topPadding: area.topPadding
    property alias bottomPadding: area.bottomPadding
    property alias font: area.font
    property alias color: area.color
    // The editing surface of the current mode, for controls that act on its selection, such as the
    // formatting bar.
    readonly property C.TextArea textArea: editor.activeArea
    // The document is setting text to its edited Markdown.
    property bool documentWriting: false
    // A long body is still loading, in runs between frames; the text takes no edits until it ends
    // (JOPL-0212).
    readonly property bool loading: markdownDocument.loading
    // The note style that the reader also uses (JOPL-0165).
    readonly property alias noteStyle: noteStyle
    // The text size factor of the note style (issue #71): code blocks and raw Markdown use it. The
    // body font comes from `font`.
    property real textScale: 1
    // Find in the draft (JOPL-0048). Ctrl+F opens the bar; Escape closes it.
    readonly property alias findBar: findBar
    readonly property bool findOpen: findBar.opened
    // Main clears icon names for a moment to reload them after a theme change.
    property alias hideIcons: findBar.hideIcons
    function openFind() {
        findBar.open()
    }
    function closeFind() {
        findBar.close()
    }
    // Scrolls the editor so the text from start to end shows.
    function reveal(start: int, end: int) {
        const flickable = editor.activeScroll.contentItem as Flickable
        if (!flickable)
            return
        const shown = editor.activeArea
        const first = shown.positionToRectangle(start)
        const last = shown.positionToRectangle(end)
        const top = first.y - shown.topPadding
        const bottom = last.y + last.height + shown.bottomPadding
        if (top < flickable.contentY)
            flickable.contentY = Math.max(0, top)
        else if (bottom > flickable.contentY + flickable.height)
            flickable.contentY = Math.min(bottom - flickable.height, Math.max(0, flickable.contentHeight - flickable.height))
    }

    // The formatting at a text position; see MarkdownDocument.formatAt().
    function formatAt(position: int): var {
        return markdownDocument.formatAt(position)
    }
    // The formatting of the selection, or at the caret; see MarkdownDocument.formatOf(). Reading the
    // text makes it follow edits, including format changes, which change the Markdown.
    // The formatting controls only need the selection once the draft takes input, and raw Markdown
    // has no formatting.
    readonly property var selectionFormat: !editor.rawMode && !editor.loading && editor.text.length >= 0 && area.length >= 0
        ? markdownDocument.formatOf(area.selectionStart, area.selectionEnd) : ({})

    // Formatting commands for the selection, or for the word or block at the caret (JOPL-0046). Each
    // one is one undo step and leaves the focus in the editor.
    // Turns "bold", "italic" or "code" on or off. Where the caret is not in a word, the placeholder
    // is inserted with the format and selected.
    function toggleFormat(format: string, placeholder: string) {
        editor.showResult(markdownDocument.toggleInline(format, area.selectionStart, area.selectionEnd, placeholder))
    }
    // Links the text to href, or removes the link when href is empty.
    function setLink(href: string) {
        editor.showResult(markdownDocument.setLink(area.selectionStart, area.selectionEnd, href))
    }
    // Makes the blocks headings of the level, or paragraphs for level 0 or a repeated level.
    function setHeading(level: int) {
        editor.showResult(markdownDocument.setHeading(area.selectionStart, area.selectionEnd, level))
    }
    // Makes the blocks a "bullet", "ordered" or "task" list, or paragraphs again.
    function toggleList(kind: string) {
        editor.showResult(markdownDocument.toggleList(kind, area.selectionStart, area.selectionEnd))
    }
    // Makes the blocks a fenced code block, or paragraphs again.
    function toggleCodeBlock() {
        editor.showResult(markdownDocument.toggleCodeBlock(area.selectionStart, area.selectionEnd))
    }
    // Inserts an empty table with a header row and the body rows and columns after the block at the
    // caret, and puts the caret in its first cell.
    function insertTable(rows: int, columns: int) {
        editor.showResult(markdownDocument.insertTable(area.cursorPosition, rows, columns))
    }
    // Changes the table at the selection, or moves in it; see MarkdownDocument.editTable().
    function editTable(action: string) {
        editor.showResult(markdownDocument.editTable(action, area.selectionStart, area.selectionEnd))
    }
    // The table cells at the selection; see MarkdownDocument.tableAt().
    function tableAt(): var {
        return markdownDocument.tableAt(area.selectionStart, area.selectionEnd)
    }
    // In a table cell, Tab and Shift+Tab go to the next and previous cell, and Return goes to the cell
    // below: a GFM table cell holds one line. Returns whether the key was a table key.
    function tableKey(key: int, modifiers: int): bool {
        const action = key === Qt.Key_Backtab || (key === Qt.Key_Tab && modifiers === Qt.ShiftModifier) ? "previousCell"
            : key === Qt.Key_Tab && modifiers === Qt.NoModifier ? "nextCell"
            : (key === Qt.Key_Return || key === Qt.Key_Enter) && !(modifiers & ~(Qt.ShiftModifier | Qt.KeypadModifier)) ? "cellBelow"
            : ""
        if (!action || editor.rawMode || !markdownDocument.formatAt(area.cursorPosition).table)
            return false
        const done = markdownDocument.editTable(action, area.selectionStart, area.selectionEnd)
        if (done.start !== undefined)
            area.select(done.start, done.end)
        return true
    }
    // Files dropped on the editor (JOPL-0133): the local file URLs and the text position under the
    // drop. The receiver stores each file and inserts its link with insertResource().
    signal filesDropped(var urls, int position)
    // Turns the URLs of a file drop into files that Faristol can read (issue #43): an object with
    // resolveDroppedFiles(urls, key), such as the library. Without it, filesDropped gets the
    // dropped URLs.
    property var dropResolver: null
    // A note dragged into the editor was linked where it was dropped.
    signal noteDropped()
    // Images pasted into the editor: the local file URLs to attach and the text position of the
    // paste. A selection is removed first, as a text paste replaces it. The receiver stores each
    // file and inserts its link with insertResource(), as for filesDropped.
    signal filesPasted(var urls, int position)
    function pasteFiles(urls: var) {
        const target = editor.activeArea
        const start = target.selectionStart
        if (target.selectionEnd > start)
            target.remove(start, target.selectionEnd)
        editor.filesPasted(urls, start)
    }
    // A file or a note is being dragged over the editor.
    readonly property bool dropActive: dropArea.containsDrag
    // The text position where a dragged note goes, or -1 when no note is dragged over the editor.
    readonly property alias noteDropPosition: dropArea.notePosition
    // Inserts the note's title linked to the note at the position, as one undo step, and puts the
    // caret after it (JOPL-0189). Text typed next is not part of the link. Returns whether it did.
    function insertNoteLink(position: int, id: string, title: string): bool {
        if (!NoteLink.isNoteId(id))
            return false
        if (editor.rawMode) {
            // The title is literal text: the punctuation that would make it a link, code, emphasis or
            // an entity inside the label is escaped.
            const label = (title || qsTr("Untitled note")).replace(/[\r\n]+/g, " ").trim().replace(/[\\`*_\[\]<>&]/g, "\\$&")
            const link = "[" + label + "](" + NoteLink.href(id) + ")"
            sourceArea.insert(position, link)
            sourceArea.cursorPosition = position + link.length
            sourceArea.forceActiveFocus()
            return true
        }
        const done = markdownDocument.insertLink(position, title || qsTr("Untitled note"), NoteLink.href(id))
        if (done.start === undefined)
            return false
        area.cursorPosition = done.end
        area.forceActiveFocus()
        return true
    }
    // Links the selection to the note, or inserts the note's title linked to it at the caret: the
    // link picker's note search (JOPL-0189).
    function linkNote(id: string, title: string): bool {
        if (area.selectionStart === area.selectionEnd)
            return editor.insertNoteLink(area.cursorPosition, id, title)
        editor.setLink(NoteLink.href(id))
        return true
    }
    // See MarkdownDocument.reserveInsertion(), releaseInsertion() and insertResource().
    function reserveInsertion(position: int): int {
        return markdownDocument.reserveInsertion(position)
    }
    function releaseInsertion(reservation: int) {
        markdownDocument.releaseInsertion(reservation)
    }
    // Inserts the stored resource and puts the caret after it. `image` is the dropped file.
    function insertResource(reservation: int, resource: var, image: url): bool {
        const done = markdownDocument.insertResource(reservation, resource, image)
        if (done.start === undefined)
            return false
        editor.activeArea.cursorPosition = done.start
        return true
    }
    // Shows the body's images of Joplin resources as images (JOPL-0185): an object with
    // resource(id), which returns a Library.resource() entry, and a resourceChanged(id) signal, such
    // as the library. Each image shows its source until its resource loads. A video, and an image
    // that cannot load, keep showing their source.
    property var resources: null
    // An image is at most as wide as the text column and follows it when the editor narrows or
    // widens (JOPL-0192).
    function showResourceImages() {
        // The formatted document is hidden in raw Markdown mode; its images show when it returns.
        if (!editor.resources || editor.rawMode)
            return
        for (const id of markdownDocument.resourceImageIds) {
            const entry = editor.resources.resource(id)
            if (entry?.state === "ready" && (entry.kind ?? "image") === "image")
                markdownDocument.showResourceImage(id, entry.source)
        }
    }
    onResourcesChanged: Qt.callLater(editor.showResourceImages)
    Connections {
        target: markdownDocument.resourceImageIds.length ? editor.resources : null
        ignoreUnknownSignals: true
        function onResourceChanged(id) {
            if (markdownDocument.resourceImageIds.includes(id))
                Qt.callLater(editor.showResourceImages)
        }
    }
    // Link syntax typed in the text becomes a link when its closing parenthesis is typed (JOPL-0187).
    // Pasted text keeps its characters.
    function linkTypedSyntax() {
        if (area.selectionStart !== area.selectionEnd)
            return
        const done = markdownDocument.linkTypedSyntax(area.cursorPosition)
        if (done.start !== undefined)
            area.cursorPosition = done.start
    }
    function showResult(selection: var) {
        if (selection.start !== undefined)
            area.select(selection.start, selection.end)
        area.forceActiveFocus()
    }

    // The text area carries the name for assistive technology.
    Accessible.ignored: true
    // The scroll view is not a focus scope, so focus goes to the text area explicitly, unless it goes
    // to the find bar.
    onActiveFocusChanged: {
        if (activeFocus && !findBar.within(editor.Window.activeFocusItem))
            editor.activeArea.forceActiveFocus()
    }

    NoteStyle {
        id: noteStyle
        textScale: editor.textScale
    }
    Shortcut {
        objectName: "findShortcut"
        sequences: [StandardKey.Find]
        // While the editor or its find bar has the focus. Main opens the bar from the rest of the draft.
        enabled: editor.enabled && editor.activeFocus
        onActivated: findBar.open()
    }

    C.ScrollView {
        id: scroll
        visible: !editor.rawMode
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: findBar.opened ? findBar.top : parent.bottom
        anchors.bottomMargin: findBar.opened ? K.Units.smallSpacing : 0
        // A long body scrolls with the note's scroll bar, which spans the whole body.
        C.ScrollBar.vertical.policy: editor.windowed ? C.ScrollBar.AlwaysOff : C.ScrollBar.AsNeeded
        C.TextArea {
            id: area
            objectName: "markdownEditorArea"
            focus: !editor.rawMode
            enabled: editor.enabled
            selectByMouse: true
            // The selection stays while a formatting control has the focus.
            persistentSelection: true
            wrapMode: TextEdit.Wrap
            // Formatting comes from the document; pasted text arrives as plain text.
            textFormat: TextEdit.PlainText
            Accessible.name: editor.Accessible.name
            Keys.priority: Keys.AfterItem
            // No box: the text sits in the reader's column. A frame shows keyboard focus only, as
            // the reader's does; the caret shows where a click put the focus.
            background: Rectangle {
                objectName: "markdownEditorFrame"
                color: "transparent"
                radius: K.Units.cornerRadius
                border.width: editor.keyboardFocus(area) ? 2 : 0
                border.color: K.Theme.focusColor
            }

            // The items, {start, end}, with text near the view: the view and one view height above and
            // below it.
            function nearView(items: var): var {
                const flickable = scroll.contentItem as Flickable
                if (!flickable || !items.length)
                    return items
                const first = area.positionAt(0, Math.max(0, flickable.contentY - flickable.height))
                const last = area.positionAt(area.width, flickable.contentY + 2 * flickable.height)
                return items.filter(item => item.end >= first && item.start <= last)
            }
            // The code blocks near the view. A long note draws the frames of these only (JOPL-0212).
            // The list changes only when they do, so scrolling keeps the frames that stay near the view.
            property var shownCodeBlocks: []
            function updateShownCodeBlocks() {
                const shown = area.nearView(markdownDocument.codeBlocks)
                if (JSON.stringify(shown) !== JSON.stringify(area.shownCodeBlocks))
                    area.shownCodeBlocks = shown
            }
            // The find matches near the view, which the editor marks. A long note has many matches in
            // its window, and the marks of all of them made each window move stall (JOPL-0226).
            // Scrolling changes only some of them, so the model changes in place: a mark stays while
            // its match stays near the view, and a mark whose match left takes a new one before a new
            // mark is made (JOPL-0227).
            ListModel {
                id: shownMatches
                dynamicRoles: false
            }
            // One color for every mark, so a new mark makes no theme object of its own.
            readonly property color matchColor: Qt.rgba(K.Theme.highlightColor.r, K.Theme.highlightColor.g, K.Theme.highlightColor.b, 0.35)
            function updateShownMatches() {
                area.syncMarks(area.nearView(findBar.matches))
            }
            // Makes the rows of shownMatches the items, {start, end}, in document order. The rows of
            // matches that stay keep their marks; between them, rows change to the new matches in place
            // and are added or removed only for the difference in count.
            function syncMarks(items: var) {
                const kept = []
                for (let row = 0, item = 0; row < shownMatches.count && item < items.length;) {
                    const old = shownMatches.get(row)
                    const order = old.start - items[item].start || old.end - items[item].end
                    if (order < 0)
                        ++row
                    else if (order > 0)
                        ++item
                    else
                        kept.push({row: row++, item: item++})
                }
                // The gaps around the kept rows, from the last, so the row numbers before each one stay.
                kept.push({row: shownMatches.count, item: items.length})
                for (let index = kept.length - 1; index >= 0; --index) {
                    const row = index > 0 ? kept[index - 1].row + 1 : 0
                    const item = index > 0 ? kept[index - 1].item + 1 : 0
                    area.replaceMarks(row, kept[index].row - row, items.slice(item, kept[index].item))
                }
            }
            // Replaces count rows of shownMatches from row with the items.
            function replaceMarks(row: int, count: int, items: var) {
                const common = Math.min(count, items.length)
                for (let index = 0; index < common; ++index)
                    shownMatches.set(row + index, items[index])
                if (count > common)
                    shownMatches.remove(row + common, count - common)
                for (let index = common; index < items.length; ++index)
                    shownMatches.insert(row + index, items[index])
            }
            function updateShown() {
                area.updateShownCodeBlocks()
                area.updateShownMatches()
            }
            onContentHeightChanged: {
                // The first run of a long body goes in at the caret and moves it to the run's end.
                if (markdownDocument.loading && area.cursorPosition !== 0)
                    editor.showStart()
                area.updateShown()
            }
            onWidthChanged: {
                area.updateShown()
                Qt.callLater(editor.measureWindow)
            }
            Connections {
                target: markdownDocument
                function onCodeBlocksChanged() {
                    area.updateShownCodeBlocks()
                }
            }
            Connections {
                target: findBar
                function onMatchesChanged() {
                    area.updateShownMatches()
                }
            }
            Connections {
                target: scroll.contentItem as Flickable
                function onContentYChanged() {
                    area.updateShown()
                    if (editor.windowed)
                        Qt.callLater(editor.followView)
                }
                function onHeightChanged() {
                    area.updateShown()
                    if (editor.windowed)
                        Qt.callLater(editor.followView)
                }
            }
            // The fill, accent and label of each code block, behind its text, as in the reader.
            Repeater {
                model: area.shownCodeBlocks
                NoteCodeFrame {
                    id: codeFrame
                    required property var modelData
                    // Reading the content size makes the area follow layout changes. After an edit the
                    // positions can be past the end until the document reports its code blocks again.
                    readonly property bool current: area.contentHeight + area.contentWidth >= 0 && codeFrame.modelData.end <= area.length
                    readonly property rect first: codeFrame.current ? area.positionToRectangle(codeFrame.modelData.start) : Qt.rect(0, 0, 0, 0)
                    readonly property rect last: codeFrame.current ? area.positionToRectangle(codeFrame.modelData.end) : Qt.rect(0, 0, 0, 0)
                    visible: codeFrame.current
                    noteStyle: editor.noteStyle
                    language: codeFrame.modelData.language
                    z: -0.5
                    x: area.leftPadding + codeFrame.modelData.quoteLevel * codeFrame.noteStyle.quoteIndent
                    y: codeFrame.first.y - codeFrame.noteStyle.codeTop
                    width: area.width - area.rightPadding - codeFrame.x
                    height: codeFrame.last.y + codeFrame.last.height + codeFrame.noteStyle.codeInsetY - codeFrame.y
                    Accessible.ignored: true
                }
            }
            // Table outlines, header fills, stripes and row rules, behind the text, as in the reader.
            NoteTableFrames {
                area: area
                noteStyle: editor.noteStyle
            }
            // The find matches near the view, in the theme's selection color, behind the text. The
            // current match is the selection. A match that wraps is marked on its first line.
            Repeater {
                model: shownMatches
                Rectangle {
                    id: matchMark
                    objectName: "findMatch"
                    required property int start
                    required property int end
                    readonly property bool current: area.contentHeight + area.contentWidth >= 0 && matchMark.end <= area.length
                    readonly property rect first: matchMark.current ? area.positionToRectangle(matchMark.start) : Qt.rect(0, 0, 0, 0)
                    readonly property rect last: matchMark.current ? area.positionToRectangle(matchMark.end) : Qt.rect(0, 0, 0, 0)
                    visible: matchMark.current
                    z: -0.25
                    x: matchMark.first.x
                    y: matchMark.first.y
                    width: (matchMark.last.y === matchMark.first.y ? matchMark.last.x : area.width - area.rightPadding) - matchMark.first.x
                    height: matchMark.first.height
                    radius: K.Units.cornerRadius / 2
                    color: area.matchColor
                    Accessible.ignored: true
                }
            }
        }
    }
    // Raw Markdown mode: the body's source as plain text, in the note's fixed-width font. None of the
    // formatted area's handling applies to it; MarkdownDocument maps its edits back onto the body.
    C.ScrollView {
        id: sourceScroll
        visible: editor.rawMode
        anchors.fill: scroll
        C.TextArea {
            id: sourceArea
            objectName: "markdownSourceArea"
            focus: editor.rawMode
            enabled: editor.enabled
            selectByMouse: true
            persistentSelection: true
            wrapMode: TextEdit.Wrap
            textFormat: TextEdit.PlainText
            font: noteStyle.fixedFont
            color: area.color
            leftPadding: area.leftPadding
            rightPadding: area.rightPadding
            topPadding: area.topPadding
            bottomPadding: area.bottomPadding
            Accessible.name: editor.Accessible.name
            background: Rectangle {
                objectName: "markdownSourceFrame"
                color: "transparent"
                radius: K.Units.cornerRadius
                border.width: editor.keyboardFocus(sourceArea) ? 2 : 0
                border.color: K.Theme.focusColor
            }
        }
    }
    // The scroll bar of a long body (JOPL-0216).
    C.ScrollBar {
        id: noteBar
        objectName: "markdownEditorNoteBar"
        readonly property Flickable flickable: scroll.contentItem as Flickable
        readonly property real total: noteBar.flickable ? editor.heightBefore + noteBar.flickable.contentHeight + editor.heightAfter : 0
        readonly property bool shown: editor.windowed && !editor.rawMode && editor.charHeight > 0
        visible: noteBar.shown
        // The KDE style sets `visible` itself from the size and the policy, which replaces the binding
        // above. Without this, a short body or raw mode showed this bar over the scroll bar of the
        // view, and a drag moved this bar and did not scroll the text.
        policy: noteBar.shown ? C.ScrollBar.AsNeeded : C.ScrollBar.AlwaysOff
        orientation: Qt.Vertical
        anchors.right: scroll.right
        anchors.top: scroll.top
        anchors.bottom: scroll.bottom
        size: noteBar.total > 0 ? Math.min(1, noteBar.flickable.height / noteBar.total) : 1
        position: noteBar.total > 0 ? (editor.heightBefore + noteBar.flickable.contentY) / noteBar.total : 0
        // Dragging the bar or pressing its groove scrolls; scrolling the text moves the bar.
        onPositionChanged: {
            if (noteBar.pressed)
                editor.scrollTo(noteBar.position)
        }
    }
    MarkdownFindBar {
        id: findBar
        objectName: "markdownFindBar"
        // Matches outside the window of a long body (JOPL-0216).
        outside: editor.windowed && !editor.rawMode ? markdownDocument : null
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: area.leftPadding - K.Units.smallSpacing
        anchors.rightMargin: area.rightPadding - K.Units.smallSpacing
        area: editor.activeArea
        enabled: editor.enabled
        onReveal: (start, end) => editor.reveal(start, end)
    }
    // Takes files from the file manager, and notes from Faristol's note lists (NoteDragSource), which
    // become links. Text and other data keep the text area's own handling.
    // A paste of an image attaches it, in either mode. Any other paste stays text.
    PastedFiles {
        target: area
        enabled: !editor.rawMode && !editor.loading
        onPasted: files => editor.pasteFiles(files)
    }
    PastedFiles {
        target: sourceArea
        enabled: editor.rawMode
        onPasted: files => editor.pasteFiles(files)
    }

    DropArea {
        id: dropArea
        objectName: "markdownEditorDrop"
        property int notePosition: -1
        anchors.fill: parent
        enabled: editor.enabled
        keys: ["text/uri-list", NoteLink.mimeType]
        function positionAt(x: real, y: real): int {
            const shown = editor.activeArea
            const point = dropArea.mapToItem(shown, x, y)
            return shown.positionAt(point.x, point.y)
        }
        onEntered: drag => {
            if (drag.formats.includes(NoteLink.mimeType)) {
                drag.accept(Qt.CopyAction)
                dropArea.notePosition = dropArea.positionAt(drag.x, drag.y)
            } else if (drag.hasUrls) {
                drag.accept(Qt.CopyAction)
            } else {
                drag.accepted = false
            }
        }
        onPositionChanged: drag => {
            if (dropArea.notePosition >= 0)
                dropArea.notePosition = dropArea.positionAt(drag.x, drag.y)
        }
        onExited: dropArea.notePosition = -1
        onDropped: drop => {
            dropArea.notePosition = -1
            if (drop.formats.includes(NoteLink.mimeType)) {
                const note = NoteLink.parse(drop.getDataAsString(NoteLink.mimeType))
                if (note && editor.insertNoteLink(dropArea.positionAt(drop.x, drop.y), note.id, note.title)) {
                    drop.accept(Qt.CopyAction)
                    editor.noteDropped()
                }
                return
            }
            // In the Flatpak sandbox the dropped host paths do not exist. A drag source that
            // supports portals also sends a FileTransfer key for the files. The transfer ends with
            // the drag, so the key is resolved here, before the handler returns (issue #43).
            const transfer = "application/vnd.portal.filetransfer"
            const urls = editor.dropResolver && drop.formats.includes(transfer)
                ? editor.dropResolver.resolveDroppedFiles(drop.urls, drop.getDataAsString(transfer))
                : drop.urls
            const files = urls.filter(file => String(file).startsWith("file:"))
            if (!files.length)
                return
            drop.accept(Qt.CopyAction)
            editor.filesDropped(files, dropArea.positionAt(drop.x, drop.y))
        }
    }
    // Where a dragged note goes in the text.
    Rectangle {
        id: dropCaret
        objectName: "noteDropCaret"
        readonly property rect place: dropArea.notePosition >= 0 ? editor.activeArea.positionToRectangle(dropArea.notePosition) : Qt.rect(0, 0, 0, 0)
        readonly property point origin: editor.activeArea.mapToItem(editor, dropCaret.place.x, dropCaret.place.y)
        visible: dropArea.notePosition >= 0
        x: dropCaret.origin.x
        y: dropCaret.origin.y
        width: Math.max(2, K.Units.smallSpacing / 2)
        height: dropCaret.place.height
        color: K.Theme.textColor
        Accessible.ignored: true
    }
    // Marks the editor while a file is dragged over it.
    Rectangle {
        anchors.fill: parent
        visible: dropArea.containsDrag
        color: "transparent"
        radius: K.Units.cornerRadius
        border.width: 2
        border.color: K.Theme.focusColor
        Accessible.ignored: true
    }
    MarkdownDocument {
        id: markdownDocument
        objectName: "markdownDocument"
        textDocument: area.textDocument
        sourceDocument: sourceArea.textDocument
        sourceMode: editor.rawMode
        style: noteStyle
        prepareKeyPress: editor.prepareKeyPress
        onMarkdownChanged: {
            editor.documentWriting = true
            editor.text = markdownDocument.markdown
            editor.documentWriting = false
        }
        onResourceImageIdsChanged: Qt.callLater(editor.showResourceImages)
        // A long body takes no edits while it loads in runs (JOPL-0212). The runs go in after the
        // caret, which ends at the end of the body, so the caret goes back to the start before the
        // text takes edits and shows its caret again (JOPL-0181).
        onLoadingChanged: {
            area.readOnly = loading
            if (!loading)
                editor.showStart()
            Qt.callLater(editor.measureWindow)
        }
        onWindowChanged: Qt.callLater(editor.measureWindow)
        // Undo and redo take a window move back or forward with the edit next to it (JOPL-0216).
        onWindowRestored: undone => {
            if (undone && area.canUndo)
                area.undo()
            else if (!undone && area.canRedo)
                area.redo()
        }
        // Redo of a step that a window move kept leaves the caret where the step ends, as Redo does (JOPL-0228).
        onRedoneAt: position => area.cursorPosition = position
    }
}
