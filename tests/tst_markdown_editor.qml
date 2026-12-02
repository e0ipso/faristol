import QtQuick
import QtTest
import "../src" as Folio

// The WYSIWYG Markdown editor (JOPL-0132): formatted display, byte-for-byte saves of untouched
// text, the Markdown it writes for edited text, and video shown as its source.
TestCase {
    id: test
    name: "MarkdownEditor"
    when: windowShown
    width: 640
    height: 480

    readonly property string video: ":/b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2"

    Folio.MarkdownEditor {
        id: editor
        anchors.fill: parent
        focus: true
    }

    function init() {
        editor.text = ""
        editor.forceActiveFocus()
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
            {tag: "unclosed fence", body: "Text\n\n```\nnot closed"}
        ]
    }

    function test_untouchedBodiesSaveByteForByte(data) {
        editor.text = data.body
        compare(editor.text, data.body)
        touch(0)
        compare(editor.text, data.body, "a document whose text is unchanged writes the body unchanged")
        touch(editor.textArea.length)
        compare(editor.text, data.body)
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
            {tag: "link", body: "[Folio](<https://example.com/a b>) site", typed: "!", written: "[Folio](<https://example.com/a b>) site!"},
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
}
