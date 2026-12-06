import QtQuick
import QtQuick.Controls as C
import QtQuick.Layouts
import org.kde.kirigami as K
import com.canpicasoft.faristol.markdown

// The parts of a code block that cannot be text formats: the fill, the accent rule, the language
// label and Copy (JOPL-0165). The reader puts its code inside the frame. The editor draws a frame
// behind each code block, in the space that the note style's margins leave around the code.
// Its measures and colours come from the note style, so both views show code blocks the same.
Rectangle {
    id: frame
    objectName: "codeBlock"
    required property MarkdownStyle noteStyle
    // The language of the code block, from its fence.
    property string language
    // Show a Copy action. A hidden Copy action keeps its row height, so the code sits at the same
    // place either way.
    property bool copyable: false
    property string copyIcon: "edit-copy"
    // The code, for the reader. It goes below the label row.
    default property alias content: body.data
    signal copyRequested()

    // The Copy action. NoteStyle measures it for the height of the label row.
    component CopyButton: C.ToolButton {
        display: C.AbstractButton.IconOnly
        focusPolicy: Qt.StrongFocus
        icon.width: K.Units.iconSizes.sizeForLabels
        icon.height: K.Units.iconSizes.sizeForLabels
        text: qsTr("Copy code")
        C.ToolTip.text: text
        C.ToolTip.visible: hovered
    }

    implicitHeight: noteStyle.codeTop + body.implicitHeight + noteStyle.codeInsetY
    color: noteStyle.codeBackground
    // Set fenced code apart from prose with an accent rule, as in the reader design.
    Rectangle {
        objectName: "codeAccent"
        width: frame.noteStyle.codeAccentWidth
        height: parent.height
        color: frame.noteStyle.codeAccentColor
    }
    RowLayout {
        x: frame.noteStyle.codeInsetLeft
        y: frame.noteStyle.codeInsetY
        width: parent.width - x - frame.noteStyle.codeInsetRight
        height: frame.noteStyle.codeHeaderHeight
        C.Label {
            objectName: "codeLanguage"
            Layout.fillWidth: true
            elide: Text.ElideRight
            textFormat: Text.PlainText
            text: frame.language === "sh" ? qsTr("Shell") : (frame.language || qsTr("Code")).toUpperCase()
            font.pointSize: frame.noteStyle.codeLabelFont.pointSize
            font.bold: frame.noteStyle.codeLabelFont.bold
            color: frame.noteStyle.codeLabelColor
        }
        CopyButton {
            visible: frame.copyable
            icon.name: frame.copyIcon
            onClicked: frame.copyRequested()
        }
    }
    ColumnLayout {
        id: body
        x: frame.noteStyle.codeInsetLeft
        y: frame.noteStyle.codeTop
        width: parent.width - x - frame.noteStyle.codeInsetRight
        spacing: 0
    }
}
