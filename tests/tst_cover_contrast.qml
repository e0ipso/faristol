import QtQuick
import QtTest
import "../src/NotebookArtwork.js" as NotebookArtwork

TestCase {
    name: "CoverContrast"

    // WCAG 2.x AA minimum for normal-size text. The shelf card caption,
    // its count line and its go-next icon all use the palette ink on the palette paper.
    readonly property real minimumRatio: 4.5

    function channel(value) {
        return value <= 0.03928 ? value / 12.92 : Math.pow((value + 0.055) / 1.055, 2.4)
    }

    function luminance(hex) {
        const color = Qt.color(hex)
        return 0.2126 * channel(color.r) + 0.7152 * channel(color.g) + 0.0722 * channel(color.b)
    }

    function contrast(first, second) {
        const a = luminance(first)
        const b = luminance(second)
        return (Math.max(a, b) + 0.05) / (Math.min(a, b) + 0.05)
    }

    function test_referenceRatios() {
        fuzzyCompare(contrast("#000000", "#ffffff"), 21, 0.001)
        fuzzyCompare(contrast("#777777", "#ffffff"), 4.48, 0.01)
        fuzzyCompare(contrast("#ffffff", "#ffffff"), 1, 0.001)
    }

    function test_captionInkOnPaper_data() {
        return [{tag: "light", dark: false}, {tag: "dark", dark: true}]
    }

    function test_captionInkOnPaper(data) {
        const failures = []
        for (let motif = 0; motif < NotebookArtwork.palettes.length; ++motif) {
            const artwork = NotebookArtwork.forMotif(motif, data.dark)
            const ratio = contrast(artwork.ink, artwork.paper)
            if (ratio < minimumRatio)
                failures.push("palette " + motif + " (ink " + artwork.ink + " on paper " + artwork.paper
                              + ") is " + ratio.toFixed(2) + ":1")
        }
        verify(failures.length === 0, "Caption contrast below " + minimumRatio + ":1: " + failures.join("; "))
    }
}
