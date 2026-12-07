import QtQuick
import "NoteLink.js" as NoteLink

// Makes a note draggable into the editor as a link to it (JOPL-0189). A row that lists a note puts
// one under its content, with a negative z: the row gets presses first, and the drag takes over only
// past the platform drag distance, so a short click stays a click of the row. Its DragHandler accepts
// the presses it sees, so over the row it would take them from the row. Under a disabled row, such as
// a sidebar row while a draft is open, the drag still works. The drag carries NoteLink.mimeType and
// the Markdown link as plain text. A notebook tree row takes the drag as a move of the note to that
// notebook (issue #19); the editor and other programs take the proposed copy.
Item {
    id: source
    // The note to link. An empty ID turns the drag off.
    property string noteId
    property string noteTitle
    readonly property bool dragging: handler.active
    readonly property var mimeData: NoteLink.mimeData(source.noteId, source.noteTitle)

    enabled: NoteLink.isNoteId(source.noteId)
    Drag.dragType: Drag.Automatic
    Drag.supportedActions: Qt.CopyAction | Qt.MoveAction
    Drag.proposedAction: Qt.CopyAction
    Drag.mimeData: source.mimeData
    Drag.active: handler.active

    DragHandler {
        id: handler
        // The row stays in place; the platform shows the drag.
        target: null
    }
}
