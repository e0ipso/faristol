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
// Joplin resource IDs of the attachments in tests/data/attachments (JOPL-0126).
var attachments = {
    image: "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1",
    video: "b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2",
    pdf: "c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3",
    document: "d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4"
}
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
    ["week","personal","Weekend reading","- Essays on typography\n- A field guide to local birds"],
    ["whiteboard","digital","Whiteboard photo","![Desk layout sketch](:/"+attachments.image+")\n\nThe sketch from the planning session."],
    ["tour","digital","Desktop tour recording","Watch the recording before changing the panel layout.\n\n![desktop-tour.webm](:/"+attachments.video+")"],
    ["warranty","personal","Warranty papers","Keep these together:\n\n- [warranty.pdf](:/"+attachments.pdf+")\n- [inventory.odt](:/"+attachments.document+")"]
]
function notes() {
    return entries.map((r,i)=>({id:r[0],parent_id:r[1],title:r[2],body:r[3],updated_time:1716897780000-i*86400000,markup_language:1}))
}
