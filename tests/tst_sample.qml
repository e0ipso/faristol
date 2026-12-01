import QtTest
import "../src/Sample.js" as Sample

TestCase {
    name: "SampleLibrary"

    function test_nestedNotebook() {
        const procedure = Sample.books.find(book => book.id === "proc")
        const parent = Sample.books.find(book => book.id === procedure.parent_id)
        compare(parent.title, "Bravo")
        compare(parent.parent_id, "work")
        verify(Sample.notes().some(note => note.parent_id === procedure.id))
    }

    function test_codeCopyPreservesWhitespace() {
        const blocks = Sample.sections("Example\n\n~~~sh\n  echo hello\n~~~\n\nEnd", 1)
        compare(blocks.length, 3)
        compare(blocks[1].kind, "code")
        compare(blocks[1].lang, "sh")
        compare(blocks[1].text, "  echo hello")
    }
}
