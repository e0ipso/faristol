import QtQuick
import QtQuick.Controls as C
import QtQuick.Layouts
import org.kde.kirigami as K

// The first-run state (JOPL-0104). It takes the place of the shelf while no library is open,
// asks for the Joplin sync folder and offers the Web Clipper service as the other source.
// Main opens the dialogs and the folder, so this page only reports the user's choice.
C.ScrollView {
    id: page
    // Why the last folder could not open, or an empty string.
    required property string problem
    // While a library opens or a connection runs, the actions wait.
    property bool busy: false
    // The font of secondary text. Main gives the small font at the chosen text size (issue #71). The
    // page is part of the window, so it also follows the size that startup reads from the settings.
    property font smallFont: K.Theme.smallFont
    signal chooseFolder()
    signal startLibrary()
    signal connectService()
    signal openScratchpad()

    // Where Joplin Desktop shows the sync folder. The labels match Joplin's own settings:
    // Tools > Options (Joplin > Preferences on macOS), the Synchronisation section, the
    // "Synchronisation target" setting with "File system", and its directory field.
    readonly property string helpText: qsTr("In Joplin Desktop, open Tools → Options (Joplin → Preferences on macOS), then Synchronisation. Set the synchronisation target to File system. Faristol opens the folder in “Directory to synchronise with”.")

    function focusFirstAction() {
        if (!chooseAction.visible || !chooseAction.enabled)
            return false
        chooseAction.forceActiveFocus(Qt.TabFocusReason)
        return true
    }

    K.Theme.colorSet: K.Theme.Window
    K.Theme.inherit: false
    background: Rectangle { color: K.Theme.backgroundColor }
    contentWidth: availableWidth
    // Set here rather than from the content's implicit height, which follows the view height.
    contentHeight: column.implicitHeight + 2 * K.Units.gridUnit
    C.ScrollBar.horizontal.policy: C.ScrollBar.AlwaysOff

    Item {
        width: page.availableWidth
        height: Math.max(page.availableHeight, page.contentHeight)

        ColumnLayout {
            id: column
            anchors.centerIn: parent
            width: Math.min(parent.width - 2 * K.Units.gridUnit, 30 * K.Units.gridUnit)
            spacing: K.Units.largeSpacing

            K.Icon {
                source: "folder-sync"
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: K.Units.iconSizes.huge
                Layout.preferredHeight: K.Units.iconSizes.huge
                Accessible.ignored: true
            }
            ScaledHeading {
                objectName: "firstRunTitle"
                text: qsTr("Open your Joplin notes")
                level: 1
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
                Layout.fillWidth: true
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            C.Label {
                text: qsTr("Choose the folder that Joplin synchronises to. Faristol reads your notebooks and notes from it.")
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
                color: K.Theme.textColor
                Layout.fillWidth: true
            }
            K.InlineMessage {
                id: problemMessage
                objectName: "firstRunProblem"
                type: K.MessageType.Error
                visible: !!page.problem
                text: page.problem
                Layout.fillWidth: true
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
                Announcer { target: problemMessage }
            }
            // The actions sit in one row while they fit and stack when the page is narrow or the
            // font is large.
            GridLayout {
                id: actions
                readonly property real rowWidth: chooseAction.implicitWidth + startAction.implicitWidth + connectAction.implicitWidth + 2 * columnSpacing
                Layout.alignment: Qt.AlignHCenter
                columns: rowWidth <= column.width ? 3 : 1
                columnSpacing: K.Units.largeSpacing
                rowSpacing: K.Units.largeSpacing
                C.Button {
                    id: chooseAction
                    Layout.fillWidth: actions.columns === 1
                    objectName: "chooseSyncFolder"
                    text: qsTr("Choose sync folder…")
                    icon.name: "folder-open"
                    enabled: !page.busy
                    Accessible.description: page.helpText
                    Keys.onReturnPressed: clicked()
                    Keys.onEnterPressed: clicked()
                    onClicked: page.chooseFolder()
                }
                C.Button {
                    id: startAction
                    objectName: "startNewLibrary"
                    Layout.fillWidth: actions.columns === 1
                    text: qsTr("Start a new library…")
                    icon.name: "folder-new"
                    enabled: !page.busy
                    Accessible.description: qsTr("Choose an empty folder. Faristol makes it a Joplin sync folder and opens it.")
                    Keys.onReturnPressed: clicked()
                    Keys.onEnterPressed: clicked()
                    onClicked: page.startLibrary()
                }
                C.Button {
                    id: connectAction
                    objectName: "connectServiceAction"
                    Layout.fillWidth: actions.columns === 1
                    text: qsTr("Connect to Joplin service")
                    icon.name: "network-server"
                    enabled: !page.busy
                    Keys.onReturnPressed: clicked()
                    Keys.onEnterPressed: clicked()
                    onClicked: page.connectService()
                }
            }
            C.Button {
                objectName: "firstRunScratchpad"
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("Open Scratchpad")
                icon.name: "document-new"
                enabled: !page.busy
                Accessible.name: text
                Accessible.description: qsTr("Local drafts")
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()
                onClicked: page.openScratchpad()
            }
            // The help text takes keyboard focus, so it can be reached and read without a mouse.
            C.Label {
                id: help
                objectName: "firstRunHelp"
                text: page.helpText
                textFormat: Text.PlainText
                activeFocusOnTab: true
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
                // Secondary text in the theme's small font, as in Main's footer.
                font: page.smallFont
                color: K.Theme.disabledTextColor
                Layout.fillWidth: true
                Accessible.role: Accessible.StaticText
                Accessible.name: text
                Accessible.focusable: true
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: -K.Units.smallSpacing
                    visible: help.activeFocus
                    color: "transparent"
                    radius: K.Units.cornerRadius
                    border.width: 1
                    border.color: K.Theme.focusColor
                }
            }
        }
    }
}
