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

    function test_readableTextDropsMarkdownSyntax_data() {
        return [
            {tag: "link", body: "Read the [console guide](https://example.com/a \"Title\") first.", expected: "Read the console guide first."},
            {tag: "reference", body: "See [the docs][docs].\n\n[docs]: https://example.com", expected: "See the docs."},
            {tag: "image", body: "![Diagram](img/a.png) below", expected: "Diagram below"},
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
            {tag: "escape", body: "A \\*literal\\* star", expected: "A *literal* star"}
        ]
    }

    function test_readableTextDropsMarkdownSyntax(data) {
        compare(MarkdownSections.readableText(data.body, 1), data.expected)
    }

    function test_readableTextFromHtml() {
        compare(MarkdownSections.readableText("<p>Fish &amp; <b>rice</b></p><script>x()</script><p>done</p>", 2),
                "Fish & rice done")
    }
}
