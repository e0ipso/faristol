import QtQuick
import QtQuick.Controls as C
import com.canpicasoft.folio.markdown

// Edits a Markdown note body as formatted text: headings, emphasis, lists, links, code and tables
// show as the reader shows them. Images, video and HTML show as their source (JOPL-0132). Source
// blocks the writer does not change save byte for byte, so an untouched note keeps its body.
FocusScope {
    id: editor
    // The note body as Markdown. Setting it loads the editor; editing updates it.
    property string text
    onTextChanged: markdownDocument.markdown = text
    property alias placeholderText: area.placeholderText
    property alias leftPadding: area.leftPadding
    property alias rightPadding: area.rightPadding
    property alias topPadding: area.topPadding
    property alias bottomPadding: area.bottomPadding
    property alias font: area.font
    property alias color: area.color
    // The editing surface, for controls that act on its selection, such as the formatting bar.
    readonly property alias textArea: area

    // The formatting at a text position; see MarkdownDocument.formatAt().
    function formatAt(position: int): var {
        return markdownDocument.formatAt(position)
    }

    // The text area carries the name for assistive technology.
    Accessible.ignored: true
    // The scroll view is not a focus scope, so focus goes to the text area explicitly.
    onActiveFocusChanged: {
        if (activeFocus)
            area.forceActiveFocus()
    }

    C.ScrollView {
        anchors.fill: parent
        C.TextArea {
            id: area
            objectName: "markdownEditorArea"
            focus: true
            enabled: editor.enabled
            selectByMouse: true
            wrapMode: TextEdit.Wrap
            // Formatting comes from the document; pasted text arrives as plain text.
            textFormat: TextEdit.PlainText
            Accessible.name: editor.Accessible.name
        }
    }
    MarkdownDocument {
        id: markdownDocument
        textDocument: area.textDocument
        onMarkdownChanged: editor.text = markdownDocument.markdown
    }
}
