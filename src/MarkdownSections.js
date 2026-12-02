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
