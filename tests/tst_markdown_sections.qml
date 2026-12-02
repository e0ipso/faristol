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
}
