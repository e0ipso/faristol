import QtQuick
import QtQuick.Controls as C
import QtQuick.Layouts
import org.kde.kirigami as K

// A card for an attachment that Faristol does not show itself, such as a PDF or an office document
// (JOPL-0129): its file name, type and size, and Open, which hands the file to the desktop's
// default application. Its measures and colours come from the note style.
Rectangle {
    id: card
    objectName: "noteAttachment"
    required property NoteStyle noteStyle
    // A ready Library.resource() entry of kind "file", or of kind "image" that Faristol cannot decode.
    required property var resource
    property string openIcon: "document-open"
    signal openRequested()

    readonly property string name: resource.title ?? ""
    readonly property string details: qsTr("%1 · %2").arg(resource.type ?? "").arg(resource.sizeText ?? "")

    implicitHeight: row.implicitHeight + 2 * noteStyle.attachmentPadding
    color: noteStyle.attachmentBackground
    border.width: 1
    border.color: noteStyle.attachmentBorder
    radius: noteStyle.attachmentRadius
    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Attachment %1, %2").arg(name).arg(details)

    RowLayout {
        id: row
        x: card.noteStyle.attachmentPadding
        y: card.noteStyle.attachmentPadding
        width: parent.width - 2 * card.noteStyle.attachmentPadding
        spacing: card.noteStyle.attachmentPadding
        K.Icon {
            objectName: "noteAttachmentIcon"
            source: card.resource.icon ?? ""
            fallback: "unknown"
            implicitWidth: card.noteStyle.attachmentIconSize
            implicitHeight: card.noteStyle.attachmentIconSize
            Accessible.ignored: true
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0
            C.Label {
                objectName: "noteAttachmentName"
                Layout.fillWidth: true
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                font.bold: true
                color: K.Theme.textColor
                text: card.name
            }
            C.Label {
                objectName: "noteAttachmentDetails"
                Layout.fillWidth: true
                textFormat: Text.PlainText
                elide: Text.ElideRight
                // The small font at the note style's text size (issue #71).
                font.pointSize: K.Theme.smallFont.pointSize * card.noteStyle.textScale
                color: card.noteStyle.attachmentSecondaryText
                text: card.details
            }
        }
        C.Button {
            objectName: "noteAttachmentOpen"
            focusPolicy: Qt.StrongFocus
            text: qsTr("Open")
            icon.name: card.openIcon
            Accessible.name: qsTr("Open %1").arg(card.name)
            C.ToolTip.text: qsTr("Open in the default application")
            C.ToolTip.visible: hovered
            onClicked: card.openRequested()
        }
    }
}
