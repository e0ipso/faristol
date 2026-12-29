.pragma library

// A link to a note that is dragged into the editor (JOPL-0189). NoteDragSource carries it; the
// editor reads it on a drop. Also the drag data for a notebook in the notebook tree (issue #100).

// Faristol's drag data for a note: JSON with the note's id and title.
const mimeType = "application/x-faristol-note"

// Faristol's drag data for a notebook: JSON with the notebook's id. Note and notebook IDs look the
// same, so the type tells them apart.
const notebookMimeType = "application/x-faristol-notebook"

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

// The drag data for a notebook. It has no plain text, so the editor and other programs refuse it.
function notebookMimeData(id) {
    return {[notebookMimeType]: JSON.stringify({id: id})}
}

// The notebook ID in drag data of notebookMimeType, or "" when the data is not a notebook.
function parseNotebook(data) {
    try {
        const id = JSON.parse(data)?.id
        // Joplin's notebook IDs have the format of its note IDs.
        return isNoteId(id) ? id : ""
    } catch (error) {
        return ""
    }
}
