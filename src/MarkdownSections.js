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

// Remove inline Markdown syntax from text outside code spans. Keep link text and drop destinations.
function plainInline(text) {
    // Hold escaped punctuation in the Private Use Area so syntax rules skip it.
    return text
        .replace(/\\([!-\/:-@\[-`{-~])/g, (_, mark) => String.fromCharCode(0xE000 + mark.charCodeAt(0)))
        .replace(/!?\[([^\]]*)\]\([^)]*\)/g, "$1")
        .replace(/!?\[([^\]]*)\]\[[^\]]*\]/g, "$1")
        .replace(/<((?:https?|mailto):[^>\s]+)>/g, "$1")
        .replace(/<\/?[A-Za-z][^>]*>/g, "")
        .replace(/(\*\*|__|~~)(\S(?:.*?\S)?)\1/g, "$2")
        .replace(/(^|[^\w*])\*(\S(?:.*?\S)?)\*(?![\w*])/g, "$1$2")
        .replace(/(^|[^\w])_(\S(?:.*?\S)?)_(?!\w)/g, "$1$2")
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

// Readable note text for search excerpts. Fenced examples keep their code but not their fences.
function readableText(body, markup) {
    if (markup === 2) {
        return (body || "").replace(/<(script|style)\b[\s\S]*?<\/\1>/gi, " ").replace(/<[^>]*>/g, " ")
            .replace(/&nbsp;/g, " ").replace(/&lt;/g, "<").replace(/&gt;/g, ">")
            .replace(/&quot;/g, "\"").replace(/&#39;/g, "'").replace(/&amp;/g, "&")
            .replace(/\s+/gu, " ").trim()
    }
    return sections(body, markup).map(section => section.kind === "code" ? section.text
        : section.text.split("\n").map(plainLine).join("\n"))
        .join("\n").replace(/\s+/gu, " ").trim()
}
