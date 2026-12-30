pragma ComponentBehavior: Bound

import QtQuick
import org.kde.kirigami as K
import com.canpicasoft.faristol.markdown

// The parts of a table that Qt Quick text cannot draw: a rounded outline, the header row's fill
// and the rule under it, faint stripes on every other body row and rules between rows. Put it in a
// TextEdit that shows note Markdown; it draws behind the text from MarkdownStyle.tableFrames(), so
// the reader, the search preview and the editor show tables the same.
Item {
    id: frames
    required property TextEdit area
    required property MarkdownStyle noteStyle
    // The tables as laid out. Reading the content size and length makes the list follow edits,
    // wrapping and restyling.
    readonly property var tables: frames.area.contentHeight + frames.area.contentWidth + frames.area.length >= 0
        ? frames.noteStyle.tableFrames(frames.area.textDocument) : []

    // Behind the text, so cells keep their colours and stay selectable.
    z: -0.5
    x: frames.area.leftPadding
    y: frames.area.topPadding
    Accessible.ignored: true

    Repeater {
        model: frames.tables
        Item {
            id: table
            required property var modelData
            readonly property real radius: K.Units.cornerRadius
            readonly property real headerRule: Math.max(1, Math.round(K.Units.smallSpacing / 2))
            objectName: "tableFrame"
            x: table.modelData.x
            y: table.modelData.y
            width: table.modelData.width
            height: table.modelData.height

            // The fills first, then the rules over them, so a striped row does not hide the rule above it.
            Repeater {
                model: table.modelData.rows
                Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool header: row.index === 0
                    readonly property bool last: row.index === table.modelData.rows.length - 1
                    objectName: row.header ? "tableHeaderFill" : "tableRow"
                    y: row.modelData.y - table.modelData.y
                    width: table.width
                    height: row.modelData.height
                    // The first body row has no fill, so the stripes start one row under the header.
                    color: row.header ? frames.noteStyle.tableHeaderBackground
                        : row.index % 2 === 0 ? frames.noteStyle.tableStripeBackground : "transparent"
                    topLeftRadius: row.header ? table.radius : 0
                    topRightRadius: row.header ? table.radius : 0
                    bottomLeftRadius: row.last ? table.radius : 0
                    bottomRightRadius: row.last ? table.radius : 0
                }
            }
            // The rule under each row but the last: stronger under the header.
            Repeater {
                model: table.modelData.rows.length - 1
                Rectangle {
                    id: rule
                    required property int index
                    readonly property var row: table.modelData.rows[rule.index]
                    readonly property bool header: rule.index === 0
                    objectName: rule.header ? "tableHeaderRule" : "tableRowRule"
                    height: rule.header ? table.headerRule : 1
                    y: rule.row.y + rule.row.height - table.modelData.y - Math.floor(rule.height / 2)
                    width: table.width
                    color: rule.header ? frames.noteStyle.tableHeaderRuleColor : frames.noteStyle.tableRuleColor
                }
            }
            Rectangle {
                objectName: "tableOutline"
                anchors.fill: parent
                color: "transparent"
                radius: table.radius
                border.width: 1
                border.color: frames.noteStyle.tableRuleColor
            }
        }
    }
}
