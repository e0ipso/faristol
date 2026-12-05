.pragma library

// A link to a note that is dragged into the editor (JOPL-0189). NoteDragSource carries it; the
// editor reads it on a drop.

// Faristol's drag data for a note: JSON with the note's id and title.
const mimeType = "application/x-faristol-note"

// A Joplin note ID: 32 hexadecimal digits.
function isNoteId(id) {
    return typeof id === "string" && /^[0-9a-f]{32}$/i.test(id)
}

// The internal link target of a note, as Joplin writes it.
function href(id) {
    return ":/" + id
}

// The note as a Markdown link, for programs that take only text.
function markdown(id, title) {
    return "[" + String(title).replace(/[\\[\]]/g, "\\$&") + "](" + href(id) + ")"
}

// The drag data for a note, by MIME type.
function mimeData(id, title) {
    return {
        [mimeType]: JSON.stringify({id: id, title: title}),
        "text/plain": markdown(id, title)
    }
}

// The note in drag data of mimeType, {id, title}, or null when the data is not a note.
function parse(data) {
    try {
        const note = JSON.parse(data)
        if (!isNoteId(note?.id))
            return null
        return {id: note.id, title: typeof note.title === "string" ? note.title : ""}
    } catch (error) {
        return null
    }
}
