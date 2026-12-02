import QtQuick
import QtTest
import "../src" as Folio
import "../src/NotebookArtwork.js" as NotebookArtwork

TestCase {
    id: test
    name: "ArtworkCatalog"
    when: windowShown
    width: 120
    height: 60

    // PRD.md requires at least 20 distinct motifs.
    readonly property int minimumCatalogSize: 20

    Component {
        id: jacketComponent
        Folio.Jacket {
            width: 80
            height: 32
            paper: "#ff0000"
            ink: "#00ff00"
            spot: "#0000ff"
        }
    }

    function paletteKey(palette) {
        return palette.join(",")
    }

    Component {
        id: paintSpy
        SignalSpy { signalName: "painted" }
    }

    // Counts canvas pixels that differ from the opaque paper.
    function markedPixels(canvas) {
        const pixels = canvas.getContext("2d").getImageData(0, 0, canvas.width, canvas.height).data
        const paper = [255, 0, 0, 255]
        let marked = 0
        for (let i = 0; i < pixels.length; i += 4) {
            if (pixels[i] !== paper[0] || pixels[i + 1] !== paper[1]
                    || pixels[i + 2] !== paper[2] || pixels[i + 3] !== paper[3])
                ++marked
        }
        return marked
    }

    // Returns how many pixels of the painted jacket are not the paper.
    function paintedMarks(motif) {
        const jacket = createTemporaryObject(jacketComponent, test, {motif: motif})
        verify(jacket, "Could not create a jacket for motif " + motif)
        const canvas = jacket.children.find(child => child instanceof Canvas)
        verify(canvas, "Jacket.qml has no canvas")
        const spy = createTemporaryObject(paintSpy, test, {target: canvas})
        spy.wait(5000)
        return markedPixels(canvas)
    }

    function test_catalogHasDistinctPalettes() {
        const palettes = NotebookArtwork.palettes
        verify(palettes.length >= minimumCatalogSize,
               "The catalog has " + palettes.length + " palettes, fewer than " + minimumCatalogSize)
        const keys = palettes.map(paletteKey)
        compare(new Set(keys).size, keys.length, "The catalog repeats a palette")
        for (let motif = 0; motif < palettes.length; ++motif) {
            const artwork = NotebookArtwork.forMotif(motif)
            compare(artwork.motif, motif)
            compare([artwork.paper, artwork.ink, artwork.spot], palettes[motif])
        }
    }

    function test_everyMotifHasArtwork() {
        // A motif without a case in Jacket.qml paints only the paper.
        compare(paintedMarks(NotebookArtwork.palettes.length), 0, "The paper-only control painted marks")
        for (let motif = 0; motif < NotebookArtwork.palettes.length; ++motif)
            verify(paintedMarks(motif) > 0, "Jacket.qml has no artwork for motif " + motif)
    }

    function test_idAllocationIsDeterministic() {
        for (const id of ["22222222222222222222222222222222", "33333333333333333333333333333333", "work", ""]) {
            const first = NotebookArtwork.forNotebookId(id)
            compare(NotebookArtwork.forNotebookId(id), first, "Unstable artwork for ID '" + id + "'")
            verify(first.motif >= 0 && first.motif < NotebookArtwork.palettes.length)
            compare(first, NotebookArtwork.forMotif(first.motif))
        }
    }

    function test_coverFallback_data() {
        return [
            {tag: "negative", cover: -1},
            {tag: "too large", cover: NotebookArtwork.palettes.length},
            {tag: "non-integer", cover: 2.5},
            {tag: "missing", cover: undefined}
        ]
    }

    function test_coverFallback(data) {
        const id = "22222222222222222222222222222222"
        const fallback = NotebookArtwork.forNotebookId(id)
        // A clamped, truncated or rounded cover must not match the ID motif by chance.
        verify(![0, 2, 3, NotebookArtwork.palettes.length - 1].includes(fallback.motif),
               "Choose a fixture ID whose motif differs from the coerced covers")
        const book = data.cover === undefined ? {id: id} : {id: id, cover: data.cover}
        compare(NotebookArtwork.forNotebook(book), fallback)
    }

    function test_validCoverWins() {
        const id = "22222222222222222222222222222222"
        const cover = (NotebookArtwork.forNotebookId(id).motif + 1) % NotebookArtwork.palettes.length
        compare(NotebookArtwork.forNotebook({id: id, cover: cover}), NotebookArtwork.forMotif(cover))
    }
}
