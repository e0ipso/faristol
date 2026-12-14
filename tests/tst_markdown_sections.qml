import QtQuick
import QtTest
import "../src/MarkdownSections.js" as MarkdownSections

TestCase {
    name: "MarkdownSections"

    function test_codeCopyPreservesWhitespace() {
        const blocks = MarkdownSections.sections("Example\n\n~~~sh\n  echo hello\n~~~\n\nEnd", 1)
        compare(blocks.length, 3)
        compare(blocks[1].kind, "code")
        compare(blocks[1].lang, "sh")
        compare(blocks[1].text, "  echo hello")
    }

    function test_htmlNoteIsOneSection() {
        const body = "<p>Hello</p>\n~~~sh\nnot a fence\n~~~"
        compare(MarkdownSections.sections(body, 2), [{kind: "html", text: body}])
        compare(MarkdownSections.sections("", 1), [])
    }

    // JOPL-0128: lines that hold only resource images become image sections.
    function test_displaySectionsSplitResourceImages() {
        const a = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1", b = "B2B2B2B2B2B2B2B2B2B2B2B2B2B2B2B2"
        const body = "Intro\n![First](:/" + a + ")\n\n  ![](:/" + b + " \"Title\") ![Second](:/" + a + ")\n\n" +
            "Inline ![kept](:/" + a + ") text\n\n    ![indented code](:/" + a + ")\n\n![web](https://example.com/a.png)\n\n" +
            "~~~\n![fenced](:/" + a + ")\n~~~"
        compare(MarkdownSections.displaySections(body, 1), [
            {kind: "markdown", text: "Intro"},
            {kind: "image", id: a, alt: "First", text: "![First](:/" + a + ")"},
            {kind: "image", id: b.toLowerCase(), alt: "", text: "![](:/" + b + " \"Title\")"},
            {kind: "image", id: a, alt: "Second", text: "![Second](:/" + a + ")"},
            {kind: "markdown", text: "\nInline ![kept](:/" + a + ") text\n\n    ![indented code](:/" + a + ")\n\n![web](https://example.com/a.png)\n"},
            {kind: "code", lang: "", text: "![fenced](:/" + a + ")"}
        ])
        // Search text and tags still come from sections(), which keeps image lines in the prose.
        compare(MarkdownSections.sections(body, 1)[0].kind, "markdown")
        compare(MarkdownSections.displaySections("<p><img src=\":/" + a + "\"></p>", 2), [{kind: "html", text: "<p><img src=\":/" + a + "\"></p>"}])
    }

    // JOPL-0129: a line with one link that the caller knows as an attachment, perhaps a list item,
    // is an attachment section, and an HTML note splits at each <video> element whose source is a
    // resource.
    function test_displaySectionsSplitAttachments() {
        const pdf = "c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3", video = "B2B2B2B2B2B2B2B2B2B2B2B2B2B2B2B2"
        const note = "11111111111111111111111111111111"
        const body = "Keep:\n\n- [warranty.pdf](:/" + pdf + " \"Title\")\n2. [b](:/" + pdf + ")\n" +
            "Inline [x](:/" + pdf + ") text\n[a](:/" + pdf + ") [b](:/" + pdf + ")\n" +
            "[web](https://example.com)\n    [code](:/" + pdf + ")\n\n[Note](:/" + note + ")"
        compare(MarkdownSections.attachmentLinkIds(body, 1), [pdf, note])
        compare(MarkdownSections.displaySections(body, 1), [{kind: "markdown", text: body}])
        compare(MarkdownSections.displaySections(body, 1, id => id === pdf), [
            {kind: "markdown", text: "Keep:\n"},
            {kind: "attachment", id: pdf, alt: "warranty.pdf", text: "- [warranty.pdf](:/" + pdf + " \"Title\")"},
            {kind: "attachment", id: pdf, alt: "b", text: "2. [b](:/" + pdf + ")"},
            {kind: "markdown", text: "Inline [x](:/" + pdf + ") text\n[a](:/" + pdf + ") [b](:/" + pdf + ")\n" +
                                     "[web](https://example.com)\n    [code](:/" + pdf + ")\n\n[Note](:/" + note + ")"}
        ])
        const html = "<p>Intro</p><video controls title='Tour'><source src=\":/" + video + "\"></video>" +
            "<VIDEO src=:/" + video + "></VIDEO><p>After</p><video src=\"https://e.test/a.webm\"></video>"
        compare(MarkdownSections.displaySections(html, 2), [
            {kind: "html", text: "<p>Intro</p>"},
            {kind: "video", id: video.toLowerCase(), alt: "Tour", text: "<video controls title='Tour'><source src=\":/" + video + "\"></video>"},
            {kind: "video", id: video.toLowerCase(), alt: "", text: "<VIDEO src=:/" + video + "></VIDEO>"},
            {kind: "html", text: "<p>After</p><video src=\"https://e.test/a.webm\"></video>"}
        ])
        // A ready video or file inside prose shows its name; only an image gets its data URL.
        const ready = {state: "ready", kind: "video", title: "tour.webm", source: "file:///tmp/tour.webm"}
        compare(MarkdownSections.resolveResourceImages("See ![t](:/" + video + ")", "markdown", () => ready), "See *tour.webm*")
        compare(MarkdownSections.resolveResourceImages("<img src=\":/" + video + "\">", "html", () => ready), "<em>tour.webm</em>")
    }

    function test_readableTextDropsMarkdownSyntax_data() {
        return [
            {tag: "link", body: "Read the [console guide](https://example.com/a \"Title\") first.", expected: "Read the console guide first."},
            {tag: "reference", body: "See [the docs][docs].\n\n[docs]: https://example.com", expected: "See the docs."},
            {tag: "image", body: "![Diagram](img/a.png) below", expected: "below"},
            {tag: "autolink", body: "Go to <https://example.com>.", expected: "Go to https://example.com."},
            {tag: "emphasis", body: "**Bold**, *em*, __strong__, _under_ and ~~gone~~", expected: "Bold, em, strong, under and gone"},
            {tag: "identifier", body: "Set field_mpx_gated and 2 * 3 * 4", expected: "Set field_mpx_gated and 2 * 3 * 4"},
            {tag: "inline code", body: "Run `ddev **x**` now", expected: "Run ddev **x** now"},
            {tag: "heading", body: "## Setup ##\n\nText", expected: "Setup Text"},
            {tag: "lists", body: "- one\n* two\n1. three\n- [x] done", expected: "one two three done"},
            {tag: "quote", body: "> quoted\n> > nested", expected: "quoted nested"},
            {tag: "rule", body: "Above\n\n---\n\nBelow", expected: "Above Below"},
            {tag: "table", body: "| Tier | Term ID |\n| --- | :---: |\n| OG | 20237 |", expected: "Tier · Term ID OG · 20237"},
            {tag: "prose pipe", body: "Use a || b here", expected: "Use a || b here"},
            {tag: "fence", body: "Drop into a console:\n\n~~~sh\nddev drush\n~~~\n\nThen load", expected: "Drop into a console: ddev drush Then load"},
            {tag: "backtick fence", body: "```php\n$v->save();\n```", expected: "$v->save();"},
            {tag: "escape", body: "A \\*literal\\* star", expected: "A *literal* star"},
            // JOPL-0175: character references show the character, as the reader does.
            {tag: "decimal reference", body: "**(foo)**&#98;ar", expected: "(foo)bar"},
            {tag: "hex reference", body: "&#x61;**(b)**", expected: "a(b)"},
            {tag: "named references", body: "Fish &amp; rice &copy; &eacute;t&eacute; &bogus; &#0;", expected: "Fish & rice © été &bogus; �"},
            {tag: "decoded syntax stays text", body: "&#42;not em&#42; and &lt;b&gt;", expected: "*not em* and <b>"},
            {tag: "escaped reference", body: "Keep \\&#98; and \\&amp; literal", expected: "Keep &#98; and &amp; literal"},
            {tag: "code span reference", body: "Run `&#98;` and `&amp;`", expected: "Run &#98; and &amp;"}
        ]
    }

    function test_readableTextDropsMarkdownSyntax(data) {
        compare(MarkdownSections.readableText(data.body, 1), data.expected)
    }

    function test_readableTextFromHtml() {
        compare(MarkdownSections.readableText("<p>Fish &amp; <b>rice</b></p><script>x()</script><p>done</p>", 2),
                "Fish & rice done")
    }

    function test_tags_data() {
        return [
            {tag: "prose", body: "Plan the #work week and #café-2 now", expected: ["work", "café-2"]},
            {tag: "line start and brackets", body: "#todo first\n\n(#later) and #done.", expected: ["todo", "later", "done"]},
            {tag: "heading marker", body: "# Heading\n\n## Notes #wip", expected: ["wip"]},
            {tag: "code span", body: "Run `#notatag` then #real", expected: ["real"]},
            {tag: "fenced code", body: "Before #a\n\n```sh\n#comment\n```\n\nAfter", expected: ["a"]},
            {tag: "indented code", body: "Intro\n\n    #define X\n\nOutro", expected: []},
            {tag: "url fragment", body: "See https://example.com/page#part and [x](https://e.test/#frag) and <https://e.test/#a>", expected: []},
            {tag: "link text", body: "[#linked](https://example.com) stays a link", expected: []},
            {tag: "glued to code span", body: "`x`#tag and `y`(#ok", expected: ["ok"]},
            {tag: "glued to link", body: "[a](b)#tag, [c](d) #ok and <https://e.test>#no", expected: ["ok"]},
            {tag: "glued and numbers", body: "issue#12, #12 and C# and \\#escaped", expected: []},
            {tag: "html note", body: "<p>#html</p>", markup: 2, expected: []}
        ]
    }

    function test_tags(data) {
        compare(MarkdownSections.tags(data.body, data.markup ?? 1), data.expected)
    }

    function test_linkTags() {
        compare(MarkdownSections.linkTags("Plan #work, `#code` and [#x](https://e.test)\n\n    #indented"),
                "Plan [#work](faristol-tag:work), `#code` and [#x](https://e.test)\n\n    #indented")
        compare(MarkdownSections.linkTags("# Heading #wip"), "# Heading [#wip](faristol-tag:wip)")
        compare(MarkdownSections.linkedTag("faristol-tag:caf%C3%A9"), "café")
        compare(MarkdownSections.linkedTag("https://example.com/#work"), "")
        compare(MarkdownSections.searchedTag("#work"), "work")
        compare(MarkdownSections.searchedTag("#work notes"), "")
        compare(MarkdownSections.searchedTag("work"), "")
    }

    function test_readableTextDropsImages_data() {
        return [
            {tag: "alt text", body: "Before ![Gate diagram](img/gate.png) after", expected: "Before after"},
            {tag: "no alt text", body: "Before ![](img/gate.png) after", expected: "Before after"},
            {tag: "reference image", body: "Before ![Gate diagram][fig] after\n\n[fig]: img/gate.png", expected: "Before after"},
            {tag: "linked image", body: "[![Badge](badge.svg)](https://example.com) and [the docs](https://example.com)", expected: "and the docs"},
            {tag: "escaped bang", body: "Wow\\![link](https://example.com)", expected: "Wow!link"}
        ]
    }

    function test_readableTextDropsImages(data) {
        compare(MarkdownSections.readableText(data.body, 1), data.expected)
    }
    // JOPL-0138: the title of an imported file.
    function test_importTitle_data() {
        return [
            {tag: "atx", body: "Intro\n\n## The *real* title ##\n\n# Later", fileName: "a.md", expected: "The real title"},
            {tag: "setext", body: "Trip plan\n=========\n\nText", fileName: "a.md", expected: "Trip plan"},
            {tag: "fenced heading is code", body: "~~~\n# not this\n~~~\n\nPlain", fileName: "Notes.final.md", expected: "Notes.final"},
            {tag: "list before rule", body: "- item\n---", fileName: "List.markdown", expected: "List"},
            {tag: "empty heading", body: "#\n\nText", fileName: ".md", expected: ".md"}
        ]
    }

    function test_importTitle(data) {
        compare(MarkdownSections.importTitle(data.body, data.fileName), data.expected)
    }

    // The title of a draft saved with an empty title field.
    function test_draftTitle_data() {
        const longLine = "word ".repeat(30).trim()
        return [
            {tag: "first line", body: "\n\n  Groceries for **Saturday**  \n- eggs", expected: "Groceries for Saturday"},
            {tag: "heading near the top wins", body: "Some intro line\n\n# Trip to *Mallorca*\n\nText", expected: "Trip to Mallorca"},
            {tag: "setext heading", body: "Intro\n\nPlan\n====", expected: "Plan"},
            {tag: "late heading loses", body: "One\n\nTwo\n\nThree\n\nFour\n\nFive\n\n## Details", expected: "One"},
            {tag: "list item", body: "- [ ] buy milk\n- eggs", expected: "buy milk"},
            {tag: "attachment link", body: "[report.pdf](:/a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1)", expected: "report.pdf"},
            {tag: "image only", body: "![](:/a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1)", expected: ""},
            {tag: "code is skipped", body: "```\ncode first\n```\nThen prose", expected: "Then prose"},
            {tag: "rule is skipped", body: "***\n\nAfter the rule", expected: "After the rule"},
            {tag: "empty", body: "  \n\t\n", expected: ""},
            {tag: "long line ends at a word", body: longLine, expected: "word ".repeat(16).trim() + "…"},
            {tag: "long word is cut", body: "x".repeat(100), expected: "x".repeat(80) + "…"},
            {tag: "80 characters stay", body: "y".repeat(80), expected: "y".repeat(80)}
        ]
    }

    function test_draftTitle(data) {
        compare(MarkdownSections.draftTitle(data.body), data.expected)
    }

    function test_withoutTitleLine_data() {
        return [
            {tag: "paragraph line", body: "Groceries for **Saturday**\n\n- eggs", title: "Groceries for Saturday", expected: "\n- eggs"},
            {tag: "blank lines first", body: "\r\n\r\nTitle\r\n\r\nText", title: "Title", expected: "\r\nText"},
            {tag: "atx heading", body: "# Trip plan #\nText", title: "Trip plan", expected: "Text"},
            {tag: "setext heading", body: "Trip plan\n---------\nText", title: "Trip plan", expected: "Text"},
            {tag: "only the line", body: "Title", title: "Title", expected: ""},
            {tag: "paragraph goes on", body: "Title\nmore of it", title: "Title", expected: "Title\nmore of it"},
            {tag: "list item stays", body: "- Title\n- next", title: "Title", expected: "- Title\n- next"},
            {tag: "quote stays", body: "> Title", title: "Title", expected: "> Title"},
            {tag: "indented code stays", body: "    Title", title: "Title", expected: "    Title"},
            {tag: "other text stays", body: "Intro\n\nTitle", title: "Title", expected: "Intro\n\nTitle"},
            {tag: "no title", body: "Title", title: "", expected: "Title"},
            {tag: "tag line is not a heading", body: "#Title\nText", title: "#Title", expected: "#Title\nText"}
        ]
    }

    function test_withoutTitleLine(data) {
        compare(MarkdownSections.withoutTitleLine(data.body, data.title, 1), data.expected)
    }

    function test_withoutTitleLineKeepsHtml() {
        compare(MarkdownSections.withoutTitleLine("Title\n\n<p>x</p>", "Title", 2), "Title\n\n<p>x</p>")
    }

    function test_resourceLinks() {
        const a = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1", b = "B2B2B2B2B2B2B2B2B2B2B2B2B2B2B2B2"
        const body = "![x](:/" + a + ") [y](:/" + b + ") <img src=\":/" + a + "\">\n\n[ref]: :/" + b + "\n" +
            "[web](https://example.com/:/" + a + ") [short](:/abc)"
        compare(MarkdownSections.resourceLinks(body), [a, b.toLowerCase()])
        compare(MarkdownSections.resourceLinks("No links"), [])
    }
    // JOPL-0160, JOPL-0161: inline resource images get the library's source or show their name.
    function test_resolveResourceImages() {
        const a = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1", b = "B2B2B2B2B2B2B2B2B2B2B2B2B2B2B2B2"
        const entries = {}
        entries[a] = {state: "ready", title: "desk.png", source: "data:image/png;base64,AAAA"}
        entries[b.toLowerCase()] = {state: "failed", title: "", reason: "gone"}
        const lookup = id => entries[id] ?? {state: "loading"}
        const markdown = "Sketch ![Desk](:/" + a + ") and ![Lost_one](:/" + b + " \"t\")\n" +
            "- item ![x](:/cccccccccccccccccccccccccccccccc)\n> quote ![q](:/" + a + ")\n" +
            "Code `![c](:/" + a + ")`\n\n    ![indented](:/" + a + ")\n<div>![html](:/" + a + ")</div>"
        compare(MarkdownSections.resolveResourceImages(markdown, "markdown", lookup),
                "Sketch ![Desk](data:image/png;base64,AAAA) and *Image not available: Lost\\_one*\n" +
                "- item *Loading image “x”…*\n> quote ![q](data:image/png;base64,AAAA)\n" +
                "Code `![c](:/" + a + ")`\n\n    ![indented](:/" + a + ")\n<div>![html](:/" + a + ")</div>")
        compare(MarkdownSections.resourceImageIds(markdown, "markdown"), [a, b.toLowerCase(), "cccccccccccccccccccccccccccccccc"])

        const html = "<p><img alt=\"Desk\" src=\":/" + a + "\" width=\"40\"> <IMG SRC=':/" + b + "'> " +
            "<img src=\"https://example.com/a.png\"> <img src=\":/cccccccccccccccccccccccccccccccc\" alt='A <b>'></p>"
        compare(MarkdownSections.resolveResourceImages(html, "html", lookup),
                "<p><img alt=\"Desk\" src=\"data:image/png;base64,AAAA\" width=\"40\"> <em>Image not available: " + b.toLowerCase() + "</em> " +
                "<img src=\"https://example.com/a.png\"> <em>Loading image “A &lt;b&gt;”…</em></p>")
        compare(MarkdownSections.resourceImageIds(html, "html"), [a, b.toLowerCase(), "cccccccccccccccccccccccccccccccc"])
        compare(MarkdownSections.resourceImageIds("No images", "markdown"), [])
    }

    // NoteChunks is a C++ type that the test lint run cannot resolve without the build, so the test
    // makes it from a string.
    readonly property var chunks: Qt.createQmlObject("import com.canpicasoft.faristol.markdown; NoteChunks { size: 64 }", this)

    // The parts that NoteChunks makes of `body`, once they are ready.
    function partsOf(body, markup = 1) {
        chunks.body = ""
        chunks.markup = markup
        chunks.body = body
        tryVerify(() => chunks.parts.length > 0, 5000)
        return chunks.parts
    }

    // JOPL-0212: a long body splits into parts that join to the body. A part starts only with a
    // paragraph, a heading or a fenced block, never inside a list, a quote, a table, indented text
    // or an HTML block that runs across blank lines.
    function test_chunksKeepBlocksWhole() {
        const filler = "A paragraph that is long enough to pass the part size of this test, more or less."
        const blocks = [
            "# Heading", filler,
            "- one\n- two", "- three after a blank line", "  continued item",
            "1. first", "2. second",
            "> quoted", "> more quote",
            "| A | B |\n| - | - |\n| 1 | 2 |",
            "<!-- a comment", filler, "that ends here -->",
            "<pre>", filler, "</pre>",
            "    indented code", "    more code",
            "```\ncode " + filler + "\n```",
            filler, "Last " + filler
        ]
        const body = blocks.join("\n\n") + "\n"
        const parts = partsOf(body)
        verify(parts.length > 3, "the body splits: " + parts.length)
        compare(parts.join(""), body)
        for (let index = 1; index < parts.length; ++index) {
            const start = parts[index]
            verify(/^(# |A paragraph|```|Last )/.test(start), "part " + index + " starts a block: " + JSON.stringify(start.slice(0, 30)))
            verify(!/^that ends here/.test(start) && !/^<\/pre>/.test(start), "an HTML block stays whole")
        }
        const comment = parts.find(part => part.includes("<!-- a comment"))
        verify(comment.includes("that ends here -->"), "a comment across blank lines stays in one part")
    }

    function test_chunksShortAndEmptyBodies() {
        compare(partsOf("Short body"), ["Short body"])
        chunks.body = ""
        compare(chunks.parts, [])
    }

    // A part that uses a link reference definition from another part still resolves it.
    function test_chunksCarryReferenceDefinitions() {
        const filler = "A paragraph that is long enough to pass the part size of this test, more or less."
        const body = "See [the site][site].\n\n" + filler + "\n\n" + filler + "\n\n[site]: https://example.com\n"
        const parts = partsOf(body)
        verify(parts.length > 1)
        for (const part of parts)
            verify(part.endsWith("\n\n[site]: https://example.com"), JSON.stringify(part))
    }

    // JOPL-0217: a long HTML body splits between its top-level elements, never inside one, and each
    // part after the first carries the body's style sheets.
    function test_chunksCutHtmlBetweenElements() {
        const filler = "A paragraph that is long enough to pass the part size of this test, more or less."
        const blocks = [
            "<style>p { color: red; }</style>", "<h1>Title</h1>", "<p>" + filler + "</p>",
            "<div><p>" + filler + "</p><p>" + filler + "</p></div>",
            "<!-- a <p> in a comment -->", "<p>" + filler + "<br>" + filler + "</p>",
            "<table><tr><td>" + filler + "</td></tr></table>", "<p>Last " + filler + "</p>"
        ]
        const body = "<html><body>" + blocks.join("\n") + "</body></html>"
        const parts = partsOf(body, 2)
        verify(parts.length > 3, "the body splits: " + parts.length)
        const style = "<style>p { color: red; }</style>"
        compare(parts[0] + parts.slice(1).map(part => part.slice(style.length)).join(""), body)
        for (let index = 1; index < parts.length; ++index) {
            verify(parts[index].startsWith(style), "part " + index + " starts with the style sheets")
            const start = parts[index].slice(style.length)
            verify(/^\s*(<p>|<div>|<table>|<!--|<\/body>)/.test(start), "part " + index + " starts an element: " + JSON.stringify(start.slice(0, 30)))
        }
        verify(parts.find(part => part.includes("<div>")).includes("</div>"), "a top-level element stays in one part")
        chunks.markup = 1
    }

    // JOPL-0217: NoteChunks places the parts in a column, with estimated heights until the reader
    // reports the laid-out ones, and lists only the parts that the reader shows.
    function test_chunksPlaceParts() {
        const filler = "A paragraph that is long enough to pass the part size of this test, more or less."
        const parts = partsOf(Array.from({length: 10}, () => filler).join("\n\n"))
        verify(parts.length > 3)
        chunks.columnWidth = 100
        chunks.lineHeight = 10
        chunks.characterWidth = 5
        chunks.paragraphSpacing = 2
        chunks.spacing = 4
        compare(chunks.count, parts.length)
        compare(chunks.partY(0), 0)
        // Each part's estimate is its wrapped lines plus one line and the spacing per paragraph.
        const estimate = Math.ceil(parts[0].length * 5 / 100) * 10 + (parts[0].split(/\n[ \t]*\n/).length) * 12
        compare(chunks.partHeight(0), estimate)
        compare(chunks.partY(1), estimate + 4)
        compare(chunks.partAt(estimate + 5), 1)
        compare(chunks.partAt(-10), 0)
        compare(chunks.partAt(1e9), parts.length - 1)

        const before = chunks.partY(2)
        verify(!chunks.partMeasured(1))
        chunks.setPartHeight(1, chunks.partHeight(1) + 30)
        verify(chunks.partMeasured(1))
        compare(chunks.partY(2), before + 30, "the parts after a resized part move")
        compare(chunks.contentHeight, chunks.partY(parts.length - 1) + chunks.partHeight(parts.length - 1))

        chunks.showParts(1, 2, parts.length - 1)
        compare(chunks.window.rowCount(), 3)
        chunks.showParts(2, 3, -1)
        compare(chunks.window.rowCount(), 2)
        // A new width drops the heights of the parts that are not shown, but keeps the shown ones
        // until they report again.
        chunks.setPartHeight(2, 80)
        chunks.setPartHeight(1, 500)
        chunks.columnWidth = 200
        verify(chunks.partHeight(1) < 500, "a hidden part takes its estimate again")
        compare(chunks.partHeight(2), 80)
        chunks.showParts(0, -1, -1)
    }
}
