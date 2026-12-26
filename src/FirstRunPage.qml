import QtQuick
import QtQuick.Controls as C
import QtQuick.Layouts
import org.kde.kirigami as K

// The first-run state (JOPL-0104). It takes the place of the shelf while no library is open,
// asks for the Joplin sync folder and offers the Web Clipper service and a Joplin Server account as
// the other sources.
// Main opens the dialogs and the folder, so this page only reports the user's choice.
C.ScrollView {
    id: page
    // Why the last folder could not open, or an empty string.
    required property string problem
    // While a library opens or a connection runs, the actions wait.
    property bool busy: false
    signal chooseFolder()
    signal startLibrary()
    signal connectService()
    // The user asks to sign in to a self-hosted Joplin Server. Main opens the sign-in dialog.
    signal connectServer()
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
            // One primary action, the usual way in: the Joplin sync folder.
            C.Button {
                id: chooseAction
                objectName: "chooseSyncFolder"
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: column.width
                highlighted: true
                text: qsTr("Choose sync folder…")
                icon.name: "folder-open"
                enabled: !page.busy
                Accessible.description: page.helpText
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()
                onClicked: page.chooseFolder()
            }
            C.Label {
                objectName: "firstRunOtherWays"
                Layout.topMargin: K.Units.largeSpacing
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("Other ways to start")
                font.bold: true
                textFormat: Text.PlainText
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            // The other actions, each with one visible line that says what it does. A button and its
            // line sit side by side while they fit, and stack when the page is narrow or the font
            // is large.
            GridLayout {
                id: actions
                readonly property real buttonWidth: Math.max(startAction.implicitWidth, connectAction.implicitWidth,
                                                             serverAction.implicitWidth, scratchAction.implicitWidth)
                readonly property real rowWidth: buttonWidth + columnSpacing + 12 * K.Units.gridUnit
                Layout.fillWidth: true
                columns: rowWidth <= column.width ? 2 : 1
                columnSpacing: K.Units.largeSpacing
                rowSpacing: actions.columns === 1 ? K.Units.smallSpacing : K.Units.largeSpacing
                C.Button {
                    id: startAction
                    objectName: "startNewLibrary"
                    Layout.fillWidth: actions.columns === 1
                    Layout.preferredWidth: actions.columns === 1 ? -1 : actions.buttonWidth
                    text: qsTr("Start a new library…")
                    icon.name: "folder-new"
                    enabled: !page.busy
                    Accessible.description: startHelp.text
                    Keys.onReturnPressed: clicked()
                    Keys.onEnterPressed: clicked()
                    onClicked: page.startLibrary()
                }
                C.Label {
                    id: startHelp
                    objectName: "startNewLibraryHelp"
                    Layout.fillWidth: true
                    Layout.bottomMargin: actions.columns === 1 ? K.Units.largeSpacing : 0
                    text: qsTr("Choose an empty folder. Faristol makes it a Joplin sync folder and opens it.")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    Accessible.ignored: true
                }
                C.Button {
                    id: connectAction
                    objectName: "connectServiceAction"
                    Layout.fillWidth: actions.columns === 1
                    Layout.preferredWidth: actions.columns === 1 ? -1 : actions.buttonWidth
                    text: qsTr("Connect to Joplin service")
                    icon.name: "network-server"
                    enabled: !page.busy
                    Accessible.description: connectHelp.text
                    Keys.onReturnPressed: clicked()
                    Keys.onEnterPressed: clicked()
                    onClicked: page.connectService()
                }
                C.Label {
                    id: connectHelp
                    objectName: "connectServiceHelp"
                    Layout.fillWidth: true
                    Layout.bottomMargin: actions.columns === 1 ? K.Units.largeSpacing : 0
                    text: qsTr("Read the notes of a running Joplin Desktop through its Web Clipper service.")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    Accessible.ignored: true
                }
                C.Button {
                    id: serverAction
                    objectName: "connectServerAction"
                    Layout.fillWidth: actions.columns === 1
                    Layout.preferredWidth: actions.columns === 1 ? -1 : actions.buttonWidth
                    text: qsTr("Sign in to Joplin Server…")
                    icon.name: "network-workgroup"
                    enabled: !page.busy
                    Accessible.name: text
                    Accessible.description: serverHelp.text
                    Keys.onReturnPressed: clicked()
                    Keys.onEnterPressed: clicked()
                    onClicked: page.connectServer()
                }
                C.Label {
                    id: serverHelp
                    objectName: "connectServerHelp"
                    Layout.fillWidth: true
                    Layout.bottomMargin: actions.columns === 1 ? K.Units.largeSpacing : 0
                    text: qsTr("Read the notes of a self-hosted Joplin Server account with its address, email and password.")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    Accessible.ignored: true
                }
                C.Button {
                    id: scratchAction
                    objectName: "firstRunScratchpad"
                    Layout.fillWidth: actions.columns === 1
                    Layout.preferredWidth: actions.columns === 1 ? -1 : actions.buttonWidth
                    text: qsTr("Open Scratchpad")
                    icon.name: "document-new"
                    enabled: !page.busy
                    Accessible.name: text
                    Accessible.description: qsTr("Local drafts")
                    Keys.onReturnPressed: clicked()
                    Keys.onEnterPressed: clicked()
                    onClicked: page.openScratchpad()
                }
                C.Label {
                    objectName: "firstRunScratchpadHelp"
                    Layout.fillWidth: true
                    text: qsTr("Write local drafts without a library.")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    Accessible.ignored: true
                }
            }
            // The help text takes keyboard focus, so it can be reached and read without a mouse.
            C.Label {
                id: help
                objectName: "firstRunHelp"
                Layout.topMargin: K.Units.largeSpacing
                text: page.helpText
                textFormat: Text.PlainText
                activeFocusOnTab: true
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
                // The setup steps are instructions, so they use the body font and text color.
                color: K.Theme.textColor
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
