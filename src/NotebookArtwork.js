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

function forMotif(motif) {
    const [paper, ink, spot] = palettes[motif]
    return {motif, paper, ink, spot}
}

function forNotebookId(id) {
    // FNV-1a over the identifier. Neither library metadata nor list order participates.
    let hash = 2166136261
    for (let i = 0; i < id.length; ++i)
        hash = Math.imul(hash ^ id.charCodeAt(i), 16777619)
    return forMotif((hash >>> 0) % palettes.length)
}

// Only the built-in sample notebooks carry a cover. Connected notebooks keep the ID-based allocator.
function forNotebook(book) {
    return Number.isInteger(book.cover) && book.cover >= 0 && book.cover < palettes.length
        ? forMotif(book.cover) : forNotebookId(book.id)
}
