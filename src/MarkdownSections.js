.pragma library
// Keep ordinary Markdown together, including tables and lists. Give standalone fenced examples a copy action.
function sections(body,markup) {
    if (!body)
        return []
    if (markup === 2)
        return [{kind: "html", text: body}]
    const lines = body.split(/\r\n?|\n/), out = []
    let start = 0
    function addText(end) {
        const part = lines.slice(start, end).join("\n")
        if (part.trim())
            out.push({kind: "markdown", text: part})
    }
    for (let i = 0; i < lines.length; i++) {
        const match = /^( {0,3})(`{3,}|~{3,})(.*)$/.exec(lines[i])
        if (!match)
            continue
        const [, indent, fence, info] = match
        if (fence[0] === "`" && info.includes("`"))
            continue
        const closing = new RegExp("^ {0,3}" + fence[0] + "{" + fence.length + ",}[ \t]*$")
        let end = i + 1
        while (end < lines.length && !closing.test(lines[end]))
            end++

        addText(i)
        const code = lines.slice(i + 1, end).map(line => {
            const spaces = Math.min(indent.length, /^ {0,3}/.exec(line)[0].length)
            // A leading tab can cross the fence's indentation boundary.
            if (spaces < indent.length && line[spaces] === "\t")
                return " ".repeat(4 - indent.length) + line.slice(spaces + 1)
            return line.slice(spaces)
        })
        out.push({kind: "code", lang: info.trim().split(/[ \t]+/, 1)[0], text: code.join("\n")})
        i = end
        start = end + 1
    }
    addText(lines.length)
    return out
}

// A Joplin resource image: ![alt](:/<32 hex digits>), with an optional link title. The slash is
// in a class because QV4 writes an escaped \/ as \\/ in RegExp.source, which resourceImageLine reuses.
const resourceImage = /!\[([^\]]*)\]\([ \t]*:[/]([0-9a-fA-F]{32})(?:[ \t]+(?:"[^"]*"|'[^']*'))?[ \t]*\)/g
const resourceImageLine = new RegExp("^ {0,3}(?:" + resourceImage.source + "[ \t]*)+$")

// A prose line that holds only one resource link, perhaps as a list item: [name](:/<id>).
// The same link names a note, so only the caller can tell an attachment; see displaySections().
const resourceLinkLine = /^ {0,3}(?:(?:[-*+]|\d{1,9}[.)])[ \t]+)?\[([^\]]*)\]\([ \t]*:[/]([0-9a-fA-F]{32})(?:[ \t]+(?:"[^"]*"|'[^']*'))?[ \t]*\)[ \t]*$/
// A <video> element of an HTML note, with its end tag.
const htmlVideo = /<video\b(?:[^>"']|"[^"]*"|'[^']*')*>[\s\S]*?<\/video\s*>/gi

// An HTML note split at each <video> element whose source is a resource (JOPL-0129): {kind:
// "video", id, alt, text} sections between the HTML. The text importer cannot play a video.
function htmlSections(text) {
    const out = []
    let cursor = 0, match
    const addHtml = end => {
        const part = text.slice(cursor, end)
        if (part.trim())
            out.push({kind: "html", text: part})
    }
    htmlVideo.lastIndex = 0
    while ((match = htmlVideo.exec(text)) !== null) {
        const source = /\ssrc\s*=\s*(["']?):[/]([0-9a-fA-F]{32})\1(?=[\s/>])/i.exec(match[0])
        if (!source)
            continue
        const title = /^<video\b(?:[^>"']|"[^"]*"|'[^']*')*?\stitle\s*=\s*(?:"([^"]*)"|'([^']*)')/i.exec(match[0])
        addHtml(match.index)
        out.push({kind: "video", id: source[2].toLowerCase(), alt: title ? title[1] ?? title[2] : "", text: match[0]})
        cursor = htmlVideo.lastIndex
    }
    addHtml(text.length)
    return out
}

// The IDs of the links that are alone on a prose line, in order, without repeats. Each can be an
// attachment or a note; displaySections() asks which.
function attachmentLinkIds(body, markup) {
    const ids = []
    for (const section of sections(body, markup)) {
        if (section.kind !== "markdown")
            continue
        for (const entry of tagLines(section.text)) {
            const link = entry.prose ? resourceLinkLine.exec(entry.line) : null
            if (link && !ids.includes(link[2].toLowerCase()))
                ids.push(link[2].toLowerCase())
        }
    }
    return ids
}

// The sections that NoteSections draws: sections() with each prose line that holds only resource
// images replaced by one {kind: "image", id, alt, text} section per image. The importer would read
// a :/ link as a qrc path, so the reader loads resources from the library instead. JOPL-0129: a
// prose line that holds only one link becomes an {kind: "attachment", id, alt, text} section when
// `attachment(id)` is true, and an HTML note splits at its resource videos; see htmlSections().
function displaySections(body, markup, attachment) {
    const out = []
    for (const section of sections(body, markup)) {
        if (section.kind === "html") {
            out.push(...htmlSections(section.text))
            continue
        }
        if (section.kind !== "markdown") {
            out.push(section)
            continue
        }
        let prose = []
        const addProse = () => {
            const text = prose.join("\n")
            if (text.trim())
                out.push({kind: "markdown", text: text})
            prose = []
        }
        for (const entry of tagLines(section.text)) {
            const link = entry.prose && attachment ? resourceLinkLine.exec(entry.line) : null
            if (link && attachment(link[2].toLowerCase())) {
                addProse()
                out.push({kind: "attachment", id: link[2].toLowerCase(), alt: link[1], text: entry.line})
                continue
            }
            if (!entry.prose || !resourceImageLine.test(entry.line)) {
                prose.push(entry.line)
                continue
            }
            addProse()
            let match
            resourceImage.lastIndex = 0
            while ((match = resourceImage.exec(entry.line)) !== null)
                out.push({kind: "image", id: match[2].toLowerCase(), alt: match[1], text: match[0]})
        }
        addProse()
    }
    return out
}

// A tag is # and a word: a letter or symbol first, then letters, digits, - or _. The engine has no \p{L}.
var tagCharacter = "(?:[-_0-9]|[^\\s!-@\\[-`{-~\\u2000-\\u206f\\u3000-\\u303f])"
const tagToken = new RegExp("(^|[\\s(])#([^\\s!-@\\[-`{-~\\u2000-\\u206f\\u3000-\\u303f]" + tagCharacter + "*)", "g")
// Inline syntax whose text is never a tag: code spans, links and images, autolinks, HTML, bare URLs and escapes.
const tagFree = /(`+)[^`]*?\1|!?\[[^\]]*\](?:\([^)]*\)|\[[^\]]*\])?|<[^>\s]*>|(?:https?|ftp|mailto):\S+|www\.\S+|\\[\s\S]/g

// Split one prose line into plain pieces and tags, in order: {text} or {text, tag}.
function tagPieces(line) {
    const pieces = []
    // A slice can start after a code span or a link, so its ^ is a tag boundary only at the line start or after whitespace or (.
    function addPlain(text, offset) {
        const boundary = offset === 0 || /[\s(]/.test(line[offset - 1])
        let cursor = 0, match
        tagToken.lastIndex = 0
        while ((match = tagToken.exec(text)) !== null) {
            if (match.index === 0 && !match[1] && !boundary)
                continue
            const start = match.index + match[1].length
            pieces.push({text: text.slice(cursor, start)}, {text: "#" + match[2], tag: match[2]})
            cursor = tagToken.lastIndex
        }
        pieces.push({text: text.slice(cursor)})
    }
    let cursor = 0, match
    tagFree.lastIndex = 0
    while ((match = tagFree.exec(line)) !== null) {
        addPlain(line.slice(cursor, match.index), cursor)
        pieces.push({text: match[0]})
        cursor = tagFree.lastIndex
    }
    addPlain(line.slice(cursor), cursor)
    return pieces.filter(piece => piece.text)
}

// The prose lines of a Markdown section that can hold tags, with indented code and HTML lines marked.
function tagLines(text) {
    let previousBlank = true, inCode = false
    return text.split("\n").map(line => {
        const blank = !line.trim()
        inCode = !blank && /^(?: {4}|\t)/.test(line) && (previousBlank || inCode)
        const prose = !blank && !inCode && !/^ {0,3}</.test(line)
        previousBlank = blank
        return {line: line, prose: prose}
    })
}

// Markdown with each tag turned into a faristol-tag: link, so the reader can start a tag search.
function linkTags(text) {
    return tagLines(text).map(entry => !entry.prose ? entry.line : tagPieces(entry.line).map(piece =>
        piece.tag ? "[" + piece.text + "](faristol-tag:" + encodeURIComponent(piece.tag) + ")" : piece.text).join("")).join("\n")
}

// The tag name of a faristol-tag: link, or "" for any other link.
function linkedTag(href) {
    const match = /^faristol-tag:(.+)$/.exec(String(href))
    return match ? decodeURIComponent(match[1]) : ""
}

// The tag a search term names, without its #, or "" when the term is not one whole tag.
function searchedTag(term) {
    const pieces = tagPieces(term)
    return pieces.length === 1 && pieces[0].tag && pieces[0].text === term ? pieces[0].tag : ""
}

// The tags in the prose of a note, without their #. Code, headings markers, links and HTML notes hold none.
function tags(body, markup) {
    const found = []
    for (const section of sections(body, markup)) {
        if (section.kind !== "markdown")
            continue
        for (const entry of tagLines(section.text)) {
            if (entry.prose)
                found.push(...tagPieces(entry.line).filter(piece => piece.tag).map(piece => piece.tag))
        }
    }
    return found
}

// Named character references that readable text decodes (JOPL-0175). Other names stay as written,
// as CommonMark keeps a name that HTML does not define.
const namedReferences = {
    amp: "&", lt: "<", gt: ">", quot: "\"", apos: "'", nbsp: " ", shy: "­",
    copy: "©", reg: "®", trade: "™", deg: "°", plusmn: "±", times: "×", divide: "÷", micro: "µ",
    middot: "·", bull: "•", hellip: "…", ndash: "–", mdash: "—", minus: "−",
    lsquo: "‘", rsquo: "’", sbquo: "‚", ldquo: "“", rdquo: "”", bdquo: "„", laquo: "«", raquo: "»",
    sect: "§", para: "¶", dagger: "†", Dagger: "‡", permil: "‰", prime: "′", Prime: "″",
    cent: "¢", pound: "£", yen: "¥", euro: "€", curren: "¤", iexcl: "¡", iquest: "¿",
    frac14: "¼", frac12: "½", frac34: "¾", sup1: "¹", sup2: "²", sup3: "³", ordf: "ª", ordm: "º",
    larr: "←", uarr: "↑", rarr: "→", darr: "↓", harr: "↔", rArr: "⇒", lArr: "⇐", hArr: "⇔",
    le: "≤", ge: "≥", ne: "≠", asymp: "≈", infin: "∞", check: "✓", hearts: "♥",
    Agrave: "À", Aacute: "Á", Acirc: "Â", Atilde: "Ã", Auml: "Ä", Aring: "Å", AElig: "Æ", Ccedil: "Ç",
    Egrave: "È", Eacute: "É", Ecirc: "Ê", Euml: "Ë", Igrave: "Ì", Iacute: "Í", Icirc: "Î", Iuml: "Ï",
    Ntilde: "Ñ", Ograve: "Ò", Oacute: "Ó", Ocirc: "Ô", Otilde: "Õ", Ouml: "Ö", Oslash: "Ø",
    Ugrave: "Ù", Uacute: "Ú", Ucirc: "Û", Uuml: "Ü", Yacute: "Ý", szlig: "ß",
    agrave: "à", aacute: "á", acirc: "â", atilde: "ã", auml: "ä", aring: "å", aelig: "æ", ccedil: "ç",
    egrave: "è", eacute: "é", ecirc: "ê", euml: "ë", igrave: "ì", iacute: "í", icirc: "î", iuml: "ï",
    ntilde: "ñ", ograve: "ò", oacute: "ó", ocirc: "ô", otilde: "õ", ouml: "ö", oslash: "ø",
    ugrave: "ù", uacute: "ú", ucirc: "û", uuml: "ü", yacute: "ý", yuml: "ÿ", OElig: "Œ", oelig: "œ"
}

// Decode decimal, hexadecimal and named character references, as CommonMark reads them.
// A code point that is 0, a surrogate or past U+10FFFF becomes U+FFFD.
function decodeReferences(text) {
    return text.replace(/&(?:#([0-9]{1,7})|#[xX]([0-9a-fA-F]{1,6})|([A-Za-z][A-Za-z0-9]{1,31}));/g, (reference, decimal, hex, name) => {
        if (name)
            return Object.prototype.hasOwnProperty.call(namedReferences, name) ? namedReferences[name] : reference
        const code = decimal ? parseInt(decimal, 10) : parseInt(hex, 16)
        return String.fromCodePoint(code === 0 || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff) ? 0xfffd : code)
    })
}

// Remove inline Markdown syntax from text outside code spans. Keep link text and drop destinations.
// Drop images with their alt text, so neither shows in excerpts nor matches a search.
// Decode character references after the syntax rules, so a decoded character is never syntax.
function plainInline(text) {
    // Hold escaped punctuation in the Private Use Area so syntax rules and decoding skip it.
    return decodeReferences(text
        .replace(/\\([!-\/:-@\[-`{-~])/g, (_, mark) => String.fromCharCode(0xE000 + mark.charCodeAt(0)))
        .replace(/!\[[^\]]*\](?:\([^)]*\)|\[[^\]]*\])/g, "")
        .replace(/\[([^\]]*)\]\([^)]*\)/g, "$1")
        .replace(/\[([^\]]*)\]\[[^\]]*\]/g, "$1")
        .replace(/<((?:https?|mailto):[^>\s]+)>/g, "$1")
        .replace(/<\/?[A-Za-z][^>]*>/g, "")
        .replace(/(\*\*|__|~~)(\S(?:.*?\S)?)\1/g, "$2")
        .replace(/(^|[^\w*])\*(\S(?:.*?\S)?)\*(?![\w*])/g, "$1$2")
        .replace(/(^|[^\w])_(\S(?:.*?\S)?)_(?!\w)/g, "$1$2"))
        .replace(/[\uE021-\uE07E]/g, mark => String.fromCharCode(mark.charCodeAt(0) - 0xE000))
}

function plainLine(line) {
    if (/^ {0,3}([-*_])( *\1){2,} *$/.test(line) || /^ {0,3}\[[^\]]+\]: *\S/.test(line))
        return ""
    if (/^ *\|? *:?-+:? *(\| *:?-+:? *)*\|? *$/.test(line) && line.includes("-") && line.includes("|"))
        return ""
    line = line
        .replace(/^ {0,3}#{1,6}(?:[ \t]+|$)/, "")
        .replace(/[ \t]+#+[ \t]*$/, "")
        .replace(/^ {0,3}(?:> ?)+/, "")
        .replace(/^[ \t]*(?:[-*+]|\d{1,9}[.)])[ \t]+(?:\[[ xX]\][ \t]+)?/, "")
    // Read lines that start with a pipe as table rows and separate their cells.
    if (/^ {0,3}\|/.test(line))
        line = line.replace(/^ *\| */, "").replace(/ *\| *$/, "").replace(/ *\| */g, " · ")
    // Inline code keeps its content but not its backticks.
    return line.split(/(`+)([^`]*?)\1/).map((part, index) => {
        if (index % 3 === 2)
            return part
        return index % 3 === 0 ? plainInline(part) : ""
    }).join("")
}

// Readable note text for search excerpts, in parts of kind "prose" or "code" with collapsed
// whitespace. Fenced examples keep their code but not their fences. HTML notes are one prose part.
function readableParts(body, markup) {
    let parts
    if (markup === 2) {
        parts = [{kind: "prose", text: (body || "").replace(/<(script|style)\b[\s\S]*?<\/\1>/gi, " ").replace(/<[^>]*>/g, " ")
            .replace(/&nbsp;/g, " ").replace(/&lt;/g, "<").replace(/&gt;/g, ">")
            .replace(/&quot;/g, "\"").replace(/&#39;/g, "'").replace(/&amp;/g, "&")}]
    } else {
        parts = sections(body, markup).map(section => section.kind === "code" ? {kind: "code", text: section.text}
            : {kind: "prose", text: section.text.split("\n").map(plainLine).join("\n")})
    }
    return parts.map(part => ({kind: part.kind, text: part.text.replace(/\s+/gu, " ").trim()})).filter(part => part.text)
}

// The readable parts joined by single spaces.
function readableText(body, markup) {
    return readableParts(body, markup).map(part => part.text).join(" ")
}

// The text of the first heading outside code in a Markdown body, or "". With `textLines`, only a
// heading in the first `textLines` lines with text counts.
function headingTitle(body, textLines = Infinity) {
    let seen = 0
    for (const section of sections(body, 1)) {
        if (section.kind !== "markdown")
            continue
        const lines = section.text.split("\n")
        for (let i = 0; i < lines.length; i++) {
            if (!lines[i].trim())
                continue
            if (++seen > textLines)
                return ""
            const atx = /^ {0,3}#{1,6}[ \t]+(.*)$/.exec(lines[i])
            const setext = i + 1 < lines.length && /^ {0,3}(?:=+|-+)[ \t]*$/.test(lines[i + 1])
                && !/^ {0,3}(?:[-*+>]|\d{1,9}[.)]|#)/.test(lines[i])
            const title = atx || setext ? plainLine(atx ? lines[i] : lines[i].trim()).trim() : ""
            if (title)
                return title
        }
    }
    return ""
}

// The title of an imported Markdown file (JOPL-0138): the text of its first heading outside code,
// or else the file name without its extension.
function importTitle(body, fileName) {
    const title = headingTitle(body)
    if (title)
        return title
    const name = String(fileName ?? "")
    const dot = name.lastIndexOf(".")
    return (dot > 0 ? name.slice(0, dot) : name).trim()
}

// The most characters in a title that draftTitle() makes.
var draftTitleLength = 80

// Text on one line with runs of white space as single spaces.
function oneLine(text) {
    return String(text ?? "").replace(/\s+/g, " ").trim()
}

// The plain text of the first line with text outside code in a Markdown body, or "".
function firstTextLine(body) {
    for (const section of sections(body, 1)) {
        if (section.kind !== "markdown")
            continue
        for (const line of section.text.split("\n")) {
            const text = oneLine(plainLine(line))
            if (text)
                return text
        }
    }
    return ""
}

// `text` cut to draftTitleLength characters. A cut ends at a word when one ends in the second half,
// and an ellipsis marks it.
function shortTitle(text) {
    const characters = Array.from(text)
    if (characters.length <= draftTitleLength)
        return text
    const cut = characters.slice(0, draftTitleLength).join("")
    const space = cut.lastIndexOf(" ")
    return (space >= cut.length / 2 ? cut.slice(0, space) : cut).replace(/\s+$/, "") + "…"
}

// The title for a draft saved without one: a heading in the first five lines with text, or else
// the first line with text, as plain text. A link keeps its text, so a body that starts with an
// attachment takes the attachment's name. "" when the body has no such text, such as only images.
function draftTitle(body) {
    return shortTitle(oneLine(headingTitle(body, 5)) || firstTextLine(body))
}

// A Markdown body without its first line with text when that line repeats `title`, because the
// reader shows the title above the body. The line must be a heading or a paragraph of one line;
// a list item, a quote, a table row or code stays. Other bodies come back unchanged.
function withoutTitleLine(body, title, markup) {
    const wanted = oneLine(title)
    if (markup === 2 || !wanted || typeof body !== "string")
        return body
    const first = /^(?:[ \t]*(?:\r\n?|\n))*([^\r\n]*)(?:\r\n?|\n|$)/.exec(body)
    const line = first[1]
    if (/^(?: {4}|\t)/.test(line) || /^ {0,3}(?:[-*+>|]|\d{1,9}[.)]|`{3}|~{3})/.test(line)
        || oneLine(plainLine(line)) !== wanted)
        return body
    let rest = body.slice(first[0].length)
    if (!/^ {0,3}#{1,6}(?:[ \t]|$)/.test(line)) {
        const next = /^([^\r\n]*)(?:\r\n?|\n|$)/.exec(rest)
        if (/^ {0,3}(?:=+|-+)[ \t]*$/.test(next[1]))
            rest = rest.slice(next[0].length)
        else if (next[1].trim())
            return body
    }
    return rest
}

// The distinct Joplin resource IDs that a Markdown body links or embeds as :/<32 hex digits>, in
// order. An imported file brings none of these resources with it.
function resourceLinks(body) {
    const found = []
    const pattern = /(?:\]\(\s*<?|\]:[ \t]*<?|\bsrc\s*=\s*["']?):[/]([0-9a-fA-F]{32})(?![0-9a-fA-F])/g
    let match
    while ((match = pattern.exec(String(body ?? ""))) !== null) {
        const id = match[1].toLowerCase()
        if (!found.includes(id))
            found.push(id)
    }
    return found
}

// Whether a Library.resource() entry is a loaded image. Entries without a kind are images.
function readyImage(resource) {
    return resource?.state === "ready" && (resource.kind ?? "image") === "image"
}

// The text that stands in for a resource image that is not ready: a resource entry from
// Library.resource(), the image's alt text and its ID. NoteImage shows the same words.
function resourceImageLabel(resource, alt, id) {
    const name = resource?.title || alt || id
    // A video or another file that is ready shows its name; NoteSection draws it apart from prose.
    if (resource?.state === "ready")
        return name
    return resource?.state === "failed" ? qsTr("Image not available: %1").arg(name) : qsTr("Loading image “%1”…").arg(name)
}

function escapeMarkdown(text) {
    return String(text).replace(/[\\`*_{}\[\]()<>#+!|~&-]/g, "\\$&")
}

function escapeHtml(text) {
    return String(text).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;")
}

// The Joplin resource IDs of the images that resolveResourceImages() would replace, in order.
function resourceImageIds(text, kind) {
    const ids = []
    resolveResourceImages(text, kind, id => {
        if (!ids.includes(id))
            ids.push(id)
        return {state: "loading"}
    })
    return ids
}

// Gives the text importer a source for each resource image that a prose section draws inline
// (JOPL-0160) and for each <img src=":/id"> of an HTML note (JOPL-0161). The importer would read
// :/<id> as a qrc path. `kind` is "markdown" or "html"; `resource` maps an ID to its
// Library.resource() entry. A ready image gets the entry's data URL; any other shows its name in
// italics. Code spans, indented code and HTML lines in Markdown stay as they are.
function resolveResourceImages(text, kind, resource) {
    if (kind === "html") {
        return String(text).replace(/<img\b(?:[^>"']|"[^"]*"|'[^']*')*>/gi, tag => {
            const match = /\ssrc\s*=\s*(["']?):[/]([0-9a-fA-F]{32})\1(?=[\s/>])/i.exec(tag)
            if (!match)
                return tag
            const id = match[2].toLowerCase()
            const entry = resource(id)
            if (readyImage(entry))
                return tag.replace(match[0], " src=\"" + entry.source + "\"")
            const alt = /\salt\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s>]+))/i.exec(tag)
            return "<em>" + escapeHtml(resourceImageLabel(entry, alt ? alt[1] ?? alt[2] ?? alt[3] : "", id)) + "</em>"
        })
    }
    if (kind !== "markdown")
        return text
    return tagLines(String(text)).map(entry => !entry.prose ? entry.line : entry.line.split(/(`+[^`]*?`+)/).map((part, index) => {
        if (index % 2)
            return part
        return part.replace(resourceImage, (image, alt, hex) => {
            const id = hex.toLowerCase()
            const found = resource(id)
            if (readyImage(found))
                return "![" + alt + "](" + found.source + ")"
            return "*" + escapeMarkdown(resourceImageLabel(found, alt, id)) + "*"
        })
    }).join("")).join("\n")
}
