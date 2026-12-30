import QtQuick
import QtQuick.Controls as C
import QtTest
import org.kde.kirigami as Kirigami
import com.canpicasoft.faristol.markdown
import "../src" as Faristol
import "../src/MarkdownSections.js" as MarkdownSections
import "../src/NoteLink.js" as NoteLink

// The WYSIWYG Markdown editor (JOPL-0132): formatted display, byte-for-byte saves of untouched
// text, the Markdown it writes for edited text, and video shown as its source. Dropped attachments
// (JOPL-0133) are inserted here; tst_sync_folder.qml and tst_connected.qml drop real files.
TestCase {
    id: test
    name: "MarkdownEditor"
    when: windowShown
    width: 640
    height: 480

    readonly property string video: ":/b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2"
    // quicktest.cpp gives the raw Markdown helpers, which the app calls from C++ only.
    // qmllint disable unqualified
    readonly property var sourceText: harnessSourceText
    // qmllint enable unqualified

    Faristol.MarkdownFormatBar {
        id: bar
        width: parent.width
        editor: editor
    }
    Faristol.MarkdownEditor {
        id: editor
        anchors.fill: parent
        anchors.topMargin: bar.height
        focus: true
    }
    // A plain-text area, as raw Markdown mode shows a body in.
    C.TextArea {
        id: plainProbe
        textFormat: TextEdit.PlainText
        visible: false
    }
    // The Markdown that the document writes.
    SignalSpy {
        id: writes
        target: editor
        signalName: "textChanged"
    }

    readonly property url whiteboard: Qt.resolvedUrl("data/attachments/whiteboard.png")
    readonly property string imageId: "e5e5e5e5e5e5e5e5e5e5e5e5e5e5e5e5"

    // A stand-in for the library's resource API (JOPL-0185): entries by resource ID.
    QtObject {
        id: resources
        property var entries: ({})
        signal resourceChanged(string id)
        function resource(id) {
            return entries[id] ?? {state: "loading"}
        }
        function settle(id, entry) {
            entries[id] = entry
            resourceChanged(id)
        }
    }
    // A 48 x 32 px PNG.
    readonly property string pictureUrl: "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAADAAAAAgCAIAAADbtmxLAAAAMUlEQVR42u3OQQ0AAAgEoItiNKMZ1RbOBxsBSPW8EiEhISEhISEhISEhISEhISGhSwuntMBbop7arwAAAABJRU5ErkJggg=="

    function init() {
        editor.closeFind()
        // The text area loads an image that its document lacks and warns (JOPL-0185).
        failOnWarning(/Cannot read resource|Cannot open/)
        editor.resources = null
        resources.entries = {}
        // Raw Markdown tests leave the editor in raw mode or busy.
        editor.busy = false
        editor.mode = "rich"
        // A failed text size test can leave a scale behind (issue #71).
        editor.textScale = 1
        editor.text = ""
        editor.forceActiveFocus()
        // Setting the mode does not move the focus between the two areas; toggleMode() does.
        editor.textArea.forceActiveFocus()
        editor.textArea.deselect()
    }

    // The plain text the editor shows.
    function shown() {
        return editor.textArea.text
    }

    function positionOf(text) {
        const index = shown().indexOf(text)
        verify(index >= 0, "the editor shows " + JSON.stringify(text) + " in " + JSON.stringify(shown()))
        return index
    }

    // Inserts and removes a character, so the editor writes the document again.
    function touch(position) {
        editor.textArea.insert(position, "x")
        editor.textArea.remove(position, position + 1)
    }

    function typeText(text) {
        for (const character of text)
            keyClick(character)
    }

    function appendText(text) {
        editor.textArea.insert(editor.textArea.length, text)
    }

    // The editing frame shows keyboard focus only, as the reader's does; a click shows the caret
    // and no box, and hovering draws nothing.
    function test_frameShowsKeyboardFocusOnly() {
        editor.text = "Some text to edit."
        const area = editor.textArea
        const frame = findChild(editor, "markdownEditorFrame")
        verify(frame)
        area.forceActiveFocus(Qt.MouseFocusReason)
        tryCompare(area, "activeFocus", true)
        compare(frame.border.width, 0, "No frame after a click")
        mouseMove(area, area.width / 2, area.height / 2)
        compare(frame.border.width, 0, "No frame on hover")
        area.focus = false
        tryCompare(area, "activeFocus", false)
        area.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(area, "activeFocus", true)
        compare(frame.border.width, 2, "A frame for keyboard focus")
        verify(Qt.colorEqual(frame.border.color, frame.Kirigami.Theme.focusColor))
    }

    function test_untouchedBodiesSaveByteForByte_data() {
        return [
            {tag: "JOPL-0035 fidelity", body: " First\u00a0line  \r\n\r\n```markdown\r\n\tplugin markup  \r\n```\r\n\r\n[Attachment](:/33333333333333333333333333333333) \r\n"},
            {tag: "whitespace-heavy", body: " Updated line  \n\n\tMore Markdown  \n"},
            {tag: "blank lines first and last", body: "\n\n  \nText\n\n\n"},
            {tag: "only whitespace", body: "  \n\t\n"},
            {tag: "headings and emphasis", body: "Title\n=====\n\n## Second ##\n\n__strong__ and _em_ and ~~gone~~ `code`\nsoft break"},
            {tag: "lists", body: "* one\n* two\n    * nested\n\n3) three\n4) four\n\n- [ ] open\n- [x] done\n\n- loose\n\n  continued"},
            {tag: "table", body: "|A|B|\n|:-|-:|\n|1|`2`|\n\nAfter"},
            {tag: "code", body: "~~~~sh\nls  \n\n~~~~\n\n    indented\n    code"},
            {tag: "quote and rule", body: "> quoted\nlazy\n\n***\n\n> > deep"},
            {tag: "html and video", body: "<video src=\"" + video + "\" controls></video>\n\n<!-- note -->\n\n<details>\n<summary>More</summary>\n\nInside\n</details>"},
            {tag: "images and inline html", body: "See ![clip](" + video + ") and <b>bold</b> <br/> here."},
            {tag: "references and footnotes", body: "A [link][ref] and a note[^1].\n\n[ref]: https://example.com \"Title\"\n[^1]: The note."},
            {tag: "math", body: "Inline $x_1$ math.\n\n$$\nE = mc^2\n$$"},
            {tag: "tags and escapes", body: "#tag and \\*literal\\* and C:\\Users and a_b_c"},
            {tag: "unclosed fence", body: "Text\n\n```\nnot closed"},
            {tag: "table first", body: "| A | B |\n| - | - |\n| 1 | 2 |\n\n```sh\nls\n```"},
            {tag: "inline html after a table", body: "Intro\n\n|A|B|\n|-|-|\n|1|2|\n\nSee <b>bold</b> here."}
        ]
    }

    function test_untouchedBodiesSaveByteForByte(data) {
        editor.text = data.body
        verify(!editor.windowed, "a short body loads whole")
        compare(editor.text, data.body)
        touch(0)
        compare(editor.text, data.body, "a document whose text is unchanged writes the body unchanged")
        touch(editor.textArea.length)
        compare(editor.text, data.body)
    }

    function test_plainTextNormalisation_data() {
        return [
            {tag: "LF", input: "a\nb\n", expected: "a\nb\n"},
            {tag: "CRLF", input: "a\r\nb\r\n", expected: "a\nb\n"},
            {tag: "lone CR", input: "a\rb\r", expected: "a\nb\n"},
            {tag: "CR before CRLF", input: "a\r\r\nb", expected: "a\n\nb"},
            {tag: "LF before CR", input: "a\n\rb", expected: "a\n\nb"},
            {tag: "no-break space", input: "a\u00a0b", expected: "a b"},
            {tag: "line separator", input: "a\u2028b", expected: "a\nb"},
            {tag: "paragraph separator", input: "a\u2029b", expected: "a\nb"},
            {tag: "frame markers", input: "a\ufdd0b\ufdd1c", expected: "a\nb\nc"},
            {tag: "other spaces and controls", input: "\ta\u202fb\u2007c\u200bd\u000be\u000cf\u0085g\ufeffh\ufffci\u0000j",
                expected: "\ta\u202fb\u2007c\u200bd\u000be\u000cf\u0085g\ufeffh\ufffci\u0000j"},
            {tag: "every other character", input: otherCharacters(), expected: otherCharacters()}
        ]
    }

    // Each UTF-16 code unit but the surrogates and the ones that test_plainTextNormalisation changes,
    // and then a surrogate pair.
    function otherCharacters() {
        const changed = [0x0a, 0x0d, 0xa0, 0x2028, 0x2029, 0xfdd0, 0xfdd1]
        const characters = []
        for (let code = 0; code <= 0xffff; ++code) {
            if ((code < 0xd800 || code > 0xdfff) && !changed.includes(code))
                characters.push(String.fromCharCode(code))
        }
        return characters.join("") + "\ud83d\ude00"
    }

    // What a plain-text TextArea gives back for a body. Qt reads CRLF, a lone CR, U+2028 LINE
    // SEPARATOR, U+2029 PARAGRAPH SEPARATOR and the frame markers U+FDD0 and U+FDD1 as line breaks
    // and gives back LF for each. It gives back U+00A0 NO-BREAK SPACE as a space. Every other UTF-16
    // code unit, and a surrogate pair, comes back as it went in. Raw Markdown mode restores these
    // characters in the lines that the writer did not change (MarkdownSourceText).
    function test_plainTextNormalisation(data) {
        plainProbe.text = data.input
        compare(plainProbe.text, data.expected)
        compare(sourceText.normalise(data.input), data.expected, "normalise() changes what the area changes")
    }

    function test_untouchedSourceRestoresByteForByte_data() {
        return test_untouchedBodiesSaveByteForByte_data()
    }

    function test_untouchedSourceRestoresByteForByte(data) {
        const shown = sourceText.normalise(data.body)
        plainProbe.text = data.body
        compare(shown, plainProbe.text)
        compare(sourceText.restoreSource(data.body, shown), data.body)
    }

    // Every line break that a plain-text area changes, and a no-break space.
    readonly property string mixedSource: "a\u00a01\r\nb\u2028c\rd\u2029e\ufdd0f\ufdd1g\nh\r\n"

    function test_restoredSourceKeepsUntouchedLines_data() {
        return [
            {tag: "change a line", original: mixedSource, edited: "a 1\nb\nC\nd\ne\nf\ng\nh\n",
                expected: "a\u00a01\r\nb\u2028C\rd\u2029e\ufdd0f\ufdd1g\nh\r\n"},
            {tag: "change the first line", original: mixedSource, edited: "A 1\nb\nc\nd\ne\nf\ng\nh\n",
                expected: "A 1\r\nb\u2028c\rd\u2029e\ufdd0f\ufdd1g\nh\r\n"},
            {tag: "change the last line", original: mixedSource, edited: "a 1\nb\nc\nd\ne\nf\ng\nH\n",
                expected: "a\u00a01\r\nb\u2028c\rd\u2029e\ufdd0f\ufdd1g\nH\r\n"},
            // A new line takes the line break of the line before it.
            {tag: "insert a line", original: mixedSource, edited: "a 1\nb\nc\nnew\nd\ne\nf\ng\nh\n",
                expected: "a\u00a01\r\nb\u2028c\rnew\rd\u2029e\ufdd0f\ufdd1g\nh\r\n"},
            {tag: "delete a line", original: mixedSource, edited: "a 1\nb\nd\ne\nf\ng\nh\n",
                expected: "a\u00a01\r\nb\u2028d\u2029e\ufdd0f\ufdd1g\nh\r\n"},
            // The line break that is left is the one after the second line.
            {tag: "join two lines", original: mixedSource, edited: "a 1\nbc\nd\ne\nf\ng\nh\n",
                expected: "a\u00a01\r\nbc\rd\u2029e\ufdd0f\ufdd1g\nh\r\n"},
            {tag: "split the first line", original: mixedSource, edited: "a\n 1\nb\nc\nd\ne\nf\ng\nh\n",
                expected: "a\r\n 1\r\nb\u2028c\rd\u2029e\ufdd0f\ufdd1g\nh\r\n"},
            {tag: "remove the last line break", original: mixedSource, edited: "a 1\nb\nc\nd\ne\nf\ng\nh",
                expected: "a\u00a01\r\nb\u2028c\rd\u2029e\ufdd0f\ufdd1g\nh"},
            {tag: "add a last line", original: mixedSource, edited: "a 1\nb\nc\nd\ne\nf\ng\nh\nend",
                expected: mixedSource + "end"},
            {tag: "add a last line break", original: "x\r\ny", edited: "x\ny\n", expected: "x\r\ny\r\n"},
            {tag: "clear the body", original: mixedSource, edited: "", expected: ""},
            {tag: "fill an empty body", original: "", edited: "x\ny", expected: "x\ny"},
            // A CR that LF follows would read as one line break, so the CR becomes CRLF.
            {tag: "CR before a kept LF", original: "x\ry\n\nz", edited: "x\n\nz", expected: "x\r\n\nz"},
            {tag: "CR before the same lines at the end", original: "p\na\rb\n\nc", edited: "P\na\n\nc", expected: "P\na\r\n\nc"},
            // No line occurs once on each side, so the lines align by their longest common run.
            {tag: "repeated lines", original: "a\u00a0\r\nb\r\nb\r\na\u00a0\r\nX", edited: "Y\na \nb\nb\na ",
                expected: "Y\r\na\u00a0\r\nb\r\nb\r\na\u00a0"}
        ]
    }

    // Lines that an edit did not change keep their bytes and their line breaks. A changed line takes
    // the line break of the line it replaces.
    function test_restoredSourceKeepsUntouchedLines(data) {
        const restored = sourceText.restoreSource(data.original, data.edited)
        compare(restored, data.expected)
        compare(sourceText.normalise(restored), data.edited, "the restored source shows as the edited text")
    }

    // Edits far apart in a long body, and a long pasted run, keep the lines between them.
    function test_restoredSourceKeepsLinesBetweenEdits() {
        const lines = []
        for (let index = 0; index < 20000; ++index)
            lines.push("Line " + index + "\u00a0end")
        const original = lines.join("\r\n") + "\r\n"
        const shown = sourceText.normalise(original)
        const edited = shown.replace("Line 10 end", "Line ten").replace("Line 19990 end", "Line 19990 changed\nNew line")
        compare(sourceText.restoreSource(original, edited),
                original.replace("Line 10\u00a0end", "Line ten").replace("Line 19990\u00a0end", "Line 19990 changed\r\nNew line"))
        const pasted = []
        for (let index = 0; index < 5000; ++index)
            pasted.push("Pasted " + index)
        const pastedEdit = shown.replace("Line 100 end\n", "Line 100 end\n" + pasted.join("\n") + "\n")
            .replace("Line 15000 end", "Line 15000")
        compare(sourceText.restoreSource(original, pastedEdit),
                original.replace("Line 100\u00a0end\r\n", "Line 100\u00a0end\r\n" + pasted.join("\r\n") + "\r\n")
                    .replace("Line 15000\u00a0end", "Line 15000"))
    }

    // The plain-text area of raw Markdown mode (issue #44).
    function sourceArea() {
        const found = findChild(editor, "markdownSourceArea")
        verify(found, "markdownSourceArea")
        return found
    }

    // Switches to raw Markdown and back `times` times. Each switch keeps the body byte for byte, and
    // raw mode shows the Markdown that Save writes, as a plain-text area shows it.
    function rawRoundTrips(body, times) {
        for (let round = 1; round <= times; ++round) {
            editor.toggleMode()
            verify(editor.rawMode, "round " + round + " shows raw Markdown")
            compare(sourceArea().text, sourceText.normalise(editor.text), "raw mode shows the Markdown that Save writes")
            compare(editor.text, body, "round " + round + ": the switch to raw Markdown keeps the body")
            editor.toggleMode()
            verify(!editor.rawMode)
            compare(editor.text, body, "round " + round + ": the switch back keeps the body")
        }
    }

    function test_rawModeRoundTripsSaveByteForByte_data() {
        const rows = test_untouchedBodiesSaveByteForByte_data()
        rows.push({tag: "lone CR", body: "First\rSecond\r\rThird"},
                  {tag: "line and paragraph separators", body: "One\u2028two\u2029three\n\nFour\u00a0five"},
                  {tag: "CRLF and no-break spaces", body: "a\u00a0b\r\n\r\n* item\u00a0one\r\n* two\r\n"})
        const data = []
        for (const row of rows) {
            for (let times = 1; times <= 3; ++times)
                data.push({tag: row.tag + " x" + times, body: row.body, times: times})
        }
        return data
    }

    // Issue #44: switching to raw Markdown and back, once or more, leaves an untouched body as it was.
    function test_rawModeRoundTripsSaveByteForByte(data) {
        editor.text = data.body
        rawRoundTrips(data.body, data.times)
        touch(0)
        compare(editor.text, data.body, "the formatted document still writes the body unchanged")
    }

    // A raw edit of one line keeps the bytes of every other line, CRLF and U+00A0 included, and
    // Undo takes the typed text back. Undo starts again after each switch.
    function test_rawEditKeepsOtherLinesAndUndoes() {
        const body = "First\u00a0line\r\n\r\nSecond line\r\n\r\n> Third\u00a0line\r\n"
        editor.text = body
        editor.textArea.cursorPosition = editor.textArea.length
        typeText("x")
        wait(0)
        verify(editor.textArea.canUndo)
        editor.textArea.undo()
        compare(editor.text, body)
        editor.toggleMode()
        verify(editor.rawMode)
        verify(!editor.textArea.canUndo, "raw mode starts with no undo history")
        verify(editor.textArea.activeFocus, "the raw area takes the focus")
        const area = editor.textArea
        area.cursorPosition = area.text.indexOf("Second") + "Second".length
        for (const character of " new") {
            keyClick(character)
            wait(0)
        }
        const edited = body.replace("Second line", "Second new line")
        compare(editor.text, edited, "only the edited line changes")
        verify(area.canUndo)
        keyClick(Qt.Key_Z, Qt.ControlModifier)
        wait(0)
        verify(editor.text !== edited, "Undo takes back the typed text")
        for (let step = 0; step < 10 && area.canUndo; ++step)
            area.undo()
        compare(editor.text, body, "Undo returns to the body")
        area.insert(area.text.indexOf("Second"), "The ")
        const third = body.replace("Second line", "The Second line")
        compare(editor.text, third)
        editor.toggleMode()
        verify(!editor.rawMode)
        verify(!editor.textArea.canUndo, "the formatted mode starts with no undo history")
        compare(editor.text, third, "the formatted document loads the raw edit")
        verify(shown().includes("The Second"))
        touch(0)
        compare(editor.text, third)
    }

    // A raw edit changes only the lines that it touches: a line equal to another line elsewhere
    // cannot take its place, long runs of equal lines keep their bytes, and a typed no-break space
    // saves as typed (review of issue #44).
    function test_rawEditsTouchOnlyTheirLines() {
        editor.text = "Item\u00a0one\r\nItem one\nTail"
        editor.toggleMode()
        const area = editor.textArea
        area.remove(0, "Item one\n".length)
        compare(editor.text, "Item one\nTail", "the deleted line is the first one, not its equal")

        const run = "Item\u00a0one\r\n".repeat(520)
        editor.text = "Head\n" + run + "Foot"
        area.insert(0, "X")
        area.insert(area.length, "Y")
        compare(editor.text, "XHead\n" + run + "FootY", "the lines between the edits keep their bytes")

        editor.text = "one two"
        editor.savedText = editor.text
        area.remove(3, 4)
        area.insert(3, "\u00a0")
        compare(editor.text, "one\u00a0two", "a typed no-break space saves as typed")
        verify(editor.differsFromSaved)
    }

    // Undo starts again after a switch, also when the formatted document does not load again.
    function test_switchWithoutEditsClearsUndo() {
        editor.text = "Draft"
        editor.textArea.cursorPosition = editor.textArea.length
        typeText(" edit")
        wait(0)
        verify(editor.textArea.canUndo)
        editor.toggleMode()
        editor.toggleMode()
        verify(!editor.rawMode)
        verify(!editor.textArea.canUndo, "the formatted mode starts with no undo history")
        compare(editor.text, "Draft edit")
    }

    // A note dropped in raw mode links with its title as literal text.
    function test_rawNoteLinkEscapesItsTitle() {
        editor.text = ""
        editor.toggleMode()
        const id = "0123456789abcdef0123456789abcdef"
        verify(editor.insertNoteLink(0, id, "<https://example.test/> *x*"))
        compare(editor.text, "[\\<https://example.test/\\> \\*x\\*](:/" + id + ")")
        editor.toggleMode()
        compare(editor.formatAt(1).link, ":/" + id, "the label is not an autolink")
    }

    // A disabled format button says why on hover and to assistive technology: Bold in a heading,
    // block formats in a code block. The heading button shows that it opens a menu, and the mode
    // button shows its label.
    function test_formatBarExplainsDisabledButtons() {
        editor.text = "# Title\n\nBody text\n\n```\ncode\n```"
        editor.forceActiveFocus()
        editor.textArea.cursorPosition = 2
        const bold = control("formatBold")
        tryVerify(() => !bold.enabled, 5000, "Bold is off in a heading")
        compare(bold.Accessible.description, "Headings are already bold")
        verify(bold.C.ToolTip.text.includes("Headings are already bold"), bold.C.ToolTip.text)
        const italic = control("formatItalic")
        verify(italic.enabled)
        compare(italic.Accessible.description, "", "An enabled button gives no reason")

        const code = editor.textArea.text.indexOf("code")
        editor.textArea.cursorPosition = code + 1
        const bullet = control("formatBulletList")
        tryVerify(() => !bullet.enabled, 5000, "Lists are off in a code block")
        compare(bullet.Accessible.description, "Not available in a code block")

        // The heading button opens a menu, so it shows a down arrow and leaves room for it.
        const heading = control("formatHeading")
        const arrow = heading.indicator
        compare(arrow.source, "go-down-symbolic")
        verify(heading.rightPadding >= arrow.width + Kirigami.Units.smallSpacing, "the label leaves room for the arrow")
        compare(control("formatHeading").indicator.objectName, "formatHeadingArrow")
        // The mode button shows its label while every control fits in one row, and only its icon
        // in a narrow bar, so the format buttons keep their place.
        const mode = control("markdownModeButton")
        bar.width = 4000
        tryCompare(mode, "display", C.AbstractButton.TextBesideIcon)
        bar.width = 200
        tryCompare(mode, "display", C.AbstractButton.IconOnly)
        bar.width = Qt.binding(() => test.width)
    }

    // In raw mode the bar has no formatting commands, the mode button shows the mode, and typed
    // Markdown stays as typed. Ctrl+Shift+M switches the mode.
    function test_rawModeFormatBar() {
        editor.text = "Start"
        editor.forceActiveFocus()
        const mode = control("markdownModeButton")
        verify(mode.enabled)
        verify(!mode.checked)
        verify(control("formatBold").enabled)
        keyClick(Qt.Key_M, Qt.ControlModifier | Qt.ShiftModifier)
        verify(editor.rawMode, "Ctrl+Shift+M switches to raw Markdown")
        verify(mode.enabled)
        verify(mode.checked)
        for (const name of ["formatHeading", "formatBold", "formatItalic", "formatCode", "formatLink",
                            "formatBulletList", "formatOrderedList", "formatTaskList", "formatCodeBlock", "formatTable"])
            verify(!control(name).enabled, name + " is off in raw mode")
        editor.textArea.cursorPosition = editor.textArea.length
        for (const character of " [a](b") {
            keyClick(character)
            wait(0)
        }
        keyClick(")")
        wait(0)
        compare(editor.text, "Start [a](b)", "a typed link stays literal")
        keyClick(Qt.Key_B, Qt.ControlModifier)
        compare(editor.text, "Start [a](b)", "the bold shortcut does nothing in raw mode")
        keyClick(Qt.Key_M, Qt.ControlModifier | Qt.ShiftModifier)
        verify(!editor.rawMode, "Ctrl+Shift+M switches back")
        verify(!mode.checked)
        compare(editor.text, "Start [a](b)")
    }

    // The mode cannot change while a long body loads or while the owner adds files.
    function test_modeToggleWaitsForLoadingAndBusy() {
        const mode = control("markdownModeButton")
        editor.text = "Start\n\n" + longFiller(300 * 1024)
        verify(editor.loading, "a long body loads in runs")
        verify(!editor.canToggleMode)
        verify(!mode.enabled)
        editor.toggleMode()
        verify(!editor.rawMode, "the toggle does nothing while the body loads")
        tryCompare(editor, "loading", false, 30000)
        verify(editor.canToggleMode)
        verify(mode.enabled)
        editor.busy = true
        verify(!editor.canToggleMode)
        verify(!mode.enabled)
        editor.toggleMode()
        verify(!editor.rawMode, "the toggle does nothing while files are added")
        editor.busy = false
        editor.toggleMode()
        verify(editor.rawMode)
        editor.busy = true
        editor.toggleMode()
        verify(editor.rawMode, "raw mode stays while files are added")
    }

    // Find in raw mode searches the Markdown source; matches outside a window do not apply there.
    function test_findInRawMode() {
        editor.text = "Alpha **beta**\n\nGamma alpha"
        editor.toggleMode()
        verify(editor.rawMode)
        const bar = editor.findBar
        compare(bar.outside, null)
        compare(bar.area, editor.textArea)
        keyClick(Qt.Key_F, Qt.ControlModifier)
        verify(bar.opened)
        tryCompare(bar.field, "activeFocus", true)
        typeText("**beta")
        compare(bar.matches.length, 1, "Find matches the Markdown syntax")
        compare(editor.textArea.selectedText, "**beta")
        compare(editor.textArea.selectionStart, "Alpha ".length)
        keyClick(Qt.Key_Escape)
        verify(!bar.opened)
        compare(editor.text, "Alpha **beta**\n\nGamma alpha")
    }

    // A file dropped on raw Markdown goes in as its link on a line of its own at the drop position:
    // ![title](:/id) for an image or a video, [title](:/id) for other files. The position follows
    // text typed while the file is stored.
    function test_rawModeInsertsAttachmentLinks() {
        editor.text = "Alpha beta\nGamma"
        editor.toggleMode()
        const area = editor.textArea
        const image = editor.reserveInsertion(area.text.indexOf("beta"))
        const file = editor.reserveInsertion(area.text.length)
        const first = editor.reserveInsertion(area.text.indexOf("Gamma"))
        area.insert(0, "New ")
        verify(editor.insertResource(image, {id: imageId, title: "whiteboard.png", mime: "image/png"}, whiteboard))
        compare(editor.text, "New Alpha \n![whiteboard.png](:/" + imageId + ")\nbeta\nGamma")
        compare(area.cursorPosition, area.text.indexOf("\nbeta"), "the caret goes after the link")
        verify(editor.insertResource(file, {id: "c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3", title: "warranty.pdf", mime: "application/pdf"}, ""))
        verify(editor.insertResource(first, {id: video.slice(2), title: "tour.webm", mime: "video/webm"}, ""))
        compare(editor.text, "New Alpha \n![whiteboard.png](:/" + imageId + ")\nbeta\n![tour.webm](" + video
                + ")\nGamma\n[warranty.pdf](:/c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3)")
        // A switch ends the reservations of raw mode.
        const stale = editor.reserveInsertion(0)
        editor.toggleMode()
        verify(!editor.insertResource(stale, {id: imageId, title: "x", mime: "image/png"}, ""))
    }

    // A pasted image is attached at the caret, in place of the selection, in both modes. A text
    // paste, and an image with text such as a spreadsheet copy, stay text.
    SignalSpy {
        id: pastes
        target: editor
        signalName: "filesPasted"
    }
    function test_pasteAttachesImages() {
        pastes.clear()
        editor.text = "Alpha beta gamma"
        editor.forceActiveFocus()
        const area = editor.textArea
        area.select(area.text.indexOf("beta"), area.text.indexOf("gamma"))
        sourceText.setClipboardImage("")
        keyClick(Qt.Key_V, Qt.ControlModifier)
        compare(pastes.count, 1, "the image paste is taken")
        const pasted = pastes.signalArguments[0]
        compare(pasted[0].length, 1)
        verify(String(pasted[0][0]).endsWith(".png"), String(pasted[0][0]))
        verify(sourceText.isFile(pasted[0][0]), "the image is written to a file")
        compare(pasted[1], area.text.indexOf("Alpha ") + "Alpha ".length)
        compare(editor.text, "Alpha gamma", "the selection is replaced")

        sourceText.setClipboardImage("A1 B1")
        keyClick(Qt.Key_V, Qt.ControlModifier)
        compare(pastes.count, 1, "an image with text pastes the text")
        compare(editor.text, "Alpha A1 B1gamma")

        sourceText.setClipboardUrls([whiteboard])
        keyClick(Qt.Key_V, Qt.ControlModifier)
        compare(pastes.count, 2, "copied image files are taken")
        compare(pastes.signalArguments[1][0], [whiteboard])

        sourceText.setClipboardUrls([Qt.resolvedUrl("data/attachments/warranty.pdf")])
        keyClick(Qt.Key_V, Qt.ControlModifier)
        compare(pastes.count, 2, "other copied files paste as text")

        editor.toggleMode()
        verify(editor.rawMode)
        sourceText.setClipboardImage("")
        editor.textArea.cursorPosition = 0
        keyClick(Qt.Key_V, Qt.ControlModifier)
        compare(pastes.count, 3, "raw mode takes the image paste too")
        compare(pastes.signalArguments[2][1], 0)
        sourceText.setClipboardText("")
    }

    // The attach button asks the owner for files in both modes.
    SignalSpy {
        id: attachRequests
        target: bar
        signalName: "attachRequested"
    }
    function test_attachButton() {
        attachRequests.clear()
        editor.text = "Start"
        const attach = control("formatAttach")
        const asked = attachRequests
        verify(attach.enabled)
        attach.click()
        compare(asked.count, 1)
        editor.toggleMode()
        verify(attach.enabled, "raw mode can attach")
        attach.click()
        compare(asked.count, 2)
    }

    // A bar too narrow for one row moves its last formatting buttons into the overflow menu, which
    // shows their state and runs them. The mode button stays in the row. The test window is not
    // shown, so the test reads which buttons moved rather than their visibility; tst_connected.qml
    // checks the bar in a window.
    function test_overflowMenu() {
        attachRequests.clear()
        editor.text = "Start"
        const attach = control("formatAttach")
        const codeBlock = control("formatCodeBlock")
        const menu = control("formatOverflowMenu")
        const mode = control("markdownModeButton")
        const moved = () => bar.overflowed.map(button => button.objectName)

        try {
            // The mode button shows only its icon once the row is too narrow for its label.
            bar.width = 1
            const iconModeWidth = mode.implicitWidth
            bar.width = 3 * test.width
            compare(moved(), [], "a wide bar has no overflow menu")
            // One button narrower than the full row: the overflow button takes a slot, so two move.
            verify(waitForPolish(bar))
            const narrowRow = mode.x + iconModeWidth - attach.width - control("formatTable").width
            bar.width = narrowRow
            compare(moved(), ["formatCodeBlock", "formatTable", "formatAttach"], "the last buttons move into the menu")
            bar.width = 1
            verify(!bar.collapsible.some(button => bar.overflowed.indexOf(button) < 0), "every button can move")
            verify(bar.overflowed.indexOf(mode) < 0, "the mode button stays")
            bar.width = narrowRow

            menu.open()
            tryCompare(menu, "opened", true)
            const attachItem = findChild(menu.contentItem, "formatAttachItem")
            const codeBlockItem = findChild(menu.contentItem, "formatCodeBlockItem")
            verify(attachItem && codeBlockItem, "the menu has the moved buttons")
            verify(!findChild(menu.contentItem, "formatTaskListItem"), "the menu has only the moved buttons")
            verify(!attachItem.checkable, "attach is a command")
            verify(codeBlockItem.checkable && !codeBlockItem.checked)
            attachItem.triggered()
            compare(attachRequests.count, 1, "the menu item runs the button")

            editor.textArea.cursorPosition = 0
            codeBlockItem.triggered()
            verify(codeBlock.active, "the code block applies")
            tryCompare(codeBlockItem, "checked", true)
            codeBlockItem.triggered()
            verify(!codeBlock.active, "the code block is removed")
            tryCompare(codeBlockItem, "checked", false)
            menu.close()
            tryCompare(menu, "visible", false)

            bar.width = 3 * test.width
            compare(moved(), [], "a wide bar shows every button again")
        } finally {
            bar.width = Qt.binding(() => test.width)
        }
    }

    // Issue #44: how long a body of more than 1 MB takes to open, to switch in each direction and to
    // take one key in raw mode. The numbers go to the log; ctest prints them with --output-on-failure
    // or -V.
    function test_rawModeLatencyOnALargeBody() {
        const table = "| Name | Value | Note |\n| - | -: | :-: |\n" + Array.from({length: 20}, (_, row) => "| row " + row + " | " + row * 3 + " | `x` |").join("\n")
        const parts = []
        for (let length = 0; length < 1024 * 1024; length += parts[parts.length - 1].length + parts[parts.length - 2].length + 4)
            parts.push(longFiller(16 * 1024), table)
        const body = parts.join("\n\n")
        verify(body.length >= 1024 * 1024)

        let start = Date.now()
        editor.text = body
        tryCompare(editor, "loading", false, 60000)
        const open = Date.now() - start
        verify(editor.windowed)
        verify(editor.findBar.outside !== null, "a windowed body finds matches outside the window")

        start = Date.now()
        editor.toggleMode()
        wait(0)
        const toRaw = Date.now() - start
        verify(editor.rawMode)
        compare(editor.findBar.outside, null, "raw mode shows the whole body, so nothing is outside")
        compare(editor.text, body)

        editor.textArea.cursorPosition = 0
        start = Date.now()
        keyClick("x")
        const key = Date.now() - start
        compare(editor.text, "x" + body)

        start = Date.now()
        editor.toggleMode()
        tryCompare(editor, "loading", false, 60000)
        const toRich = Date.now() - start
        verify(!editor.rawMode)
        compare(editor.text, "x" + body)

        console.log("Raw mode latency (ms) for a body of " + body.length + " characters: open " + open
                    + ", rich to raw " + toRaw + ", one key in raw " + key + ", raw to rich " + toRich)
    }

    function test_loneThematicBreaksShowTheirSource_data() {
        return ["---", "***", "___", "- - -", " *  *  * ", "-----"].map(rule => ({tag: rule, rule: rule}))
    }

    // A thematic break alone between blank lines shows and saves as its source, as other Markdown
    // that the writer cannot write back does.
    function test_loneThematicBreaksShowTheirSource(data) {
        const body = "# Report\n\nBefore\n\n" + data.rule + "\n\nAfter\n\n" + data.rule
        editor.text = body
        compare(shown(), "Report\nBefore\n" + data.rule + "\nAfter\n" + data.rule)
        compare(editor.text, body)
        touch(0)
        compare(editor.text, body, "a document whose text is unchanged writes the body unchanged")
    }

    // Prose of at least `size` characters: paragraphs, a heading, a list and a code block in turn.
    function longFiller(size) {
        const parts = []
        let length = 0
        for (let index = 0; length < size; ++index) {
            const part = index % 40 === 0 ? "## Part " + index
                : index % 40 === 13 ? "1. first " + index + "\n2. second\n3. third"
                : index % 40 === 27 ? "```js\nlet value = " + index + "\n```"
                : "Paragraph " + index + " has **bold** and _emphasis_ and a [link](https://example.com/" + index + ")."
            parts.push(part)
            length += part.length + 2
        }
        return parts.join("\n\n")
    }

    function test_longBodiesLoadInRunsAndSaveByteForByte_data() {
        return test_untouchedBodiesSaveByteForByte_data()
    }

    // JOPL-0212: a long body loads on a worker thread and then in runs between frames. It takes no
    // edits until it has loaded, and it saves byte for byte, with every construct at its start and end.
    function test_longBodiesLoadInRunsAndSaveByteForByte(data) {
        const body = data.body + "\n\n" + longFiller(300 * 1024) + "\n\n" + data.body
        editor.text = body
        verify(editor.loading, "a long body loads in runs")
        verify(editor.textArea.readOnly, "the text takes no edits while it loads")
        compare(editor.text, body)
        tryCompare(editor, "loading", false, 30000)
        verify(!editor.textArea.readOnly)
        // The runs go in after the caret, and the body opens at its start all the same (JOPL-0181).
        compare(editor.textArea.cursorPosition, 0)
        compare((editor.textArea.parent.parent as Flickable).contentY, 0)
        // An unclosed fence at the start makes the rest of the body code.
        if (data.tag !== "unclosed fence")
            verify(shown().includes("Paragraph 1 has bold"), "the text shows formatted")
        compare(editor.text, body)
        touch(0)
        tryCompare(editor, "text", body, 5000, "a document whose text is unchanged writes the body unchanged")
        touch(editor.textArea.length)
        tryCompare(editor, "text", body)
        rawRoundTrips(body, 1)
    }

    // JOPL-0212: an edit of a long body writes again only what it changed, and Undo takes it back.
    function test_longBodyEditsWriteOnlyTheirSegment() {
        const body = "# Start\n\n" + longFiller(300 * 1024) + "\n\nLast words here."
        editor.text = body
        tryCompare(editor, "loading", false, 30000)
        verify(new Set(tokenColours("let value = 27")).size >= 2, "code that loaded in runs is coloured (#33)")
        editor.textArea.cursorPosition = positionOf("Part 40")
        typeText("New ")
        const heading = body.replace("## Part 40\n", "## New Part 40\n")
        tryCompare(editor, "text", heading, 5000)
        // An item of an ordered list numbers from the list.
        editor.textArea.insert(positionOf("second"), "the ")
        const item = heading.replace("2. second", "2. the second")
        tryCompare(editor, "text", item, 5000)
        // The end of the body is outside the window until Ctrl+End moves the window there (JOPL-0216).
        keyClick(Qt.Key_End, Qt.ControlModifier)
        editor.textArea.insert(positionOf("Last words"), "The ")
        tryCompare(editor, "text", item.replace("Last words", "The Last words"), 5000)
        editor.textArea.undo()
        editor.textArea.undo()
        tryCompare(editor, "text", heading, 5000)
    }

    function markdownDocument() {
        const document = findChild(editor, "markdownDocument")
        verify(document)
        return document
    }

    function test_longDraftDetectsSameLengthEdits() {
        const body = "Original note.\n\n" + longFiller(270 * 1024)
        editor.savedText = body
        editor.text = body
        tryCompare(editor, "loading", false, 30000)
        compare(editor.differsFromSaved, false)

        editor.textArea.select(0, 1)
        keyClick("o")
        tryCompare(editor, "text", "o" + body.slice(1), 5000)
        compare(editor.differsFromSaved, true)
        editor.textArea.undo()
        tryCompare(editor, "text", body, 5000)
        compare(editor.differsFromSaved, false)
        editor.savedText = ""
    }

    // The scroll bar of a long body stays off for a short body and in raw mode. The KDE style shows a
    // scroll bar from its size and policy, whatever its `visible` binding says, and that bar covered
    // the bar of the view: a drag moved it and did not scroll the text.
    function test_noteBarIsOffUnlessWindowed() {
        const bar = findChild(editor, "markdownEditorNoteBar")
        let body = ""
        for (let line = 0; line < 400; ++line)
            body += "Line " + line + " of a body that is longer than the view.\n\n"
        editor.text = body
        tryCompare(editor, "loading", false, 30000)
        verify(!editor.windowed)
        verify(bar.size < 1, "the size alone would show the bar in the KDE style")
        compare(bar.policy, C.ScrollBar.AlwaysOff, "a short body scrolls with the bar of its view")
        editor.toggleMode()
        verify(editor.rawMode)
        compare(bar.policy, C.ScrollBar.AlwaysOff, "raw mode scrolls with the bar of its view")
    }

    // JOPL-0216: a long body is edited in a window of chunks near the view. The window follows the
    // view, Ctrl+Home and Ctrl+End go to the ends of the body, and the text outside the window saves
    // byte for byte.
    function test_longBodyWindowFollowsTheView() {
        failOnWarning(/moving the window changed/)
        const body = "# Start\n\n" + longFiller(600 * 1024) + "\n\nLast words here."
        editor.text = body
        tryCompare(editor, "loading", false, 30000)
        const document = markdownDocument()
        verify(editor.windowed)
        compare(document.charactersBefore, 0)
        verify(document.charactersAfter > 0)
        verify(editor.textArea.length < body.length / 4, "the document holds a window of the body")
        verify(!shown().includes("Last words"))
        const bar = findChild(editor, "markdownEditorNoteBar")
        tryVerify(() => editor.charHeight > 0 && bar.size < 0.25, 5000, "the scroll bar spans the whole body")
        compare(bar.policy, C.ScrollBar.AsNeeded, "a long body scrolls with the bar of the whole body")

        // Scrolling to the end of the window moves the window on, and the text in view stays.
        const flickable = editor.textArea.parent.parent as Flickable
        flickable.contentY = flickable.contentHeight - flickable.height
        const before = editor.textArea.positionAt(editor.textArea.leftPadding, flickable.contentY)
        const line = shown().slice(before, shown().indexOf("\n", before))
        tryVerify(() => document.charactersBefore > 0, 5000, "the window moves with the view")
        const now = editor.textArea.positionAt(editor.textArea.leftPadding, flickable.contentY + 1)
        verify(shown().slice(now).startsWith(line) || shown().slice(now - line.length, now + line.length).includes(line),
               "the line at the top of the view stays there: " + line)
        verify(flickable.contentY + flickable.height < flickable.contentHeight - flickable.height, "the view can go on")
        compare(editor.text, body)

        keyClick(Qt.Key_End, Qt.ControlModifier)
        compare(document.charactersAfter, 0)
        verify(shown().endsWith("Last words here."))
        compare(editor.textArea.cursorPosition, editor.textArea.length)
        compare(editor.text, body)
        keyClick("!")
        tryCompare(editor, "text", body + "!", 5000)

        keyClick(Qt.Key_Home, Qt.ControlModifier)
        compare(document.charactersBefore, 0)
        compare(editor.textArea.cursorPosition, 0)
        compare(flickable.contentY, 0)
        verify(shown().startsWith("Start"))
        keyClick("X")
        const edited = "# XStart" + body.slice("# Start".length) + "!"
        tryCompare(editor, "text", edited, 5000)

        // One Undo takes back an edit and the window move before it, so each Undo changes the text.
        editor.textArea.undo()
        tryCompare(editor, "text", body + "!", 5000)
        editor.textArea.undo()
        tryCompare(editor, "text", body, 5000)
        verify(shown().endsWith("Last words here."), "Undo moves the window back to the edit")
        verify(!editor.textArea.canUndo)
        editor.textArea.redo()
        tryCompare(editor, "text", body + "!", 5000)
        editor.textArea.redo()
        tryCompare(editor, "text", edited, 5000)
        verify(shown().startsWith("XStart"))

        // The scroll bar reaches the middle of the body.
        editor.scrollTo(0.5)
        verify(document.charactersBefore > 0 && document.charactersAfter > 0)
        compare(editor.text, edited)
        touch(0)
        touch(editor.textArea.length)
        tryCompare(editor, "text", edited, 5000, "untouched chunks save byte for byte")
    }

    function test_windowedBodiesSaveByteForByte_data() {
        return test_untouchedBodiesSaveByteForByte_data()
    }

    // JOPL-0226: a body edited in a window saves the chunks that no edit changed byte for byte, wherever
    // the window moves. Each construct comes again every few kilobytes, so the chunks start and end
    // next to all of them.
    function test_windowedBodiesSaveByteForByte(data) {
        const parts = []
        for (let index = 0; index < 90; ++index)
            parts.push(longFiller(3 * 1024), data.body)
        const body = parts.join("\n\n")
        editor.text = body
        tryCompare(editor, "loading", false, 30000)
        verify(editor.windowed, "a long body is edited in a window")
        const document = markdownDocument()
        const flickable = editor.textArea.parent.parent as Flickable
        compare(editor.text, body)
        touch(0)
        tryCompare(editor, "text", body, 5000, "the window at the start writes its chunks unchanged")

        // The window moves on, one or two chunks at a time, to the end of the body.
        for (let step = 0; step < 300 && document.charactersAfter > 0; ++step) {
            flickable.contentY = flickable.contentHeight - flickable.height
            wait(0)
            wait(0)
        }
        compare(document.charactersAfter, 0, "scrolling reaches the end of the body")
        compare(editor.text, body)
        touch(editor.textArea.length)
        tryCompare(editor, "text", body, 5000, "the window at the end writes its chunks unchanged")

        // Jumps load the window from the chunks' Markdown.
        keyClick(Qt.Key_Home, Qt.ControlModifier)
        compare(document.charactersBefore, 0)
        touch(0)
        tryCompare(editor, "text", body, 5000)
        editor.scrollTo(0.5)
        verify(document.charactersBefore > 0 && document.charactersAfter > 0)
        touch(Math.floor(editor.textArea.length / 2))
        tryCompare(editor, "text", body, 5000, "the window in the middle writes its chunks unchanged")
        keyClick(Qt.Key_End, Qt.ControlModifier)
        compare(document.charactersAfter, 0)
        touch(editor.textArea.length)
        tryCompare(editor, "text", body, 5000)
        rawRoundTrips(body, 1)
    }

    // JOPL-0216: scrolling can take the caret's text out of the window. The next key acts at the caret,
    // as in a short note, and the window moves back to it.
    function test_keyAfterScrollingGoesToTheCaret() {
        failOnWarning(/moving the window changed/)
        const body = "# Start\n\n" + longFiller(600 * 1024) + "\n\nLast words here."
        editor.text = body
        tryCompare(editor, "loading", false, 30000)
        const document = markdownDocument()
        const flickable = editor.textArea.parent.parent as Flickable
        editor.textArea.cursorPosition = positionOf("Paragraph 60 ")
        for (let step = 0; step < 4; ++step) {
            flickable.contentY = flickable.contentHeight - flickable.height
            wait(0)
            wait(0)
        }
        verify(document.charactersBefore > 20 * 1024, "the window moved on")
        verify(!shown().includes("Paragraph 60 "))
        compare(editor.text, body)
        keyClick("Z")
        // The edited paragraph is written again, so its emphasis uses the editor's markers.
        tryCompare(editor, "text", body.replace("Paragraph 60 has **bold** and _emphasis_", "ZParagraph 60 has **bold** and *emphasis*"), 5000)
        verify(shown().includes("ZParagraph 60 has"))
        compare(editor.textArea.cursorPosition, positionOf("ZParagraph 60 ") + 1)

        // A caret placed after the move stays where it was placed. The window that the key moved to is
        // small and grows as the view scrolls on, before its first chunks leave (JOPL-0226).
        for (let step = 0; step < 60 && shown().includes("ZParagraph 60 "); ++step) {
            flickable.contentY = flickable.contentHeight - flickable.height
            wait(0)
            wait(0)
        }
        verify(!shown().includes("ZParagraph 60 "), "the edited text left the window")
        for (let step = 0; step < 3; ++step) {
            flickable.contentY = flickable.contentHeight - flickable.height
            wait(0)
            wait(0)
        }
        editor.textArea.cursorPosition = editor.textArea.length - 1
        keyClick("Q")
        tryVerify(() => editor.text.length === body.length + 2, 5000)
        verify(editor.text.includes("ZParagraph 60 has"))
        verify(shown().includes("Q"))
    }

    // JOPL-0216: find counts the matches outside the window, and going to one moves the window to it.
    function test_findOutsideTheWindow() {
        failOnWarning(/moving the window changed/)
        const body = "A needle first.\n\n" + longFiller(400 * 1024) + "\n\nThe last needle."
        editor.text = body
        tryCompare(editor, "loading", false, 30000)
        const document = markdownDocument()
        verify(!shown().includes("last needle"))
        keyClick(Qt.Key_F, Qt.ControlModifier)
        const bar = editor.findBar
        typeText("needle")
        compare(bar.matches.length, 1)
        compare(bar.total, 2)
        compare(findChild(bar, "findStatus").text, "1 of 2")
        compare(editor.textArea.selectedText, "needle")

        keyClick(Qt.Key_Return)
        compare(findChild(bar, "findStatus").text, "2 of 2")
        compare(editor.textArea.selectedText, "needle")
        verify(document.charactersBefore > 0)
        verify(shown().slice(editor.textArea.selectionStart - 9).startsWith("The last needle"))
        keyClick(Qt.Key_Return)
        compare(findChild(bar, "findStatus").text, "1 of 2", "next wraps to the first match")
        compare(document.charactersBefore, 0)
        keyClick(Qt.Key_Return, Qt.ShiftModifier)
        compare(findChild(bar, "findStatus").text, "2 of 2", "previous wraps to the last match")

        bar.field.selectAll()
        typeText("Paragraph 1 has")
        compare(bar.total, 1)
        bar.field.selectAll()
        typeText("missing words")
        compare(findChild(bar, "findStatus").text, "No matches")
        keyClick(Qt.Key_Escape)
        compare(editor.text, body, "find leaves the body as it was")
    }

    // Moves the window of a long body away from its start: by scrolling to the end of the view, with
    // Ctrl+End, or with find.
    function moveWindowAway(how) {
        const document = markdownDocument()
        if (how === "scroll") {
            const flickable = editor.textArea.parent.parent as Flickable
            for (let step = 0; step < 4; ++step) {
                flickable.contentY = flickable.contentHeight - flickable.height
                wait(0)
                wait(0)
            }
        } else if (how === "ctrl+end") {
            keyClick(Qt.Key_End, Qt.ControlModifier)
        } else {
            keyClick(Qt.Key_F, Qt.ControlModifier)
            typeText("Last words")
            if (document.charactersBefore === 0)
                keyClick(Qt.Key_Return)
            keyClick(Qt.Key_Escape)
        }
        verify(document.charactersBefore > 0, "the window moved")
    }

    function test_redoAfterWindowMove_data() {
        return [{tag: "scroll", how: "scroll"}, {tag: "ctrl+end", how: "ctrl+end"}, {tag: "find", how: "find"}]
    }

    // JOPL-0228: Redo after the window of a long body moves brings the edit back, as in a short note.
    function test_redoAfterWindowMove(data) {
        failOnWarning(/moving the window changed/)
        const body = "# Start\n\n" + longFiller(600 * 1024) + "\n\nLast words here."
        const edited = "# XStart" + body.slice("# Start".length)
        editor.text = body
        tryCompare(editor, "loading", false, 30000)
        editor.textArea.cursorPosition = 0
        keyClick("X")
        tryCompare(editor, "text", edited, 5000)
        editor.textArea.undo()
        tryCompare(editor, "text", body, 5000)
        verify(editor.textArea.canRedo)
        moveWindowAway(data.how)
        compare(editor.text, body)
        verify(editor.textArea.canRedo, "the window move keeps Redo")
        verify(!editor.textArea.canUndo, "the window move is no Undo step")
        editor.textArea.redo()
        tryCompare(editor, "text", edited, 5000)
        verify(shown().startsWith("XStart"), "Redo shows the edit")
        verify(!editor.textArea.canRedo)
        editor.textArea.undo()
        tryCompare(editor, "text", body, 5000)
        editor.textArea.redo()
        tryCompare(editor, "text", edited, 5000)
    }

    function test_undoEndsAfterKeptRedo_data() {
        return test_redoAfterWindowMove_data()
    }

    // JOPL-0231: after a step that a window move kept is redone and undone, Undo is at the bottom of
    // the history, as in a short note. The editor's Undo action (the text area's context menu) reads
    // canUndo, so it is disabled.
    function test_undoEndsAfterKeptRedo(data) {
        failOnWarning(/moving the window changed/)
        const body = "# Start\n\n" + longFiller(600 * 1024) + "\n\nLast words here."
        const edited = "# XStart" + body.slice("# Start".length)
        editor.text = body
        tryCompare(editor, "loading", false, 30000)
        editor.textArea.cursorPosition = 0
        keyClick("X")
        tryCompare(editor, "text", edited, 5000)
        editor.textArea.undo()
        tryCompare(editor, "text", body, 5000)
        moveWindowAway(data.how)
        editor.textArea.redo()
        tryCompare(editor, "text", edited, 5000)
        editor.textArea.undo()
        tryCompare(editor, "text", body, 5000)
        // Steps that only move the window run after the event loop turns.
        wait(0)
        wait(0)
        compare(editor.text, body)
        verify(!editor.textArea.canUndo, "Undo is at the bottom of the history")
        verify(editor.textArea.canRedo)
        editor.textArea.redo()
        tryCompare(editor, "text", edited, 5000)
        editor.textArea.undo()
        tryCompare(editor, "text", body, 5000)
        wait(0)
        wait(0)
        verify(!editor.textArea.canUndo, "Undo is at the bottom of the history after a second Redo")
    }

    // JOPL-0228: Undo and Redo across several edits and window moves give the text that they give in
    // a short note, and a new edit ends Redo.
    function test_undoAndRedoAcrossWindowMoves() {
        failOnWarning(/moving the window changed/)
        const body = "# Start\n\n" + longFiller(600 * 1024) + "\n\nLast words here."
        const first = "# XStart" + body.slice("# Start".length)
        const second = "# YXStart" + body.slice("# Start".length)
        const third = second + "!"
        editor.text = body
        tryCompare(editor, "loading", false, 30000)
        const document = markdownDocument()
        editor.textArea.cursorPosition = 0
        keyClick("X")
        wait(0)
        editor.textArea.cursorPosition = 0
        keyClick("Y")
        tryCompare(editor, "text", second, 5000)
        keyClick(Qt.Key_End, Qt.ControlModifier)
        keyClick("!")
        tryCompare(editor, "text", third, 5000)

        // Undo with more to undo, a move, then Redo.
        editor.textArea.undo()
        tryCompare(editor, "text", second, 5000)
        keyClick(Qt.Key_Home, Qt.ControlModifier)
        compare(document.charactersBefore, 0)
        editor.textArea.undo()
        tryCompare(editor, "text", first, 5000)
        keyClick(Qt.Key_End, Qt.ControlModifier)
        verify(document.charactersBefore > 0)
        editor.textArea.redo()
        tryCompare(editor, "text", second, 5000)
        editor.textArea.redo()
        tryCompare(editor, "text", third, 5000)
        verify(!editor.textArea.canRedo)

        // Undo all, moves between steps, then Redo all and Undo all again.
        editor.textArea.undo()
        tryCompare(editor, "text", second, 5000)
        editor.textArea.undo()
        tryCompare(editor, "text", first, 5000)
        keyClick(Qt.Key_End, Qt.ControlModifier)
        editor.textArea.undo()
        tryCompare(editor, "text", body, 5000)
        verify(!editor.textArea.canUndo)
        keyClick(Qt.Key_End, Qt.ControlModifier)
        keyClick(Qt.Key_Home, Qt.ControlModifier)
        keyClick(Qt.Key_End, Qt.ControlModifier)
        editor.textArea.redo()
        tryCompare(editor, "text", first, 5000)
        keyClick(Qt.Key_End, Qt.ControlModifier)
        editor.textArea.redo()
        tryCompare(editor, "text", second, 5000)
        editor.textArea.redo()
        tryCompare(editor, "text", third, 5000)
        verify(!editor.textArea.canRedo)
        editor.textArea.undo()
        tryCompare(editor, "text", second, 5000)
        editor.textArea.undo()
        tryCompare(editor, "text", first, 5000)
        editor.textArea.undo()
        tryCompare(editor, "text", body, 5000)

        // A new edit after Undo ends Redo, as in a short note.
        editor.textArea.redo()
        tryCompare(editor, "text", first, 5000)
        editor.textArea.undo()
        tryCompare(editor, "text", body, 5000)
        keyClick(Qt.Key_End, Qt.ControlModifier)
        keyClick("?")
        tryCompare(editor, "text", body + "?", 5000)
        verify(!editor.textArea.canRedo)
    }

    // A body that starts with a table shows formatted, as it does after a paragraph, and so do the
    // blocks after a table (JOPL-0180).
    function test_tableFirstShowsFormatted() {
        const body = "| A | B |\n| - | - |\n| 1 | 2 |\n\n```sh\nls\n```\n\nSee <b>bold</b> here."
        editor.text = body
        compare(shown().indexOf("|"), -1, "table markup does not show")
        compare(shown().indexOf("```"), -1, "the fence does not show")
        const cell = editor.formatAt(positionOf("1"))
        verify(cell.table)
        verify(!cell.source)
        verify(editor.formatAt(positionOf("ls")).codeBlock)
        verify(editor.formatAt(positionOf("<b>")).source)
        verify(!editor.formatAt(positionOf("See")).source)
        compare(editor.text, body)
        editor.textArea.insert(positionOf("ls") + 2, " -l")
        compare(editor.text, "| A | B |\n| - | - |\n| 1 | 2 |\n\n```sh\nls -l\n```\n\nSee <b>bold</b> here.",
                "an edit elsewhere keeps the table as written")
    }

    // Tables (issue: table editing): insert, change and move in a GFM table from the editor.
    function test_insertTable() {
        editor.text = "Intro"
        editor.textArea.cursorPosition = positionOf("Intro") + 2
        editor.insertTable(2, 3)
        verify(editor.formatAt(editor.textArea.cursorPosition).table, "the caret is in the new table")
        compare(editor.tableAt().rows, 3)
        compare(editor.tableAt().columns, 3)
        compare(editor.tableAt().firstRow, 0)
        typeText("Name")
        verify(editor.formatAt(positionOf("Name")).bold, "the header row shows bold, as a loaded one does")
        keyClick(Qt.Key_Tab)
        typeText("Qty")
        keyClick(Qt.Key_Tab)
        typeText("Note")
        keyClick(Qt.Key_Tab)
        typeText("pen")
        keyClick(Qt.Key_Tab)
        typeText("2")
        compare(editor.text, "Intro\n\n| Name | Qty | Note |\n| --- | --- | --- |\n| pen | 2 |  |\n|  |  |  |")
        // A saved table loads again as the same table.
        const saved = editor.text
        editor.text = saved
        editor.textArea.cursorPosition = positionOf("pen")
        compare(editor.tableAt().rows, 3)
        touch(positionOf("pen"))
        compare(editor.text, saved)
    }

    function test_insertTableRefusedInTableAndQuote() {
        editor.text = "| A | B |\n| - | - |\n| 1 | 2 |\n\n> quoted"
        editor.textArea.cursorPosition = positionOf("1")
        editor.insertTable(1, 1)
        compare(editor.text, "| A | B |\n| - | - |\n| 1 | 2 |\n\n> quoted")
        editor.textArea.cursorPosition = positionOf("quoted")
        editor.insertTable(1, 1)
        compare(editor.text, "| A | B |\n| - | - |\n| 1 | 2 |\n\n> quoted")
    }

    function test_insertTableLeavesAList() {
        editor.text = "- item"
        editor.textArea.cursorPosition = positionOf("item") + 4
        editor.insertTable(1, 2)
        typeText("A")
        compare(editor.text, "- item\n\n| A |  |\n| --- | --- |\n|  |  |")
    }

    function test_tableRowsAndColumns() {
        editor.text = "| A | B |\n| - | - |\n| 1 | 2 |"
        editor.textArea.cursorPosition = positionOf("1")
        editor.editTable("rowBelow")
        typeText("3")
        verify(!editor.formatAt(positionOf("3")).bold, "a body row shows plain text")
        compare(editor.text, "| A | B |\n| --- | --- |\n| 1 | 2 |\n| 3 |  |")
        editor.textArea.cursorPosition = positionOf("A")
        editor.editTable("rowAbove")
        compare(editor.tableAt().firstRow, 1, "no row goes above the header row")
        editor.textArea.cursorPosition = positionOf("B")
        editor.editTable("columnAfter")
        typeText("C")
        editor.textArea.cursorPosition = positionOf("A")
        editor.editTable("columnBefore")
        compare(editor.text, "|  | A | B | C |\n| --- | --- | --- | --- |\n|  |  |  |  |\n|  | 1 | 2 |  |\n|  | 3 |  |  |")
        verify(editor.formatAt(positionOf("C")).bold, "a new column's header shows bold")
        editor.textArea.select(positionOf("1"), positionOf("3") + 1)
        editor.editTable("removeRows")
        editor.textArea.cursorPosition = positionOf("C")
        editor.editTable("removeColumns")
        compare(editor.text, "|  | A | B |\n| --- | --- | --- |\n|  |  |  |")
        editor.editTable("undefinedAction")
        compare(editor.text, "|  | A | B |\n| --- | --- | --- |\n|  |  |  |")
        editor.textArea.cursorPosition = positionOf("A")
        editor.editTable("removeTable")
        compare(editor.text, "")
        verify(!editor.formatAt(editor.textArea.cursorPosition).table)
    }

    function test_removeLastRowRemovesTable() {
        editor.text = "Before\n\n| A |\n| - |\n| 1 |\n\nAfter"
        editor.textArea.select(positionOf("A"), positionOf("1") + 1)
        editor.editTable("removeRows")
        compare(editor.text, "Before\n\nAfter")
        editor.textArea.undo()
        compare(editor.text, "Before\n\n| A |\n| - |\n| 1 |\n\nAfter", "one Undo brings the table back")
    }

    function test_tableColumnAlignment() {
        editor.text = "| A | B | C |\n| - | - | - |\n| 1 | 2 | 3 |"
        editor.textArea.cursorPosition = positionOf("1")
        editor.editTable("alignRight")
        compare(editor.tableAt().alignment, "right")
        editor.textArea.select(positionOf("B"), positionOf("3"))
        editor.editTable("alignCenter")
        compare(editor.tableAt().alignment, "center")
        editor.textArea.select(positionOf("A"), positionOf("3"))
        compare(editor.tableAt().alignment, "mixed")
        compare(editor.text, "| A | B | C |\n| --: | :-: | :-: |\n| 1 | 2 | 3 |")
        editor.textArea.cursorPosition = positionOf("C")
        editor.editTable("alignDefault")
        editor.textArea.cursorPosition = positionOf("A")
        editor.editTable("alignLeft")
        compare(editor.text, "| A | B | C |\n| :-- | :-: | --- |\n| 1 | 2 | 3 |")
    }

    function test_tableKeys() {
        editor.text = "| A | B |\n| - | - |\n| 1 | 2 |\n\nAfter"
        editor.textArea.cursorPosition = positionOf("A") + 1
        keyClick(Qt.Key_Tab)
        compare(editor.textArea.selectedText, "B", "Tab selects the next cell")
        keyClick(Qt.Key_Tab)
        compare(editor.textArea.selectedText, "1", "Tab goes on to the next row")
        keyClick(Qt.Key_Tab, Qt.ShiftModifier)
        compare(editor.textArea.selectedText, "B", "Shift+Tab goes back")
        editor.textArea.cursorPosition = positionOf("2") + 1
        keyClick(Qt.Key_Tab)
        compare(editor.tableAt().rows, 3, "Tab in the last cell adds a row")
        compare(editor.tableAt().firstColumn, 0)
        typeText("x")
        keyClick(Qt.Key_Return)
        typeText("y")
        compare(editor.text, "| A | B |\n| --- | --- |\n| 1 | 2 |\n| x |  |\n| y |  |\n\nAfter",
                "Return goes to the cell below and adds a row in the last row")
        // Out of a table, Tab and Return do what they did.
        editor.textArea.cursorPosition = positionOf("After") + 5
        keyClick(Qt.Key_Return)
        verify(!editor.formatAt(editor.textArea.cursorPosition).table)
    }

    // The table button inserts a table outside one and opens the table menu in one.
    function test_tableButtonAndMenu() {
        editor.text = "Intro"
        editor.textArea.cursorPosition = 2
        const button = control("formatTable")
        const menu = control("formatTableMenu")
        verify(button.enabled && !button.checked)
        button.clicked()
        verify(editor.formatAt(editor.textArea.cursorPosition).table, "the button inserted a table")
        compare(editor.text, "Intro\n\n|  |  |  |\n| --- | --- | --- |\n|  |  |  |\n|  |  |  |")
        tryCompare(button, "checked", true)
        button.clicked()
        tryCompare(menu, "opened", true)
        verify(!findChild(menu.contentItem, "formatTableRowAbove").enabled, "no row goes above the header row")
        verify(findChild(menu.contentItem, "formatTableAlignDefault").checked)
        findChild(menu.contentItem, "formatTableAlignCenter").triggered()
        menu.close()
        tryCompare(menu, "visible", false)
        compare(editor.text, "Intro\n\n|  |  |  |\n| :-: | --- | --- |\n|  |  |  |\n|  |  |  |")
        button.clicked()
        tryCompare(menu, "opened", true)
        verify(findChild(menu.contentItem, "formatTableAlignCenter").checked, "the menu shows the column's alignment")
        findChild(menu.contentItem, "formatTableRemove").triggered()
        menu.close()
        tryCompare(menu, "visible", false)
        compare(editor.text, "Intro")
        // No table goes in a quote or a code block.
        editor.text = "> quoted\n\n```\ncode\n```"
        editor.textArea.cursorPosition = positionOf("quoted")
        tryCompare(button, "enabled", false)
        editor.textArea.cursorPosition = positionOf("code")
        tryCompare(button, "enabled", false)
    }

    // The items with the object name under the item. The test window is not shown, so no item is visible.
    function framesIn(item, name, found = []) {
        if (item.objectName === name)
            found.push(item)
        for (const child of item.children)
            framesIn(child, name, found)
        return found
    }

    // Qt Quick draws a table as a one-colour grid, so the table has no border of its own and
    // NoteTableFrames draws the outline, the header fill and rule, stripes and row rules behind the
    // text, where the cells are.
    function test_tableFrames() {
        const style = editor.noteStyle
        editor.text = "Intro\n\n| Head | Other |\n| --- | --- |\n| one | 1 |\n| two | 2 |\n| three | 3 |"
        const area = editor.textArea
        let tables = []
        tryVerify(() => (tables = framesIn(area, "tableFrame")).length === 1, 5000, "one table frame")
        const table = tables[0]
        compare(style.presentationOf(area.textDocument, "one").tableBorder, 0, "Qt Quick draws no grid")
        // QTextCharFormat::AlignMiddle
        compare(style.presentationOf(area.textDocument, "one").cellVerticalAlignment, 3, "cell text is in the middle of its row")
        compare(table.modelData.rows.length, 4)
        // The frame holds every cell's text, inside the cell padding.
        for (const text of ["Head", "Other", "one", "3"]) {
            const box = area.positionToRectangle(positionOf(text))
            const inFrame = table.mapFromItem(area, box.x, box.y)
            verify(inFrame.x >= style.tableCellSidePadding - 1 && inFrame.x < table.width, text + " is inside the table: " + inFrame.x)
            verify(inFrame.y >= 0 && inFrame.y + box.height <= table.height, text + " is inside the table: " + inFrame.y)
        }
        // Each row holds its own text.
        const rows = table.modelData.rows
        for (const [index, text] of ["Head", "one", "two", "three"].entries()) {
            const box = area.positionToRectangle(positionOf(text))
            const top = box.y - area.topPadding
            verify(top >= rows[index].y && top + box.height <= rows[index].y + rows[index].height,
                   text + " is in row " + index)
        }
        const header = framesIn(table, "tableHeaderFill")
        compare(header.length, 1)
        verify(Qt.colorEqual(header[0].color, style.tableHeaderBackground))
        const fills = framesIn(table, "tableRow").map(row => row.color)
        verify(Qt.colorEqual(fills[0], "transparent") && Qt.colorEqual(fills[1], style.tableStripeBackground)
               && Qt.colorEqual(fills[2], "transparent"), "every other body row is striped, from the second")
        compare(framesIn(table, "tableHeaderRule").length, 1)
        compare(framesIn(table, "tableRowRule").length, 2, "a rule between body rows, none under the last")
        compare(framesIn(table, "tableOutline").length, 1)
        // The frame follows an edit that adds a row.
        area.cursorPosition = positionOf("three")
        editor.editTable("rowBelow")
        tryVerify(() => framesIn(area, "tableFrame")[0]?.modelData.rows.length === 5, 5000, "the frame follows a new row")
        compare(editor.text, "Intro\n\n| Head | Other |\n| --- | --- |\n| one | 1 |\n| two | 2 |\n| three | 3 |\n|  |  |",
                "the table chrome adds nothing to the Markdown")
    }

    // The space between the first line, "Intro", and the first table.
    function gapAboveTable() {
        const area = editor.textArea
        const box = area.positionToRectangle(positionOf("Intro"))
        return framesIn(area, "tableFrame")[0].y - (box.y - area.topPadding + box.height)
    }

    // A table has the paragraph gap above and below it, whatever is next to it (issue #104). Qt draws
    // the bottom margin of the block before a table below the table.
    function test_tableSpacing_data() {
        return [
            {tag: "between paragraphs", before: "Intro\n\n", after: "\n\nEnd"},
            {tag: "at the start", before: "", after: "\n\nEnd"},
            {tag: "after a list", before: "- Intro\n\n", after: "\n\nEnd"},
            {tag: "after a heading", before: "## Intro\n\n", after: "\n\nEnd"},
            {tag: "after a code block", before: "```\nIntro\n```\n\n", after: "\n\nEnd", code: true},
            {tag: "before a heading", before: "Intro\n\n", after: "\n\n## End", heading: true},
        ]
    }
    function test_tableSpacing(data) {
        const style = editor.noteStyle
        const area = editor.textArea
        const markdown = data.before + "| Head | Other |\n| --- | --- |\n| one | 1 |" + data.after
        editor.text = markdown
        let table = null
        tryVerify(() => (table = framesIn(area, "tableFrame")[0]) !== undefined, 5000, "one table frame")
        const gapBelow = () => area.positionToRectangle(positionOf("End")).y - area.topPadding - table.y - table.height
        if (data.before)
            tryVerify(() => Math.abs(gapAboveTable() - (data.code ? style.codeInsetY + style.sectionSpacing : style.paragraphSpacing)) < 1,
                      5000, "the gap above: " + gapAboveTable())
        else
            fuzzyCompare(table.y, 0, 0.01, "no gap above a table at the start")
        tryVerify(() => Math.abs(gapBelow() - (data.heading ? style.sectionSpacing : style.paragraphSpacing)) < 1,
                  5000, "the gap below: " + gapBelow())
        compare(editor.text, markdown, "the spacing adds nothing to the Markdown")
    }

    // Two tables in a row have one paragraph gap between them, and typing above a table at the start
    // gives it its gap.
    function test_tableSpacingFollowsEdits() {
        const style = editor.noteStyle
        const area = editor.textArea
        const table = "| A | B |\n| --- | --- |\n| 1 | 2 |"
        editor.text = table + "\n\n" + table
        let tables = []
        tryVerify(() => (tables = framesIn(area, "tableFrame")).length === 2, 5000, "two table frames")
        fuzzyCompare(tables[1].y - tables[0].y - tables[0].height, style.paragraphSpacing, 0.01)
        fuzzyCompare(tables[0].y, 0, 0.01)
        area.insert(0, "Intro")
        tryVerify(() => Math.abs(gapAboveTable() - style.paragraphSpacing) < 1, 5000,
                  "the gap above after typing: " + gapAboveTable())
        compare(editor.text, "Intro\n\n" + table + "\n\n" + table)
    }

    // Cells have the theme's large spacing above and below their text, and the rules between rows are
    // fainter than the rule under the header (issue #104).
    function test_tableRowsAreReadable() {
        const style = editor.noteStyle
        const area = editor.textArea
        editor.text = "| No. | Title |\n| --- | --- |\n| 1 | " + "A long title that wraps. ".repeat(8).trim() + " |\n| 2 | Short |"
        let table = null
        tryVerify(() => (table = framesIn(area, "tableFrame")[0]) !== undefined, 5000, "one table frame")
        const rows = table.modelData.rows
        for (const [index, text] of [[1, "1"], [2, "Short"]]) {
            const box = area.positionToRectangle(positionOf(text))
            const above = box.y - area.topPadding - rows[index].y
            const below = rows[index].height - above - box.height
            fuzzyCompare(above, below, 1, text + " is in the middle of its row")
            verify(above >= Kirigami.Units.largeSpacing - 0.5, text + " has space above it: " + above)
        }
        verify(rows[1].height > rows[2].height, "the long title wraps")
        const contrast = color => Math.abs(color.hslLightness - Kirigami.Theme.backgroundColor.hslLightness)
        const rowRule = framesIn(table, "tableRowRule")[0].color
        verify(contrast(rowRule) > 0, "the row rules show")
        verify(contrast(framesIn(table, "tableHeaderRule")[0].color) > 2 * contrast(rowRule), "the header rule stands out")
    }

    function test_formattingShows() {
        editor.text = "# Title\n\nSome **bold**, *italic*, ~~gone~~, `code` and [a link](https://example.com).\n\n"
            + "- bullet\n\n1. ordered\n\n> quoted\n\n```js\nlet x\n```\n\n| Head | Other |\n| --- | --- |\n| cell | two |"
        compare(shown().indexOf("#"), -1, "heading markers do not show")
        compare(shown().indexOf("**"), -1, "emphasis markers do not show")
        compare(editor.formatAt(positionOf("Title")).heading, 1)
        verify(editor.formatAt(positionOf("bold")).bold)
        verify(!editor.formatAt(positionOf("Some")).bold)
        verify(editor.formatAt(positionOf("italic")).italic)
        verify(editor.formatAt(positionOf("gone")).strikethrough)
        verify(editor.formatAt(positionOf("code")).code)
        compare(editor.formatAt(positionOf("a link")).link, "https://example.com")
        compare(editor.formatAt(positionOf("bullet")).list, "bullet")
        compare(editor.formatAt(positionOf("ordered")).list, "ordered")
        compare(editor.formatAt(positionOf("quoted")).quote, 1)
        verify(editor.formatAt(positionOf("let x")).codeBlock)
        verify(editor.formatAt(positionOf("cell")).table)
        verify(!editor.formatAt(positionOf("cell")).source)
    }

    // _text_ and __text__ show as italic and bold, as Joplin shows them, not as underline (JOPL-0158).
    function test_underscoreEmphasisShows() {
        editor.text = "_one_ and __two__ and ___three___"
        compare(shown(), "one and two and three")
        const one = editor.formatAt(positionOf("one"))
        verify(one.italic)
        verify(!one.bold)
        verify(!one.underline)
        const two = editor.formatAt(positionOf("two"))
        verify(two.bold)
        verify(!two.italic)
        verify(!two.underline)
        const three = editor.formatAt(positionOf("three"))
        verify(three.bold && three.italic && !three.underline)
        verify(!editor.formatAt(positionOf("and")).italic)
    }

    // A video shows as its Markdown image syntax or its HTML, as written, and saves back unchanged.
    function test_videoShowsAsSource() {
        const html = "<video src=\"" + video + "\" controls></video>"
        const image = "![Desk tour](" + video + ")"
        editor.text = "Intro\n\n" + html + "\n\nWatch " + image + " first."
        verify(editor.formatAt(positionOf(html)).source)
        verify(editor.formatAt(positionOf(image)).source)
        verify(!editor.formatAt(positionOf("Intro")).source)
        appendText(" Then rest.")
        compare(editor.text, "Intro\n\n" + html + "\n\nWatch " + image + " first. Then rest.")
        editor.textArea.insert(positionOf("Intro") + 5, "duction")
        compare(editor.text, "Introduction\n\n" + html + "\n\nWatch " + image + " first. Then rest.")
    }

    // Only the edited block is written again; the others keep their source.
    function test_editedBlockOnly() {
        editor.text = "* one\n* two\n\nPara with _em_  \n\n|A|B|\n|-|-|\n|1|2|"
        editor.textArea.insert(positionOf("Para") + 4, "graph")
        compare(editor.text, "* one\n* two\n\nParagraph with *em*\n\n|A|B|\n|-|-|\n|1|2|")
        editor.textArea.insert(positionOf("two") + 3, "!")
        compare(editor.text, "- one\n- two!\n\nParagraph with *em*\n\n|A|B|\n|-|-|\n|1|2|")
        editor.textArea.insert(positionOf("1") + 1, "0")
        compare(editor.text, "- one\n- two!\n\nParagraph with *em*\n\n| A | B |\n| --- | --- |\n| 10 | 2 |")
    }

    function test_editedMarkdown_data() {
        return [
            {tag: "emphasis kept", body: "Arròs negre needs **squid ink**.", typed: " Serve hot.",
                written: "Arròs negre needs **squid ink**. Serve hot."},
            {tag: "nested emphasis", body: "***both** italic*", typed: "!", written: "***both** italic!*"},
            {tag: "heading", body: "## Heading ##", typed: " text", written: "## Heading text"},
            {tag: "ordered list", body: "3. three\n4. four", typed: "!", written: "3. three\n4. four!"},
            {tag: "task list", body: "- [ ] open\n- [x] done", typed: "!", written: "- [ ] open\n- [x] done!"},
            {tag: "nested list", body: "1. one\n   - inner", typed: "!", written: "1. one\n   - inner!"},
            {tag: "code block", body: "```sh\nls\n```", typed: " -l", written: "```sh\nls -l\n```"},
            {tag: "quote", body: "> quoted", typed: "!", written: "> quoted!"},
            {tag: "link", body: "[Faristol](<https://example.com/a b>) site", typed: "!", written: "[Faristol](<https://example.com/a b>) site!"},
            {tag: "code span with backtick", body: "``a`b``", typed: "!", written: "``a`b!``"},
            {tag: "underscore emphasis", body: "_under_ and __double__ end", typed: "!", written: "*under* and **double** end!"},
            {tag: "soft line break", body: "one\ntwo", typed: "!", written: "one two!"},
            {tag: "literal syntax", body: "", typed: "# 2 * 3 [x] <b> _a_ snake_case 1. ~ \\*",
                written: "\\# 2 \\* 3 \\[x\\] \\<b> \\_a\\_ snake_case 1. \\~ \\\\\\*"},
            {tag: "ordered marker at line start", body: "", typed: "1. not a list", written: "1\\. not a list"},
            {tag: "bullet marker at line start", body: "", typed: "- not a list", written: "\\- not a list"},
            {tag: "tag stays a tag", body: "", typed: "#tag", written: "#tag"},
            {tag: "math stays text", body: "", typed: "costs $5 or $6", written: "costs \\$5 or \\$6"}
        ]
    }

    function test_editedMarkdown(data) {
        editor.text = data.body
        appendText(data.typed)
        compare(editor.text, data.written)
    }

    // Formatting that starts or ends with punctuation next to a letter still shows after saving:
    // CommonMark reads **(foo)**bar as text, so the letter saves as a character reference (JOPL-0174).
    function test_emphasisNextToPunctuation_data() {
        return [
            {tag: "bold then letter", body: "**(foo)** bar", joined: ["bar"], written: "**(foo)**&#98;ar",
                shows: "(foo)bar", format: "bold", formatted: "(foo)", unformatted: "bar"},
            {tag: "letter then bold", body: "a **(b)**", joined: ["(b)"], written: "&#97;**(b)**",
                shows: "a(b)", format: "bold", formatted: "(b)", unformatted: "a"},
            {tag: "italic then letter", body: "*(foo)* bar", joined: ["bar"], written: "*(foo)*&#98;ar",
                shows: "(foo)bar", format: "italic", formatted: "(foo)", unformatted: "bar"},
            {tag: "letter then italic", body: "a *(b)*", joined: ["(b)"], written: "&#97;*(b)*",
                shows: "a(b)", format: "italic", formatted: "(b)", unformatted: "a"},
            {tag: "strikethrough then letter", body: "~~(foo)~~ bar", joined: ["bar"], written: "~~(foo)~~&#98;ar",
                shows: "(foo)bar", format: "strikethrough", formatted: "(foo)", unformatted: "bar"},
            {tag: "letter then strikethrough", body: "a ~~(b)~~", joined: ["(b)"], written: "&#97;~~(b)~~",
                shows: "a(b)", format: "strikethrough", formatted: "(b)", unformatted: "a"},
            {tag: "letters on both sides", body: "word **(both)** sides", joined: ["(both)", "sides"],
                written: "wor&#100;**(both)**&#115;ides", shows: "word(both)sides", format: "bold", formatted: "(both)", unformatted: "sides"},
            {tag: "bold ending in a link then letter", body: "**see [x](https://example.com)** bar", joined: ["bar"],
                written: "**see [x](https://example.com)**&#98;ar", shows: "see xbar", format: "bold", formatted: "see x", unformatted: "bar"},
            {tag: "backslash before the letter", body: "\\a **(b)**", joined: ["(b)"], written: "\\\\&#97;**(b)**",
                shows: "\\a(b)", format: "bold", formatted: "(b)", unformatted: "\\a"},
            {tag: "emoji then bold", body: "\uD83D\uDE00 **(b)**", joined: ["(b)"], written: "&#128512;**(b)**",
                shows: "\uD83D\uDE00(b)", format: "bold", formatted: "(b)", unformatted: "\uD83D\uDE00"},
            {tag: "letters need no reference", body: "**foo** bar", joined: ["bar"], written: "**foo**bar",
                shows: "foobar", format: "bold", formatted: "foo", unformatted: "bar"}
        ]
    }

    function test_emphasisNextToPunctuation(data) {
        editor.text = data.body
        for (const text of data.joined) {
            const position = positionOf(text)
            editor.textArea.remove(position - 1, position)
        }
        compare(editor.text, data.written)
        editor.text = ""
        editor.text = data.written
        compare(shown(), data.shows, "the saved Markdown shows the same text")
        verify(editor.formatAt(positionOf(data.formatted))[data.format], data.formatted + " keeps its " + data.format + " formatting")
        verify(editor.formatAt(positionOf(data.formatted) + data.formatted.length - 1)[data.format])
        verify(!editor.formatAt(positionOf(data.unformatted))[data.format], data.unformatted + " stays unformatted")
    }

    function test_newNote() {
        compare(editor.text, "")
        typeText("First line")
        keyClick(Qt.Key_Return)
        typeText("Second *line*")
        compare(editor.text, "First line\n\nSecond \\*line\\*")
        keyClick(Qt.Key_Return, Qt.ShiftModifier)
        typeText("after a break")
        compare(editor.text, "First line\n\nSecond \\*line\\*\\\nafter a break")
    }

    // Return at the end of a heading starts a paragraph, not another heading.
    function test_returnAfterHeading() {
        editor.text = "# Title"
        editor.textArea.cursorPosition = editor.textArea.length
        keyClick(Qt.Key_Return)
        tryVerify(() => editor.formatAt(editor.textArea.cursorPosition).heading === 0)
        typeText("Body")
        compare(editor.text, "# Title\n\nBody")
    }

    // Return at the end of source text, such as a video's HTML, starts a paragraph.
    function test_returnAfterSource() {
        const html = "<video src=\"" + video + "\" controls></video>"
        editor.text = html
        editor.textArea.cursorPosition = editor.textArea.length
        keyClick(Qt.Key_Return)
        tryVerify(() => !editor.formatAt(editor.textArea.cursorPosition).source)
        typeText("After")
        compare(editor.text, html + "\n\nAfter")
    }

    // Return on an empty last line of a code block leaves the block.
    function test_returnTwiceAfterCode() {
        editor.text = "```sh\nls\n```"
        editor.textArea.cursorPosition = editor.textArea.length
        keyClick(Qt.Key_Return)
        typeText("pwd")
        keyClick(Qt.Key_Return)
        keyClick(Qt.Key_Return)
        tryVerify(() => !editor.formatAt(editor.textArea.cursorPosition).codeBlock)
        typeText("Done")
        compare(editor.text, "```sh\nls\npwd\n```\n\nDone")
    }

    function test_deleteEverything() {
        editor.text = "\n\nOne\n\nTwo\n"
        editor.textArea.selectAll()
        keyClick(Qt.Key_Delete)
        compare(editor.text, "")
        // The blank lines around the body stay, as they do for an untouched note.
        typeText("New")
        compare(editor.text, "\n\nNew\n")
    }

    function test_undoRestoresSource() {
        editor.text = "* one\n\n_two_"
        typeText("x")
        verify(editor.text !== "* one\n\n_two_")
        keyClick(Qt.Key_Z, Qt.ControlModifier)
        compare(editor.text, "* one\n\n_two_")
    }

    // The number of the document block that shows `text`. Each line of code is a block of its own.
    function blockOf(text) {
        return shown().slice(0, positionOf(text)).split("\n").length - 1
    }

    // The code colours of the block that shows `text` (#33). They are layout formats, so neither
    // formatAt() nor the Markdown shows them.
    function tokenColours(text) {
        return CodeHighlighting.layoutFormats(editor.textArea.textDocument, blockOf(text))
            .filter(format => format.length > 0).map(format => String(format.foreground))
    }

    // #33: code shows coloured by its fence language. Unlabelled code, code in an unknown language and
    // text stay plain. A comment goes on over the lines of its block.
    function test_codeBlocksAreHighlighted() {
        editor.text = "Intro\n\n```css\n/* open\nstill comment */\na { color: red; }\n```\n\n```\nplain words\n```\n\n"
            + "```nosuchlang\nunknown words\n```"
        tryVerify(() => new Set(tokenColours("a { color: red; }")).size >= 2, 5000, "distinct CSS token colours")
        compare(new Set(tokenColours("still comment */")).size, 1, "the comment goes on in the next line")
        compare(tokenColours("still comment */")[0], tokenColours("/* open")[0])
        compare(tokenColours("plain words"), [])
        compare(tokenColours("unknown words"), [])
        compare(tokenColours("Intro"), [])
    }

    // #33: each fence starts afresh. A comment left open in a fence does not go on in the next fence,
    // though the two fences show as adjacent code blocks of one language. A line that Return splits
    // off stays in its fence, so the comment goes on in it.
    function test_codeFencesStartAfresh() {
        editor.text = "```css\n/* open\n```\n\n```css\na { color: red; }\n```"
        tryVerify(() => tokenColours("/* open").length > 0, 5000, "the first fence is coloured")
        verify(new Set(tokenColours("a { color: red; }")).size >= 2, "the second fence starts outside the comment")

        editor.forceActiveFocus()
        editor.textArea.cursorPosition = positionOf("/* open") + "/* open".length
        keyClick(Qt.Key_Return)
        typeText("inside")
        compare(editor.text, "```css\n/* open\ninside\n```\n\n```css\na { color: red; }\n```")
        tryVerify(() => tokenColours("inside").length > 0, 5000, "the new line is coloured")
        compare(new Set(tokenColours("inside")).size, 1, "the comment goes on in the new line")
        compare(tokenColours("inside")[0], tokenColours("/* open")[0])
        verify(new Set(tokenColours("a { color: red; }")).size >= 2, "and stops at the fence")
    }

    // #33: the colours are not edits. Loading a note with code adds no undo step and writes no
    // Markdown, Undo after typing in the code takes back only the typing, and the note saves byte
    // for byte.
    function test_codeColoursLeaveTheNoteUnchanged() {
        const body = "Intro\n\n```css\na { color: red; }\n\nb { color: blue; }\n```\n\nAfter"
        editor.savedText = body
        editor.text = body
        writes.clear()
        tryVerify(() => new Set(tokenColours("a { color: red; }")).size >= 2, 5000, "the CSS block is coloured")
        // A restyle or a write waits for the event loop.
        wait(50)
        compare(writes.count, 0, "the colours write no Markdown")
        compare(editor.text, body)
        verify(!editor.differsFromSaved)
        verify(!editor.textArea.canUndo, "loading adds no undo step")

        editor.forceActiveFocus()
        editor.textArea.cursorPosition = positionOf("red")
        typeText("x")
        compare(editor.text, body.replace("red", "xred"))
        tryVerify(() => new Set(tokenColours("a { color: xred; }")).size >= 2, 5000, "the typed line is coloured")
        wait(50)
        keyClick(Qt.Key_Z, Qt.ControlModifier)
        compare(editor.text, body, "one Undo takes back the typing")
        verify(!editor.textArea.canUndo, "the typing was the only undo step")
        verify(!editor.differsFromSaved)
        touch(0)
        compare(editor.text, body, "the note saves byte for byte")
        editor.savedText = ""
    }

    // #33: the colours follow the block format, which a command or Undo changes with no edit of the
    // text. A code line made text loses its colours, and the line after it, now the first of its
    // block, starts outside the comment that the text line opened.
    function test_codeColoursFollowTheBlockFormat() {
        const body = "```css\n/* open\na { color: red; }\n```"
        editor.text = body
        tryVerify(() => tokenColours("/* open").length > 0, 5000, "the CSS block is coloured")
        compare(new Set(tokenColours("a { color: red; }")).size, 1, "the comment goes on in the next line")
        editor.forceActiveFocus()
        editor.textArea.cursorPosition = positionOf("open")
        keyClick(Qt.Key_C, Qt.ControlModifier | Qt.ShiftModifier)
        verify(!editor.formatAt(positionOf("open")).codeBlock)
        compare(tokenColours("/* open"), [], "text has no code colours")
        verify(new Set(tokenColours("a { color: red; }")).size >= 2, "the code now starts outside the comment")
        wait(0)
        keyClick(Qt.Key_Z, Qt.ControlModifier)
        compare(editor.text, body)
        tryVerify(() => tokenColours("/* open").length > 0, 5000, "Undo brings the colours back")
        compare(new Set(tokenColours("a { color: red; }")).size, 1, "and the comment goes on again")
    }

    function control(name) {
        const found = findChild(bar, name)
        verify(found, name)
        return found
    }

    function selectText(text) {
        const start = positionOf(text)
        editor.textArea.select(start, start + text.length)
    }

    // Runs a formatting command through its button, its shortcut or its menu. TestCase is not visible,
    // so buttons are clicked by call; tst_connected clicks them with the mouse in the window.
    function runCommand(command) {
        if (command.button) {
            control(command.button).click()
        } else if (command.key) {
            keyClick(command.key, command.modifiers)
        } else if (command.heading !== undefined) {
            control("formatHeading").click()
            const item = control("formatHeadingMenu").itemAt(command.heading)
            tryVerify(() => item.visible)
            mouseClick(item)
        } else if (command.link !== undefined) {
            keyClick(Qt.Key_K, Qt.ControlModifier)
            const field = control("linkTarget")
            tryVerify(() => field.activeFocus)
            field.text = command.link
            if (command.link)
                keyClick(Qt.Key_Return)
            else
                control("removeLink").click()
        }
    }

    // Each command formats the selection, the word at the caret or the current block, saves the
    // Markdown the reader shows that way, keeps the focus in the editor and undoes in one step (JOPL-0046).
    function test_formattingCommands_data() {
        const ctrl = Qt.ControlModifier
        const ctrlShift = Qt.ControlModifier | Qt.ShiftModifier
        return [
            {tag: "bold selection by button", body: "Say hello world", select: "hello", command: {button: "formatBold"},
                written: "Say **hello** world", check: "hello", format: "bold", value: true},
            {tag: "bold off by shortcut", body: "Say **hello** world", select: "hello", command: {key: Qt.Key_B, modifiers: ctrl},
                written: "Say hello world", check: "hello", format: "bold", value: false},
            {tag: "italic word at caret", body: "Say hello world", caret: "llo", command: {key: Qt.Key_I, modifiers: ctrl},
                written: "Say *hello* world", check: "hello", format: "italic", value: true},
            {tag: "inline code by button", body: "Run ls now", select: "ls", command: {button: "formatCode"},
                written: "Run `ls` now", check: "ls", format: "code", value: true},
            {tag: "bold placeholder where there is no word", body: "", caretAt: 0, command: {key: Qt.Key_B, modifiers: ctrl},
                written: "**bold text**", check: "bold text", format: "bold", value: true, selected: "bold text"},
            {tag: "bold keeps flanking valid", body: "(foo)bar", select: "(foo)", command: {button: "formatBold"},
                written: "**(foo)**&#98;ar", check: "(foo)", format: "bold", value: true},
            {tag: "link selection", body: "See docs here", select: "docs", command: {link: "https://example.com/a b"},
                written: "See [docs](<https://example.com/a b>) here", check: "docs", format: "link", value: "https://example.com/a b"},
            {tag: "link removed at caret", body: "See [the docs](https://example.com) here", caret: "e do", command: {link: ""},
                written: "See the docs here", check: "the docs", format: "link", value: ""},
            {tag: "heading by menu", body: "Title\n\nBody", caret: "itl", command: {heading: 2},
                written: "## Title\n\nBody", check: "Title", format: "heading", value: 2},
            {tag: "heading off by shortcut", body: "## Title\n\nBody", caret: "itl", command: {key: Qt.Key_0, modifiers: ctrl},
                written: "Title\n\nBody", check: "Title", format: "heading", value: 0},
            {tag: "repeated heading level makes text", body: "# Title", caret: "itl", command: {key: Qt.Key_1, modifiers: ctrl},
                written: "Title", check: "Title", format: "heading", value: 0},
            {tag: "bulleted list over blocks", body: "one\n\ntwo", select: "one\ntwo", command: {button: "formatBulletList"},
                written: "- one\n- two", check: "two", format: "list", value: "bullet"},
            {tag: "numbered list by shortcut", body: "one\n\ntwo", select: "one\ntwo", command: {key: Qt.Key_7, modifiers: ctrlShift},
                written: "1. one\n2. two", check: "two", format: "list", value: "ordered"},
            {tag: "numbered list continues the list before", body: "1. one\n\ntwo", caret: "tw", command: {button: "formatOrderedList"},
                written: "1. one\n2. two", check: "two", format: "list", value: "ordered"},
            {tag: "checklist", body: "milk", caret: "il", command: {button: "formatTaskList"},
                written: "- [ ] milk", check: "milk", format: "task", value: true},
            {tag: "list item keeps its bold text", body: "Buy **milk**", caret: "Bu", command: {button: "formatBulletList"},
                written: "- Buy **milk**", check: "milk", format: "bold", value: true},
            {tag: "normal text keeps its bold text", body: "Buy **milk**", caret: "Bu", command: {key: Qt.Key_0, modifiers: Qt.ControlModifier},
                written: "Buy **milk**", check: "milk", format: "bold", value: true},
            {tag: "list off", body: "- one\n- two", select: "one\ntwo", command: {key: Qt.Key_8, modifiers: ctrlShift},
                written: "one\n\ntwo", check: "two", format: "list", value: ""},
            {tag: "bullet list becomes numbered", body: "- one\n- two", caret: "tw", command: {button: "formatOrderedList"},
                written: "- one\n1. two", check: "two", format: "list", value: "ordered"},
            {tag: "code block", body: "ls -l\n\nAfter", caret: "ls", command: {button: "formatCodeBlock"},
                written: "```\nls -l\n```\n\nAfter", check: "ls -l", format: "codeBlock", value: true},
            {tag: "code block off", body: "```sh\nls -l\n```", caret: "ls", command: {key: Qt.Key_C, modifiers: ctrlShift},
                written: "ls -l", check: "ls -l", format: "codeBlock", value: false},
            {tag: "other blocks keep their source", body: "Keep  _this_  \n\n* one\n\nChange me", select: "Change", command: {button: "formatItalic"},
                written: "Keep  _this_  \n\n* one\n\n*Change* me", check: "Change", format: "italic", value: true}
        ]
    }

    function test_formattingCommands(data) {
        editor.text = data.body
        editor.forceActiveFocus()
        if (data.select)
            selectText(data.select)
        else
            editor.textArea.cursorPosition = data.caret ? positionOf(data.caret) + 1 : data.caretAt
        runCommand(data.command)
        compare(editor.text, data.written)
        compare(editor.formatAt(positionOf(data.check))[data.format], data.value)
        tryVerify(() => editor.textArea.activeFocus, 1000, "the editor keeps the focus")
        if (data.selected)
            compare(editor.textArea.selectedText, data.selected)
        else if (data.select)
            compare(editor.textArea.selectedText, data.select)
        // The saved Markdown shows the same formatting when the note is opened again.
        const written = editor.text
        editor.text = ""
        editor.text = written
        compare(editor.formatAt(positionOf(data.check))[data.format], data.value)
        compare(editor.text, written)
        // One undo reverses the command, after the style has joined it.
        editor.text = ""
        editor.text = data.body
        editor.forceActiveFocus()
        if (data.select)
            selectText(data.select)
        else
            editor.textArea.cursorPosition = data.caret ? positionOf(data.caret) + 1 : data.caretAt
        runCommand(data.command)
        compare(editor.text, data.written)
        wait(0)
        keyClick(Qt.Key_Z, Qt.ControlModifier)
        compare(editor.text, data.body)
    }

    // JOPL-0187: Markdown link syntax typed in the editor becomes a link on its closing parenthesis,
    // and saves as the same link.
    function test_typedLinks_data() {
        return [
            {tag: "web", body: "Visit", typed: " [Faristol](https://example.org)", after: " today",
             shown: "Visit Faristol today", href: "https://example.org", written: "Visit [Faristol](https://example.org) today"},
            {tag: "internal", body: "", typed: "See [Other note](:/0123456789abcdef0123456789abcdef)", after: "",
             shown: "See Other note", href: ":/0123456789abcdef0123456789abcdef",
             written: "See [Other note](:/0123456789abcdef0123456789abcdef)"},
            {tag: "bold label", body: "**Bold** end", caret: "Bold", typed: " [label](https://example.org)", after: "",
             shown: "Bold label end", href: "https://example.org", written: "**Bold [label](https://example.org)** end"}
        ]
    }

    function test_typedLinks(data) {
        editor.text = data.body
        editor.forceActiveFocus()
        editor.textArea.cursorPosition = data.caret ? positionOf(data.caret) + data.caret.length : editor.textArea.length
        typeText(data.typed)
        wait(0)
        typeText(data.after)
        compare(shown(), data.shown)
        compare(editor.text, data.written)
        if (data.href)
            compare(editor.formatAt(positionOf(data.written.match(/\[([^\]]+)\]/)[1])).link, data.href)
    }

    // The link takes the label only: text typed after it is plain, and the reader shows the link in
    // its paragraph, with the note style's link colour.
    function test_typedLinkEndsAtTheLabel() {
        editor.forceActiveFocus()
        typeText("[Other note](:/0123456789abcdef0123456789abcdef)")
        wait(0)
        compare(editor.textArea.cursorPosition, "Other note".length)
        typeText(" more")
        compare(editor.text, "[Other note](:/0123456789abcdef0123456789abcdef) more")
        compare(editor.formatAt(positionOf("more")).link, "")
        compare(MarkdownSections.displaySections(editor.text, 1, () => false).map(section => section.kind), ["markdown"])
        const style = editor.noteStyle
        const colour = text => style.presentationOf(editor.textArea.textDocument, text).foreground
        tryVerify(() => Qt.colorEqual(colour("Other"), style.linkColor), 1000, colour("Other"))
        compare(colour("more"), "")
        // The text after the link is one undo step with the typing.
        keyClick(Qt.Key_Z, Qt.ControlModifier)
        compare(editor.text, "[Other note](:/0123456789abcdef0123456789abcdef)")
    }

    // JOPL-0197: a link made with the link button ends at its label too, so text typed right after
    // it is plain, while typing inside a label still extends it.
    function test_linkButtonEndsAtTheLabel_data() {
        return [
            {tag: "selection", body: "See docs", select: "docs", written: "See [docs](https://example.org) more"},
            {tag: "word at the caret", body: "See docs", caret: "doc", written: "See [docs](https://example.org) more"},
            {tag: "empty paragraph", body: "", caretAt: 0, written: "[https://example.org](https://example.org) more"}
        ]
    }

    function test_linkButtonEndsAtTheLabel(data) {
        editor.text = data.body
        editor.forceActiveFocus()
        if (data.select)
            selectText(data.select)
        else
            editor.textArea.cursorPosition = data.caret ? positionOf(data.caret) + 1 : data.caretAt
        runCommand({link: "https://example.org"})
        tryVerify(() => editor.textArea.activeFocus, 1000, "the editor keeps the focus")
        keyClick(Qt.Key_End)
        typeText(" more")
        wait(0)
        compare(editor.text, data.written)
        compare(editor.formatAt(positionOf("more")).link, "")
        // The text after the link is one undo step with the typing.
        keyClick(Qt.Key_Z, Qt.ControlModifier)
        compare(editor.text, data.written.replace(" more", ""))
    }

    function test_typingInsideALinkLabelExtendsIt() {
        editor.text = "See [docs](https://example.org) here"
        editor.forceActiveFocus()
        editor.textArea.cursorPosition = positionOf("docs") + 2
        typeText("XY")
        wait(0)
        compare(editor.text, "See [doXYcs](https://example.org) here")
        // The caret at the end of a link made by the button, then moved into it and back.
        editor.text = "See docs"
        editor.forceActiveFocus()
        selectText("docs")
        runCommand({link: "https://example.org"})
        tryVerify(() => editor.textArea.activeFocus, 1000, "the editor keeps the focus")
        editor.textArea.cursorPosition = positionOf("docs") + 2
        typeText("XY")
        wait(0)
        compare(editor.text, "See [doXYcs](https://example.org)")
    }

    // JOPL-0189: the drag data of a note, and drag data that is not a note.
    function test_noteLinkData() {
        const id = "0123456789abcdef0123456789abcdef"
        const data = NoteLink.mimeData(id, "A [b] \\c")
        compare(data["text/plain"], "[A \\[b\\] \\\\c](:/" + id + ")")
        compare(NoteLink.parse(data[NoteLink.mimeType]), {id: id, title: "A [b] \\c"})
        compare(NoteLink.parse(JSON.stringify({id: "../" + id, title: "x"})), null)
        compare(NoteLink.parse("not JSON"), null)
        verify(!editor.insertNoteLink(0, "../" + id, "x"))
        compare(editor.text, "")
        verify(editor.insertNoteLink(0, id, ""))
        compare(editor.text, "[Untitled note](:/" + id + ")")
    }

    // One Undo after the link returns the typed characters as plain text.
    function test_typedLinkUndo() {
        editor.text = "Start"
        editor.forceActiveFocus()
        editor.textArea.cursorPosition = editor.textArea.length
        typeText(" [Faristol](https://example.org)")
        wait(0)
        compare(editor.text, "Start [Faristol](https://example.org)")
        keyClick(Qt.Key_Z, Qt.ControlModifier)
        compare(shown(), "Start [Faristol](https://example.org)")
        compare(editor.formatAt(positionOf("Faristol")).link, "")
        compare(editor.text, "Start \\[Faristol\\](https://example.org)")
    }

    // JOPL-0199: after text typed past a new link, each Undo changes the text. The first removes the
    // typed text and the second removes the link, with no empty undo steps between them.
    function test_undoAfterTypingPastANewLink_data() {
        const id = "0123456789abcdef0123456789abcdef"
        return [
            {tag: "typed", body: "Start", typed: " [a](https://example.org)", linked: "Start [a](https://example.org)",
             linkShown: "Start a", before: "Start \\[a\\](https://example.org)", beforeShown: "Start [a](https://example.org)"},
            {tag: "link button", body: "See docs", select: "docs", linked: "See [docs](https://example.org)",
             linkShown: "See docs", before: "See docs", beforeShown: "See docs"},
            {tag: "note link", body: "", noteLink: id, linked: "[Other](:/" + id + ")",
             linkShown: "Other", before: "", beforeShown: ""}
        ]
    }

    function test_undoAfterTypingPastANewLink(data) {
        editor.text = data.body
        editor.forceActiveFocus()
        editor.textArea.cursorPosition = editor.textArea.length
        if (data.typed) {
            typeText(data.typed)
        } else if (data.select) {
            selectText(data.select)
            runCommand({link: "https://example.org"})
            tryVerify(() => editor.textArea.activeFocus, 1000, "the editor keeps the focus")
            keyClick(Qt.Key_End)
        } else {
            verify(editor.insertNoteLink(0, data.noteLink, "Other"))
            editor.textArea.cursorPosition = editor.textArea.length
        }
        wait(0)
        compare(editor.text, data.linked)
        typeText(" more")
        wait(0)
        compare(editor.text, data.linked + " more")
        keyClick(Qt.Key_Z, Qt.ControlModifier)
        wait(0)
        compare(shown(), data.linkShown, "the first Undo removes the typed text")
        compare(editor.text, data.linked)
        keyClick(Qt.Key_Z, Qt.ControlModifier)
        wait(0)
        compare(shown(), data.beforeShown, "the second Undo removes the link")
        compare(editor.text, data.before)
    }

    // JOPL-0199 follow-up: with the event loop running between keys, as for a person typing, each
    // deferred restyle joins the edit before it. No Undo of the typing is an empty step, and Undo
    // goes back to the text before the typing.
    function test_everyUndoOfSlowTypingChangesTheText_data() {
        return [
            {tag: "plain text", body: "Start", typed: " plain words"},
            {tag: "link syntax", body: "Start", typed: " [a](https://example.org)"},
            {tag: "link syntax then text", body: "Start", typed: " [a](https://example.org) more"},
            {tag: "emphasis syntax", body: "Start", typed: " **bold** end"}
        ]
    }

    function test_everyUndoOfSlowTypingChangesTheText(data) {
        editor.text = data.body
        editor.forceActiveFocus()
        editor.textArea.cursorPosition = editor.textArea.length
        for (const character of data.typed) {
            keyClick(character)
            wait(0)
        }
        verify(editor.text !== data.body)
        const steps = []
        let before = editor.text
        for (let step = 0; step < 100 && editor.textArea.canUndo; ++step) {
            keyClick(Qt.Key_Z, Qt.ControlModifier)
            wait(0)
            steps.push(editor.text)
            verify(editor.text !== before, "Undo " + (step + 1) + " changes the text: " + JSON.stringify(steps))
            before = editor.text
        }
        verify(!editor.textArea.canUndo, "Undo comes to an end")
        compare(editor.text, data.body, "Undo returns to the text before the typing")
    }

    // Link syntax stays literal in code, as image syntax, with a destination that is not a web URL
    // or a note, and when it arrives as pasted text.
    function test_typedLinkSyntaxStaysLiteral_data() {
        return [
            {tag: "inline code", body: "Run `cmd` now", caret: "cm", typed: "[a](https://example.org)",
             written: "Run `cm[a](https://example.org)d` now"},
            {tag: "code block", body: "```\ncode\n```", caret: "code", typed: "[a](https://example.org)",
             written: "```\ncode[a](https://example.org)\n```"},
            {tag: "image", body: "", typed: "![a](https://example.org/a.png)", written: "!\\[a\\](https://example.org/a.png)"},
            {tag: "other scheme", body: "", typed: "[a](ftp://example.org)", written: "\\[a\\](ftp://example.org)"},
            {tag: "pasted", body: "", pasted: "[a](https://example.org)", written: "\\[a\\](https://example.org)"}
        ]
    }

    function test_typedLinkSyntaxStaysLiteral(data) {
        editor.text = data.body
        editor.forceActiveFocus()
        editor.textArea.cursorPosition = data.caret ? positionOf(data.caret) + data.caret.length : editor.textArea.length
        if (data.pasted)
            editor.textArea.insert(editor.textArea.cursorPosition, data.pasted)
        else
            typeText(data.typed)
        wait(0)
        compare(editor.text, data.written)
        verify(!editor.formatAt(editor.textArea.length - 2).link)
    }

    // The buttons show the formatting of the selection or of the text at the caret.
    function test_buttonsShowTheSelectionFormat() {
        editor.text = "Some **bold *both*** text\n\n- [ ] task\n\n## Head\n\n```\ncode\n```"
        editor.textArea.cursorPosition = positionOf("old")
        verify(control("formatBold").checked)
        verify(!control("formatItalic").checked)
        selectText("bold both")
        verify(control("formatBold").checked)
        verify(!control("formatItalic").checked, "only part of the selection is italic")
        selectText("both")
        verify(control("formatItalic").checked)
        selectText("Some bold")
        verify(!control("formatBold").checked)
        editor.textArea.cursorPosition = positionOf("ask")
        verify(control("formatTaskList").checked)
        verify(!control("formatBulletList").checked)
        editor.textArea.cursorPosition = positionOf("ead")
        verify(control("formatHeading").checked)
        compare(control("formatHeading").text, "Heading 2")
        verify(!control("formatBold").enabled, "a heading has no bold text")
        editor.textArea.cursorPosition = positionOf("ode")
        verify(control("formatCodeBlock").checked)
        verify(!control("formatItalic").enabled, "code shows its text as written")
        verify(!control("formatBulletList").enabled)
    }

    // Formats applied by commands look as they do when the note is loaded (JOPL-0165).
    function test_commandsAreStyled() {
        editor.text = "## Loaded\n\nMade\n\n```\nloaded code\n```\n\nmade code"
        editor.textArea.cursorPosition = positionOf("Made") + 1
        editor.setHeading(2)
        const loaded = editor.textArea.positionToRectangle(positionOf("Loaded"))
        const made = editor.textArea.positionToRectangle(positionOf("Made"))
        compare(made.height, loaded.height, "a new heading has the size of a loaded one")
        editor.textArea.cursorPosition = positionOf("made code") + 1
        editor.toggleCodeBlock()
        const style = editor.noteStyle
        tryVerify(() => style.presentationOf(editor.textArea.textDocument, "made code").fontFamilies
                  === style.presentationOf(editor.textArea.textDocument, "loaded code").fontFamilies)
        const loadedCode = style.presentationOf(editor.textArea.textDocument, "loaded code")
        const madeCode = style.presentationOf(editor.textArea.textDocument, "made code")
        compare(madeCode.leftMargin, loadedCode.leftMargin)
        compare(madeCode.fontPointSize, loadedCode.fontPointSize)
        compare(editor.text, "## Loaded\n\n## Made\n\n```\nloaded code\n```\n\n```\nmade code\n```")
    }

    // The text size setting (issue #71) resizes the code of an open note: the code block text and
    // the code label grow with the scale and go back at Normal.
    function test_textScaleResizesOpenCode() {
        editor.text = "Text\n\n```\nsome code\n```"
        const style = editor.noteStyle
        const document = editor.textArea.textDocument
        const codeSize = () => style.presentationOf(document, "some code").fontPointSize
        const fixedSize = Kirigami.Theme.fixedWidthFont.pointSize
        const labelSize = Kirigami.Theme.smallFont.pointSize
        fuzzyCompare(codeSize(), fixedSize, 0.01, "Normal is the desktop fixed-width font")
        fuzzyCompare(style.codeLabelFont.pointSize, labelSize, 0.01, "Normal is the desktop small font")
        editor.textScale = 1.3
        tryVerify(() => Math.abs(codeSize() - fixedSize * 1.3) < 0.01, 5000, "the code block restyles at the new size")
        fuzzyCompare(style.codeLabelFont.pointSize, labelSize * 1.3, 0.01)
        verify(style.codeLabelFont.bold)
        editor.textScale = 1
        tryVerify(() => Math.abs(codeSize() - fixedSize) < 0.01, 5000, "the code block goes back at Normal")
    }

    // Headings 1 and 2 use the serif face of note titles; smaller headings and body text keep the
    // desktop font. A heading that becomes normal text drops the serif face, and the face never
    // reaches the saved Markdown.
    function test_largeHeadingsUseTheSerifFace() {
        const markdown = "# Big title\n\n## Second level\n\n### Third level\n\nBody text"
        editor.text = markdown
        const style = editor.noteStyle
        const document = editor.textArea.textDocument
        const families = text => style.presentationOf(document, text).fontFamilies
        tryCompare(style.presentationOf(document, "Big title"), "fontFamilies", "serif")
        compare(families("Second level"), "serif")
        verify(families("Third level") !== "serif", "H3 keeps the desktop font")
        verify(families("Body text") !== "serif", "Body text keeps the desktop font")
        compare(editor.text, markdown, "The face does not change the Markdown")

        editor.forceActiveFocus()
        editor.textArea.cursorPosition = 2
        editor.setHeading(0)
        tryVerify(() => families("Big title") !== "serif", 5000, "Normal text drops the serif face")
        verify(editor.text.startsWith("Big title\n"), editor.text)
    }

    // Normal keeps a pixel-sized fixed-width font, and the other text sizes give a point size, so
    // an open code block must drop the pixel size, which would otherwise win (issue #71).
    function test_codeBlockTakesPointSizeAfterPixelSize() {
        editor.text = "Text\n\n```\nsome code\n```"
        const style = editor.noteStyle
        const document = editor.textArea.textDocument
        const code = () => style.presentationOf(document, "some code")
        const family = Kirigami.Theme.fixedWidthFont.family
        try {
            style.fixedFont = Qt.font({family: family, pixelSize: 17})
            tryVerify(() => code().fontPixelSize === 17, 5000, "the code block takes the pixel size")
            const pointFont = Qt.font({family: family})
            pointFont.pointSize = 16.5
            style.fixedFont = pointFont
            tryVerify(() => code().fontPixelSize === 0, 5000, "the pixel size goes: " + code().fontPixelSize)
            fuzzyCompare(code().fontPointSize, 16.5, 0.01)
        } finally {
            // Other tests use the style's own binding.
            style.fixedFont = Qt.binding(() => TextScale.scaled(Kirigami.Theme.fixedWidthFont, style.textScale))
        }
    }

    // The shortcuts act only while the editor or the bar has the focus.
    function test_shortcutsNeedEditorFocus() {
        editor.text = "Say hello"
        selectText("hello")
        bar.forceActiveFocus()
        editor.textArea.focus = false
        test.forceActiveFocus()
        keyClick(Qt.Key_B, Qt.ControlModifier)
        compare(editor.text, "Say hello")
        control("formatBold").forceActiveFocus()
        keyClick(Qt.Key_B, Qt.ControlModifier)
        compare(editor.text, "Say **hello**")
    }

    // Space on a focused button runs its command; the focus then returns to the editor.
    function test_keyboardButtons() {
        editor.text = "Say hello"
        selectText("hello")
        control("formatItalic").forceActiveFocus(Qt.TabFocusReason)
        verify(control("formatItalic").visualFocus)
        keyClick(Qt.Key_Space)
        compare(editor.text, "Say *hello*")
        tryVerify(() => editor.textArea.activeFocus)
        compare(editor.textArea.selectedText, "hello")
    }

    // A dropped image shows as an image, at most as wide as the text, and saves as resource image
    // syntax in a paragraph of its own; the text around the drop stays as it was.
    function test_insertedImageShowsAsImage() {
        editor.text = "Before after"
        const reservation = editor.reserveInsertion(positionOf(" after"))
        verify(reservation > 0)
        verify(editor.insertResource(reservation, {id: imageId, title: "white[board].png", mime: "image/png"}, whiteboard))
        compare(JSON.stringify(editor.text), JSON.stringify("Before\n\n![white(board).png](:/" + imageId + ")\n\nafter"))
        const imageAt = positionOf("￼")
        const shown = editor.textArea.positionToRectangle(imageAt)
        // The 96 x 64 picture is taller than a line of text.
        tryVerify(() => editor.textArea.positionToRectangle(imageAt + 1).x - editor.textArea.positionToRectangle(imageAt).x >= 90)
        verify(editor.textArea.positionToRectangle(imageAt + 1).height >= 60 || shown.height >= 60)
        compare(editor.textArea.cursorPosition, imageAt + 1)
        // A link dropped next to the image goes in a paragraph of its own.
        verify(editor.insertResource(editor.reserveInsertion(imageAt + 1), {id: "c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3", title: "warranty.pdf", mime: "application/pdf"}, ""))
        compare(JSON.stringify(editor.text), JSON.stringify("Before\n\n![white(board).png](:/" + imageId + ")\n\n[warranty.pdf](:/c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3)\n\nafter"))
        // A reservation inserts once.
        verify(!editor.insertResource(reservation, {id: imageId, title: "again", mime: "image/png"}, whiteboard))
    }

    function test_insertedImageFitsTheColumn() {
        editor.anchors.rightMargin = test.width - 80
        editor.text = ""
        verify(editor.insertResource(editor.reserveInsertion(0), {id: imageId, title: "wide.png", mime: "image/png"}, whiteboard))
        const imageAt = positionOf("￼")
        const width = editor.textArea.positionToRectangle(imageAt + 1).x - editor.textArea.positionToRectangle(imageAt).x
        verify(width <= 80 - editor.textArea.leftPadding - editor.textArea.rightPadding + 1, width)
        compare(editor.text, "![wide.png](:/" + imageId + ")")
        editor.anchors.rightMargin = 0
    }

    // A video shows and saves as its Markdown image syntax, as source; other files are links. Both
    // go in a paragraph of their own, so the reader shows a player and a card (JOPL-0191). A video
    // embed is an image section until its resource loads as a video.
    function test_insertedVideoAndFile() {
        editor.text = "Notes here"
        const video = editor.reserveInsertion(editor.textArea.length)
        const file = editor.reserveInsertion(positionOf("here"))
        verify(editor.insertResource(video, {id: "b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2", title: "tour.webm", mime: "video/webm"}, ""))
        verify(editor.insertResource(file, {id: "c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3", title: "warranty.pdf", mime: "application/pdf"}, ""))
        compare(editor.text, "Notes\n\n[warranty.pdf](:/c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3)\n\nhere\n\n![tour.webm](:/b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2)")
        verify(editor.formatAt(positionOf("![tour")).source)
        compare(editor.formatAt(positionOf("warranty")).link, ":/c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3")
        compare(MarkdownSections.displaySections(editor.text, 1, () => true).map(section => section.kind),
                ["markdown", "attachment", "markdown", "image"])
    }

    // JOPL-0191: a document dropped inside the words of a formatted paragraph splits it. The link
    // takes none of the text's format, and one Undo restores the paragraph.
    function test_insertedFileSplitsTheParagraph() {
        editor.text = "Keep **these papers** together"
        const reservation = editor.reserveInsertion(positionOf("papers"))
        verify(editor.insertResource(reservation, {id: "c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3", title: "warranty.pdf", mime: "application/pdf"}, ""))
        compare(editor.text, "Keep **these**\n\n[warranty.pdf](:/c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3)\n\n**papers** together")
        const sections = MarkdownSections.displaySections(editor.text, 1, id => id === "c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3")
        compare(sections[1], {kind: "attachment", id: "c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3", alt: "warranty.pdf",
                              text: "[warranty.pdf](:/c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3)"})
        editor.textArea.undo()
        compare(editor.text, "Keep **these papers** together")
    }

    // The position follows text typed while the file is stored, and a new body ends the reservation.
    function test_reservationFollowsEdits() {
        editor.text = "Alpha beta"
        const reservation = editor.reserveInsertion(positionOf("beta"))
        editor.textArea.insert(0, "New ")
        verify(editor.insertResource(reservation, {id: "d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4", title: "inventory.odt", mime: "application/vnd.oasis.opendocument.text"}, ""))
        compare(editor.text, "New Alpha\n\n[inventory.odt](:/d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4)\n\nbeta")
        const stale = editor.reserveInsertion(0)
        editor.text = "Other note"
        verify(!editor.insertResource(stale, {id: "d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4", title: "x", mime: "text/plain"}, ""))
        compare(editor.text, "Other note")
    }

    function imageCount() {
        return shown().split("\ufffc").length - 1
    }

    // JOPL-0185: an opened note's resource images show as images once they load, and the body
    // still saves byte for byte. A video and an image that cannot load stay as source.
    function test_resourceImagesShowAsImages() {
        const desk = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1"
        const late = "c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3"
        const lost = "f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0"
        // __bold__ and the * bullet are spellings the writer changes, next to an image.
        const body = "Sketch ![desk](:/" + desk + ") and __bold__ text.\n\n![Desk layout](:/" + desk + ")\n\n" +
            "* ![Later](:/" + late + ")\n\n![tour.webm](" + video + ")\n\n![Lost photo](:/" + lost + ")\n\nEnd"
        resources.entries = {
            [desk]: {state: "ready", kind: "image", title: "desk.png", mime: "image/png", source: pictureUrl},
            "b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2": {state: "ready", kind: "video", title: "tour.webm", mime: "video/webm",
                                                  source: "file:///nonexistent/tour.webm"}
        }
        editor.resources = resources
        editor.text = body
        tryVerify(() => imageCount() === 2, 5000, shown())
        compare(editor.text, body)
        verify(!editor.textArea.canUndo, "Showing the images is part of loading the note")
        const imageAt = positionOf("\ufffc")
        tryVerify(() => editor.textArea.positionToRectangle(imageAt + 1).x - editor.textArea.positionToRectangle(imageAt).x >= 44)
        verify(shown().includes("![Later](:/" + late + ")"))
        verify(shown().includes("![tour.webm](" + video + ")"))
        verify(editor.formatAt(positionOf("![tour")).source)

        // A resource that loads later shows then; one that fails stays as its source.
        resources.settle(late, {state: "ready", kind: "image", title: "later.png", mime: "image/png", source: pictureUrl})
        resources.settle(lost, {state: "failed", title: "", reason: "Not found"})
        tryVerify(() => imageCount() === 3, 5000, shown())
        verify(shown().includes("![Lost photo](:/" + lost + ")"))
        compare(editor.text, body)

        // An edit elsewhere keeps the segments with images byte for byte.
        editor.textArea.insert(editor.textArea.length, "ing")
        compare(editor.text, body + "ing")
        // An edited segment saves the image as resource image syntax.
        editor.textArea.insert(positionOf(" text.") + 5, " more")
        compare(editor.text, body.replace("Sketch ![desk](:/" + desk + ") and __bold__ text.",
                                          "Sketch ![desk](:/" + desk + ") and **bold** text more.") + "ing")
    }

    // JOPL-0185: a resource image is at most as wide as the text column.
    function test_resourceImageFitsTheColumn() {
        const desk = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1"
        editor.anchors.rightMargin = test.width - 40
        resources.entries = {[desk]: {state: "ready", kind: "image", title: "desk.png", mime: "image/png", source: pictureUrl}}
        editor.resources = resources
        editor.text = "![Desk layout](:/" + desk + ")"
        tryVerify(() => imageCount() === 1, 5000, shown())
        const width = editor.textArea.positionToRectangle(1).x - editor.textArea.positionToRectangle(0).x
        verify(width <= 40 - editor.textArea.leftPadding - editor.textArea.rightPadding + 1, width)
        compare(editor.text, "![Desk layout](:/" + desk + ")")
        editor.anchors.rightMargin = 0
    }

    // JOPL-0192: images shrink to the text column when the editor narrows and grow back to their
    // own width when it widens, with no undo step and no change to the Markdown.
    function test_imagesFollowTheColumn() {
        const desk = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1"
        const body = "![Desk layout](:/" + desk + ")"
        resources.entries = {[desk]: {state: "ready", kind: "image", title: "desk.png", mime: "image/png", source: pictureUrl}}
        editor.resources = resources
        editor.text = body
        tryVerify(() => imageCount() === 1, 5000, shown())
        verify(editor.insertResource(editor.reserveInsertion(editor.textArea.length), {id: imageId, title: "wide.png", mime: "image/png"}, whiteboard))
        const saved = body + "\n\n![wide.png](:/" + imageId + ")"
        compare(editor.text, saved)
        const widthAt = position => editor.textArea.positionToRectangle(position + 1).x - editor.textArea.positionToRectangle(position).x
        const dropped = shown().lastIndexOf("￼")
        compare(widthAt(0), 48)
        compare(widthAt(dropped), 96)

        editor.anchors.rightMargin = test.width - 40
        const column = 40 - editor.textArea.leftPadding - editor.textArea.rightPadding
        tryVerify(() => widthAt(0) <= column + 1 && widthAt(dropped) <= column + 1, 5000, widthAt(0) + " " + widthAt(dropped))
        verify(widthAt(0) > 0 && widthAt(dropped) > 0)
        compare(editor.text, saved)

        editor.anchors.rightMargin = 0
        tryVerify(() => widthAt(0) === 48 && widthAt(dropped) === 96, 5000, widthAt(0) + " " + widthAt(dropped))
        compare(editor.text, saved)
        // The drop is the only undo step: one Undo removes it and leaves nothing to undo.
        editor.textArea.undo()
        compare(editor.text, body)
        verify(!editor.textArea.canUndo, "resizing adds no undo step")
    }

    // JOPL-0185: without a resource API, or for a picture that cannot be read, images stay source.
    function test_resourceImagesNeedAPicture() {
        const desk = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1"
        const body = "![Desk layout](:/" + desk + ")"
        editor.text = body
        wait(0)
        compare(shown(), body)
        resources.entries = {[desk]: {state: "ready", kind: "image", title: "desk.png", mime: "image/png", source: "data:image/png;base64,AAAA"}}
        editor.resources = resources
        wait(0)
        compare(shown(), body)
        compare(editor.text, body)
    }

    // A drop inside code or source goes after it, so the code stays as written.
    function test_insertedAfterCode() {
        editor.text = "```\ncode line\n```"
        verify(editor.insertResource(editor.reserveInsertion(2), {id: "c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3", title: "warranty.pdf", mime: "application/pdf"}, ""))
        compare(editor.text, "```\ncode line\n```\n\n[warranty.pdf](:/c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3)")
    }

    // A body opens at its start with the view at the top, and an edit keeps the caret where it is
    // (JOPL-0181). tst_connected.qml opens the editor again with F2.
    function test_opensAtTheTop() {
        const flickable = editor.textArea.parent.parent as Flickable
        verify(flickable)
        let body = "First paragraph"
        for (let line = 1; line <= 60; ++line)
            body += "\n\nLine " + line
        editor.text = body
        verify(waitForPolish(editor.textArea))
        verify(flickable.contentHeight > flickable.height, "the body is taller than the editor")
        compare(editor.textArea.cursorPosition, 0)
        compare(flickable.contentY, 0)
        verify(!editor.textArea.canUndo, "loading adds nothing to undo")
        compare(editor.text, body)

        editor.textArea.cursorPosition = editor.textArea.length
        appendText("!")
        compare(editor.textArea.cursorPosition, editor.textArea.length, "an edit keeps the caret")
        tryVerify(() => flickable.contentY > 0, 1000, "the view follows the caret to the end")

        compare(editor.text, body + "!")
    }

    // JOPL-0048: Ctrl+F finds text typed since the last save without changing the draft or its undo
    // history. Enter, Shift+Enter, F3 and Shift+F3 move between the matches.
    function findMarks() {
        const marks = []
        for (const child of editor.textArea.children) {
            if (child.objectName === "findMatch" && child.current)
                marks.push(child)
        }
        return marks
    }

    function test_findInDraft() {
        const body = "Alpha beta\n\nGamma alpha"
        editor.text = body
        editor.textArea.cursorPosition = editor.textArea.length
        typeText(" and ALPHA")
        const draft = editor.text
        compare(draft, body + " and ALPHA")
        verify(editor.textArea.canUndo)
        const bar = editor.findBar
        verify(!bar.opened)

        keyClick(Qt.Key_F, Qt.ControlModifier)
        verify(bar.opened)
        tryCompare(bar.field, "activeFocus", true)
        typeText("alpha")
        compare(bar.matches.length, 3)
        // The search starts at the caret, which is after the last match, so it wraps to the first.
        compare(bar.current, 0)
        compare(editor.textArea.selectedText, "Alpha")
        compare(findChild(bar, "findStatus").text, "1 of 3")
        verify(waitForPolish(editor.textArea))
        compare(findMarks().length, 3)
        const mark = findMarks().find(item => item.start === positionOf("ALPHA"))
        const rect = editor.textArea.positionToRectangle(positionOf("ALPHA"))
        compare(mark.x, rect.x)
        compare(mark.y, rect.y)
        verify(mark.width > 0)

        keyClick(Qt.Key_Return)
        compare(editor.textArea.selectedText, "alpha")
        compare(editor.textArea.selectionStart, positionOf("alpha"))
        keyClick(Qt.Key_F3)
        compare(editor.textArea.selectedText, "ALPHA")
        keyClick(Qt.Key_Return)
        compare(bar.current, 0, "next wraps to the first match")
        keyClick(Qt.Key_Return, Qt.ShiftModifier)
        compare(editor.textArea.selectedText, "ALPHA", "previous wraps to the last match")
        keyClick(Qt.Key_F3, Qt.ShiftModifier)
        compare(editor.textArea.selectedText, "alpha")
        verify(bar.field.activeFocus, "moving keeps the focus in the field")

        findChild(bar, "findCase").click()
        verify(bar.caseSensitive)
        compare(bar.matches.length, 1)
        compare(editor.textArea.selectedText, "alpha")
        compare(findChild(bar, "findStatus").text, "1 of 1")
        findChild(bar, "findCase").click()
        compare(bar.matches.length, 3)

        // An edit while the bar is open finds the term in the new text.
        editor.textArea.insert(0, "alpha ")
        compare(bar.matches.length, 4)
        editor.textArea.remove(0, 6)
        compare(bar.matches.length, 3)
        compare(editor.text, draft)
        // Without a selected match, the status counts the matches.
        editor.textArea.cursorPosition = 0
        editor.textArea.insert(editor.textArea.length, "!")
        compare(bar.current, -1)
        compare(findChild(bar, "findStatus").text, "3 matches")
        editor.textArea.remove(editor.textArea.length - 1, editor.textArea.length)
        compare(editor.text, draft)

        bar.field.forceActiveFocus()
        keyClick(Qt.Key_Escape)
        verify(!bar.opened)
        tryCompare(editor.textArea, "activeFocus", true)
        compare(findMarks().length, 0)

        compare(editor.text, draft, "find leaves the draft as it was")
        verify(editor.textArea.canUndo)
        for (let step = 0; step < 50 && editor.textArea.canUndo; ++step)
            editor.textArea.undo()
        compare(shown(), "Alpha beta\nGamma alpha", "undo still removes the typed text")
    }

    // JOPL-0227: scrolling with find open keeps the mark of each match that stays near the view, and
    // makes marks only for the matches that come near it. New marks for all of them stalled each frame.
    function test_findMarksFollowScrolling() {
        const lines = []
        for (let line = 0; line < 400; ++line)
            lines.push("Line " + line + " has a term in it.")
        editor.text = lines.join("\n\n")
        const flickable = editor.textArea.parent.parent as Flickable
        verify(waitForPolish(editor.textArea))
        verify(flickable.contentHeight > 4 * flickable.height, "the body is several views tall")
        keyClick(Qt.Key_F, Qt.ControlModifier)
        const bar = editor.findBar
        typeText("term")
        compare(bar.total, 400)
        const marked = () => findMarks().map(mark => mark.start).sort((a, b) => a - b)
        const nearView = () => editor.textArea.nearView(bar.matches).map(match => match.start)
        verify(waitForPolish(editor.textArea))
        compare(marked(), nearView())
        verify(marked().length < 400, "only the matches near the view are marked")

        for (let step = 0; step < 10; ++step) {
            const before = new Map(findMarks().map(mark => [mark.start, mark]))
            flickable.contentY += flickable.height / 4
            verify(waitForPolish(editor.textArea))
            compare(marked(), nearView(), "the marks follow the view")
            let stayed = 0
            for (const mark of findMarks()) {
                if (!before.has(mark.start))
                    continue
                compare(before.get(mark.start), mark, "a match that stays near the view keeps its mark")
                ++stayed
            }
            verify(stayed > 0, "some matches stay near the view")
            const rect = editor.textArea.positionToRectangle(findMarks()[0].start)
            compare(findMarks()[0].x, rect.x)
            compare(findMarks()[0].y, rect.y)
        }
        compare(bar.total, 400, "scrolling keeps the count")
        keyClick(Qt.Key_Escape)
        verify(!bar.opened)
        compare(findMarks().length, 0)
    }

    function test_findReportsNoMatches() {
        editor.text = "Some words"
        keyClick(Qt.Key_F, Qt.ControlModifier)
        const bar = editor.findBar
        typeText("missing")
        compare(bar.matches.length, 0)
        compare(bar.current, -1)
        const status = findChild(bar, "findStatus")
        verify(status.text)
        compare(status.text, "No matches")
        compare(status.color, Kirigami.Theme.negativeTextColor)
        verify(!findChild(bar, "findNext").enabled)
        verify(!findChild(bar, "findPrevious").enabled)
        compare(editor.textArea.selectedText, "")
        // F3 with no match changes nothing.
        keyClick(Qt.Key_F3)
        compare(editor.text, "Some words")
        findChild(bar, "findClose").click()
        verify(!bar.opened)
        tryCompare(editor.textArea, "activeFocus", true)
    }

    // A selection on one line becomes the term, and a match far down the note scrolls into view.
    function test_findRevealsTheMatch() {
        let body = "First paragraph"
        for (let line = 1; line <= 60; ++line)
            body += "\n\nLine " + line
        editor.text = body + "\n\nThe needle"
        verify(waitForPolish(editor.textArea))
        const flickable = editor.textArea.parent.parent as Flickable
        verify(flickable)
        compare(flickable.contentY, 0)
        editor.textArea.select(0, 5)
        keyClick(Qt.Key_F, Qt.ControlModifier)
        compare(editor.findBar.field.text, "First")
        editor.findBar.field.selectAll()
        typeText("needle")
        compare(editor.textArea.selectedText, "needle")
        const rect = editor.textArea.positionToRectangle(positionOf("needle"))
        verify(flickable.contentY > 0)
        verify(rect.y >= flickable.contentY && rect.y + rect.height <= flickable.contentY + flickable.height,
               "the match shows in the editor")
        // The bar takes room below the text instead of covering it.
        const barTop = editor.findBar.mapToItem(editor, 0, 0).y
        verify(flickable.mapToItem(editor, 0, flickable.height).y <= barTop)
    }
}
