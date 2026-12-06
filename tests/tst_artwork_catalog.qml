import QtQuick
import QtTest
import "../src" as Faristol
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
        Faristol.Jacket {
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
            const artwork = NotebookArtwork.forMotif(motif, false)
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

    function test_resizedJacketCropsArtwork_data() {
        return [
            {tag: "wide card", width: 400, height: 80},
            {tag: "tall card", width: 160, height: 160}
        ]
    }

    function test_resizedJacketCropsArtwork(data) {
        const jacket = createTemporaryObject(jacketComponent, test, {motif: 7, width: 400, height: 160})
        verify(jacket)
        const canvas = jacket.children.find(child => child instanceof Canvas)
        const spy = createTemporaryObject(paintSpy, test, {target: canvas})
        spy.wait(5000)
        const x = (jacket.width - data.width) / 2
        const y = (jacket.height - data.height) / 2
        const context = canvas.getContext("2d")
        const expected = context.getImageData(x, y, data.width, data.height).data

        jacket.width = data.width
        jacket.height = data.height
        spy.wait(5000)
        const actual = context.getImageData(0, 0, data.width, data.height).data
        compare(actual.length, expected.length)
        for (let i = 0; i < actual.length; ++i) {
            if (actual[i] !== expected[i])
                fail("The resized artwork differs from the centered crop at byte " + i)
        }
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

    // A valid override wins over the fixture cover and the ID; an invalid one falls through (JOPL-0069).
    function test_overridePrecedence_data() {
        const count = NotebookArtwork.palettes.length
        return [
            {tag: "override over cover", cover: 1, override: 5, motif: 5},
            {tag: "stored string", cover: 1, override: "6", motif: 6},
            {tag: "override over ID", cover: undefined, override: 7, motif: 7},
            {tag: "invalid to cover", cover: 1, override: count, motif: 1},
            {tag: "text to cover", cover: 1, override: "banana", motif: 1},
            {tag: "fraction to cover", cover: 1, override: 2.5, motif: 1},
            {tag: "empty to cover", cover: 1, override: "", motif: 1},
            {tag: "invalid to ID", cover: undefined, override: -1, motif: -1},
            {tag: "missing to ID", cover: undefined, override: undefined, motif: -1}
        ]
    }

    function test_overridePrecedence(data) {
        const id = "22222222222222222222222222222222"
        const book = data.cover === undefined ? {id: id} : {id: id, cover: data.cover}
        const motif = data.motif < 0 ? NotebookArtwork.forNotebookId(id).motif : data.motif
        for (const dark of [false, true])
            compare(NotebookArtwork.forNotebook(book, dark, data.override), NotebookArtwork.forMotif(motif, dark), "dark: " + dark)
    }

    function brightness(hex) {
        const color = Qt.color(hex)
        return 0.2126 * color.r + 0.7152 * color.g + 0.0722 * color.b
    }

    function test_darkSchemeKeepsIdentity() {
        const books = [{id: "22222222222222222222222222222222"}, {id: "work"}]
        for (let cover = 0; cover < NotebookArtwork.palettes.length; ++cover)
            books.push({id: "22222222222222222222222222222222", cover: cover})
        for (const book of books) {
            const light = NotebookArtwork.forNotebook(book, false)
            const dark = NotebookArtwork.forNotebook(book, true)
            const name = JSON.stringify(book)
            compare(dark.motif, light.motif, "Motif changed in the dark scheme for " + name)
            compare(dark.spot, light.spot, "Spot changed in the dark scheme for " + name)
            verify(brightness(dark.paper) < brightness(light.paper),
                   "Dark paper " + dark.paper + " is not dimmer than " + light.paper + " for " + name)
            verify(brightness(dark.ink) <= brightness(light.ink),
                   "Dark ink " + dark.ink + " is lighter than " + light.ink + " for " + name)
        }
    }

    function test_darkPapersFollowDesign() {
        // Covers 0 to 5 are the sample shelf. Their dark papers come from docs/design/Library dark.png.
        const designPapers = ["#b67d6e", "#8ea0bc", "#a9a2b8", "#8ba291", "#b99d69", "#8ea5a3"]
        for (let motif = 0; motif < designPapers.length; ++motif) {
            const paper = Qt.color(NotebookArtwork.forMotif(motif, true).paper)
            const design = Qt.color(designPapers[motif])
            const drift = Math.max(Math.abs(paper.r - design.r), Math.abs(paper.g - design.g),
                                   Math.abs(paper.b - design.b)) * 255
            verify(drift <= 6, "Dark paper " + paper + " drifts " + drift.toFixed(1)
                   + " levels from the design " + designPapers[motif] + " for motif " + motif)
        }
    }

    function test_defaultFollowsColorScheme() {
        const dark = Application.styleHints.colorScheme === Qt.ColorScheme.Dark
        const book = {id: "22222222222222222222222222222222", cover: 4}
        compare(NotebookArtwork.forNotebook(book), NotebookArtwork.forNotebook(book, dark))
        compare(NotebookArtwork.forMotif(4), NotebookArtwork.forMotif(4, dark))
    }
}
