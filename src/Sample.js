.pragma library
// The six top-level covers use fixed motifs from the Library design. Other notebooks use their IDs.
var books = [
    {id:"work",title:"Work",emoji:"🦐",cover:0},
    {id:"digital",title:"Digital Setup",cover:1},
    {id:"prompts",title:"Prompts",emoji:"✨",cover:2},
    {id:"foss",title:"FOSS Dev",cover:3},
    {id:"recipes",title:"Receptes",cover:4},
    {id:"personal",title:"Personal",cover:5},
    {id:"bravo",title:"Bravo",parent_id:"work"},
    {id:"proc",title:"Procedures",parent_id:"bravo"},
    {id:"tickets",title:"Tickets",parent_id:"bravo"}
]
var entries = [
    ["gate","proc","Gate a video","Drop into a console:\n\n~~~sh\nddev druxh @bravo.ddev core-cli\n~~~\n\nThen load the video and set the MPX fields manually:\n\n~~~php\nuse Drupal\\media\\Entity\\Media;\n$v = Media::load(11123129);\n$v->field_mpx_entitlement_tag->target_id = 20238;\n$v->field_mpx_gated_until_date = 1999999999;\n$v->save();\n~~~\n\nTaxonomy terms:\n\n| Tier | Term ID |\n| --- | --- |\n| OG | 20237 |\n| Bestie | 20238 |\n| Bravoholic | 20239 |"],
    ["sso","proc","Password reset/change with Persona SSO","Open the identity portal and choose **Change password**. Verify that the new sign-in works before closing the session."],
    ["cache","proc","Clear Memcache and other operations","## Maintenance window\n\nConfirm the target environment and record the time before clearing the cache."],
    ["login","proc","Login to GitHub Enterprise","Sign in through the organization’s single sign-on page."],
    ["keys","digital","Keyboard shortcuts","| Action | Shortcut |\n| --- | --- |\n| Open the launcher | Alt + Space |\n| Switch windows | Alt + Tab |"],
    ["display","digital","External display settings","Use the laptop display for writing and the external display for reference."],
    ["crit","prompts","Review a design","Which action does this screen make easiest? What would someone need to remember between steps?"],
    ["patch","foss","Preparing a patch","1. Reproduce the issue.\n2. Make the smallest useful change.\n3. Check the result."],
    ["rice","recipes","Arròs al forn","## Ingredients\n\nRice, chickpeas, tomato, potatoes and a whole head of garlic."],
    ["handoff","bravo","Project handoff","The Procedures notebook contains recurring maintenance tasks. Tickets holds one-off requests."],
    ["week","personal","Weekend reading","- Essays on typography\n- A field guide to local birds"]
]
function notes() {
    return entries.map((r,i)=>({id:r[0],parent_id:r[1],title:r[2],body:r[3],updated_time:1716897780000-i*86400000,markup_language:1}))
}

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
