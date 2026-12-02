import QtTest
import "../src/Sample.js" as Sample

TestCase {
    name: "Fixture"

    function test_nestedNotebook() {
        const procedure = Sample.books.find(book => book.id === "proc")
        const parent = Sample.books.find(book => book.id === procedure.parent_id)
        compare(parent.title, "Bravo")
        compare(parent.parent_id, "work")
        verify(Sample.notes().some(note => note.parent_id === procedure.id))
    }
}
