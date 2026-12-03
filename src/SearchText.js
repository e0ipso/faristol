.pragma library
.import "MarkdownSections.js" as MarkdownSections
// Search text (JOPL-0209): folding, match ranges, excerpts and the entries of the search index.
// The window uses it to mark matches in the search preview. SearchIndex runs the same file on its
// worker threads, so the index and the results read notes exactly as the window shows them.

// Search ignores accents: compare each character without its combining marks.
function foldCharacter(character) {
    return character.normalize("NFD").replace(/[̀-ͯ᪰-᫿᷀-᷿⃐-⃿︠-︯]/g, "")
}

// Only characters outside ASCII can fold, so the rest of a long note is copied as it is: a
// fold per character took seconds and gigabytes for a 5 MB note (JOPL-0208).
function foldSearchText(text) {
    return text.replace(/[^\x00-\x7f]/gu, foldCharacter)
}

// The original offset where each folded code unit starts, followed by the text length.
function foldedStarts(text) {
    const starts = []
    let index = 0
    for (const character of text) {
        const length = character.charCodeAt(0) < 0x80 ? 1 : foldCharacter(character).length
        for (let unit = 0; unit < length; ++unit)
            starts.push(index)
        index += character.length
    }
    starts.push(text.length)
    return starts
}

// Ranges in the original text, so highlights cover the accented characters as written. The
// search stops after `limit` ranges, or after the first range that `last` accepts.
function matchRanges(text, matcher, folded = foldSearchText(text), limit = Infinity, last = null) {
    matcher.lastIndex = 0
    const ranges = []
    let starts = null
    let hit
    // A text that folds to itself has the same offsets, so a long note maps no offsets.
    const same = folded === text
    while (ranges.length < limit && (hit = matcher.exec(folded)) !== null) {
        let range
        if (same) {
            range = {start: hit.index, length: hit[0].length}
        } else {
            starts = starts ?? foldedStarts(text)
            let end = hit.index + hit[0].length
            // A match that ends inside one character's expansion covers the whole character.
            while (end < starts.length - 1 && starts[end] === starts[end - 1])
                ++end
            range = {start: starts[hit.index], length: starts[end] - starts[hit.index]}
        }
        ranges.push(range)
        if (last && last(range))
            break
    }
    return ranges
}

// Start an excerpt at a word boundary shortly before the hit, so two lines show the passage.
function excerptStart(passage, hit) {
    if (hit <= 40)
        return 0
    const space = passage.lastIndexOf(" ", hit - 30)
    return space > hit - 50 ? space + 1 : hit - 30
}

// The folded matcher for a search term, or null for an empty term. A term that is one #tag
// matches the whole tag only, so #work does not match #workshop.
function searchMatcher(term) {
    const foldedTerm = foldSearchText(term)
    if (!foldedTerm)
        return null
    const tag = MarkdownSections.searchedTag(term)
    const tail = tag ? "(?!" + MarkdownSections.tagCharacter + ")" : ""
    return {
        tag: tag ? foldSearchText(tag).toLowerCase() : "",
        matcher: new RegExp(foldedTerm.replace(/[.*+?^${}()|[\]\\]/g, "\\$&") + tail, "giu")
    }
}

// The readable text without its fenced code, or the whole text when it holds no prose.
function proseText(passage, code) {
    if (!code?.length)
        return passage
    const prose = []
    let cursor = 0
    for (const range of code) {
        prose.push(passage.slice(cursor, range.start).trim())
        cursor = range.end
    }
    prose.push(passage.slice(cursor).trim())
    return prose.filter(part => !!part).join(" ") || passage
}

// Start a prose hit's excerpt no earlier than its prose, so code before it stays out of view.
function passageStart(passage, hit, code) {
    let floor = 0
    for (const range of code ?? []) {
        if (range.end <= hit)
            floor = Math.max(floor, range.end + 1)
        else if (range.start <= hit)
            return excerptStart(passage, hit)
    }
    return Math.max(floor, excerptStart(passage, hit))
}

// The first hit in prose, or the first hit in fenced code when no prose hit exists. The search
// reads a growing start of the passage, so an early hit in a long note folds only that start: a
// fold of the whole 5 MB note took about 50 ms for each search page (JOPL-0209). A hit inside a
// start is a hit in the passage at the same offsets; only a hit that crosses its end is missed,
// and such a hit comes after every hit inside it.
function firstSearchHit(passage, matcher, code) {
    const inCode = hit => !!code?.some(range => hit.start >= range.start && hit.start < range.end)
    for (let length = 65536; ; length *= 4) {
        const whole = length >= passage.length
        const start = whole ? passage : passage.slice(0, length)
        const hits = matchRanges(start, matcher, foldSearchText(start), Infinity, hit => !inCode(hit))
        const prose = hits.find(hit => !inCode(hit))
        if (prose || whole)
            return prose ?? hits[0]
    }
}

// A title match shows the opening prose. A body match shows the passage around its hit.
function searchExcerpt(passage, code, matcher, titleMatch, firstHit) {
    const opening = titleMatch || !firstHit
    const shown = opening ? proseText(passage, code) : passage
    const start = opening ? 0 : passageStart(passage, firstHit.start, code)
    const end = Math.min(shown.length, start + 160)
    const excerptBody = shown.slice(start, end)
    const prefix = start ? "…" : ""
    const ranges = matchRanges(excerptBody, matcher)
    for (const range of ranges)
        range.start += prefix.length
    return {text: prefix + excerptBody + (end < shown.length ? "…" : ""), ranges: ranges}
}

// The text that the index compares: folded and in lower case.
function indexedText(text) {
    return foldSearchText(text).toLowerCase()
}

// indexedText of each text in a list, such as every note title, in one call.
function indexedTexts(texts) {
    return texts.map(indexedText)
}

// What the index stores for a note body. Search matches and excerpts use the note's readable
// text, without Markdown syntax. HTML notes (markup language 2) are read as HTML, everything else
// as Markdown. `text` is that readable text and `code` the ranges of fenced code in it, for
// excerpts. `prose`, `codeText` and `tags` are the indexed columns: the prose and the code as
// indexedText, and the tags between spaces, so a phrase " tag " matches a whole tag only.
function indexEntry(body, markup) {
    const code = []
    const prose = []
    const codeParts = []
    let text = ""
    for (const part of MarkdownSections.readableParts(body, markup)) {
        if (text)
            text += " "
        if (part.kind === "code") {
            code.push({start: text.length, end: text.length + part.text.length})
            codeParts.push(part.text)
        } else {
            prose.push(part.text)
        }
        text += part.text
    }
    const tags = MarkdownSections.tags(body, markup).map(indexedText)
    return {
        text: text, code: JSON.stringify(code),
        prose: indexedText(prose.join(" ")), codeText: indexedText(codeParts.join(" ")),
        tags: tags.length ? " " + tags.join(" ") + " " : ""
    }
}

// What the index looks for: `text`, the term as indexedText, or for a #tag search `tag`, the
// whole tag between spaces as indexEntry stores it. Null for an empty term.
function indexQuery(term) {
    const search = searchMatcher(term)
    if (!search)
        return null
    return {text: indexedText(term), tag: search.tag ? " " + search.tag + " " : ""}
}

// The ranges of `term` in a note title, or none for a #tag search, which matches no titles.
function titleRanges(term, title) {
    const search = searchMatcher(term)
    return search && !search.tag ? matchRanges(title, search.matcher) : []
}

// The title ranges, excerpt and excerpt ranges of one note result. `code` is indexEntry's JSON.
function describeResult(term, title, titleMatch, text, code) {
    const search = searchMatcher(term)
    if (!search)
        return {titleRanges: [], excerpt: "", excerptRanges: []}
    const ranges = search.tag || !titleMatch ? [] : matchRanges(title, search.matcher)
    if (typeof text !== "string")
        return {titleRanges: ranges, excerpt: "", excerptRanges: []}
    const codeRanges = code ? JSON.parse(code) : []
    const firstHit = ranges.length ? undefined : firstSearchHit(text, search.matcher, codeRanges)
    const excerpt = searchExcerpt(text, codeRanges, search.matcher, ranges.length, firstHit)
    return {titleRanges: ranges, excerpt: excerpt.text, excerptRanges: excerpt.ranges}
}
