.pragma library

// Keep the order and size fixed: an index selects both this palette and its geometry in Jacket.qml.
const palettes = [
    ["#f1a08a", "#5b2435", "#cf4d36"],
    ["#b9d1f6", "#202f62", "#607aba"],
    ["#ded4f1", "#523262", "#9b6fb3"],
    ["#b5d3ba", "#254c41", "#639785"],
    ["#f4cd83", "#653a20", "#cc7744"],
    ["#b9d7d4", "#204a52", "#599398"],
    ["#f4d0b1", "#522e4e", "#ae647e"],
    ["#cddce8", "#274763", "#7594a4"],
    ["#e6d3ad", "#4b4822", "#9e8039"],
    ["#ead1ca", "#592b39", "#ab6754"],
    ["#cddfcf", "#254939", "#6f9c69"],
    ["#f2d9a1", "#633928", "#bd7842"],
    ["#cbd4f0", "#37355d", "#8d7eae"],
    ["#efc5c6", "#602f4c", "#b86481"],
    ["#e8dbc4", "#4b382a", "#9d7654"],
    ["#d0e3e3", "#234657", "#59969a"],
    ["#f5d6a8", "#613319", "#c17735"],
    ["#dad6c5", "#32473d", "#799177"],
    ["#e7d4e4", "#4f355a", "#9f7495"],
    ["#c4dfec", "#214d65", "#598fb5"]
]

// docs/design/Library dark.png dims each paper channel to about 75.5%. The ink keeps its hue and
// darkens only as far as WCAG AA text contrast on the dimmed paper needs. The spot stays unchanged.
const darkPaperScale = 0.755
const darkInkStep = 0.02
const minimumInkContrast = 4.5

function scaled(hex, factor) {
    return "#" + [1, 3, 5].map(i => Math.round(parseInt(hex.slice(i, i + 2), 16) * factor)
                                .toString(16).padStart(2, "0")).join("")
}

function luminance(hex) {
    const [r, g, b] = [1, 3, 5].map(i => {
        const value = parseInt(hex.slice(i, i + 2), 16) / 255
        return value <= 0.03928 ? value / 12.92 : Math.pow((value + 0.055) / 1.055, 2.4)
    })
    return 0.2126 * r + 0.7152 * g + 0.0722 * b
}

function contrast(first, second) {
    const a = luminance(first)
    const b = luminance(second)
    return (Math.max(a, b) + 0.05) / (Math.min(a, b) + 0.05)
}

function dimmed([paper, ink, spot]) {
    const darkPaper = scaled(paper, darkPaperScale)
    let factor = 1
    let darkInk = ink
    while (contrast(darkInk, darkPaper) < minimumInkContrast && factor > darkInkStep) {
        factor -= darkInkStep
        darkInk = scaled(ink, factor)
    }
    return [darkPaper, darkInk, spot]
}

// Same order as palettes, so a notebook keeps its motif and spot in both schemes.
const darkPalettes = palettes.map(dimmed)

// Qt::ColorScheme::Dark. The Qt.ColorScheme enum is not visible in a .pragma library script.
const colorSchemeDark = 2

// The KDE platform theme reports Dark for a dark colour scheme such as Breeze Dark.
function darkScheme() {
    return Qt.styleHints.colorScheme === colorSchemeDark
}

function forMotif(motif, dark = darkScheme()) {
    const [paper, ink, spot] = (dark ? darkPalettes : palettes)[motif]
    return {motif, paper, ink, spot}
}

function forNotebookId(id, dark = darkScheme()) {
    // FNV-1a over the identifier. Neither library metadata nor list order participates.
    let hash = 2166136261
    for (let i = 0; i < id.length; ++i)
        hash = Math.imul(hash ^ id.charCodeAt(i), 16777619)
    return forMotif((hash >>> 0) % palettes.length, dark)
}

// A motif index, or -1 when the value is missing or not a whole number in the catalog. Stored
// settings can come back as strings, so a string of digits counts as its number.
function motifIndex(value) {
    const index = typeof value === "string" && /^[0-9]+$/.test(value) ? Number(value) : value
    return Number.isInteger(index) && index >= 0 && index < palettes.length ? index : -1
}

// The cover precedence (JOPL-0069): a valid user `override`, stored by Faristol and keyed by notebook
// ID, then the fixture `cover` that only the built-in sample notebooks carry, then the ID hash.
// An invalid override or cover falls through to the next source.
function forNotebook(book, dark = darkScheme(), override = undefined) {
    const chosen = motifIndex(override)
    if (chosen >= 0)
        return forMotif(chosen, dark)
    return Number.isInteger(book.cover) && motifIndex(book.cover) >= 0
        ? forMotif(book.cover, dark) : forNotebookId(book.id, dark)
}
