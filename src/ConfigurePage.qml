import QtQuick
import QtQuick.Controls as C
import QtQuick.Layouts
import org.kde.kirigami as K

// The Configure Folio page (JOPL-0065). It shows Folio's own preferences and reports changes
// through signals, so Main stores them. The token, the host and KDE theming are never shown.
// Notebook card size (JOPL-0134) and sort order (JOPL-0135) join this form.
K.Page {
    id: page
    // The stored Web Clipper port.
    required property int port
    // The open sync folder, or an empty string.
    required property string syncFolder
    // Whether the port can change now. An open draft keeps its original port.
    property bool portEditable: true
    // Whether another sync folder can be chosen now.
    property bool syncFolderEditable: true
    signal portEdited(int port)
    // The user asks to choose another sync folder (JOPL-0104). Main opens the folder dialog.
    signal chooseSyncFolder()

    title: qsTr("Configure Folio")
    padding: K.Units.largeSpacing
    K.Theme.colorSet: K.Theme.Window
    K.Theme.inherit: false
    background: Rectangle { color: K.Theme.backgroundColor }

    function focusFirstField() {
        portBox.forceActiveFocus(Qt.TabFocusReason)
    }

    K.FormLayout {
        anchors.fill: parent

        K.Separator {
            K.FormData.isSection: true
            K.FormData.label: qsTr("Library")
        }
        RowLayout {
            K.FormData.label: qsTr("Sync folder:")
            spacing: K.Units.smallSpacing
            C.Label {
                objectName: "syncFolderPreference"
                Layout.fillWidth: true
                Layout.maximumWidth: 14 * K.Units.gridUnit
                text: page.syncFolder || qsTr("None")
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                color: page.syncFolder ? K.Theme.textColor : K.Theme.disabledTextColor
                Accessible.name: qsTr("Sync folder: %1").arg(text)
            }
            C.Button {
                objectName: "chooseSyncFolderPreference"
                text: qsTr("Choose…")
                icon.name: "folder-open"
                enabled: page.syncFolderEditable
                Accessible.name: qsTr("Choose sync folder")
                onClicked: page.chooseSyncFolder()
            }
        }
        C.SpinBox {
            id: portBox
            objectName: "portPreference"
            K.FormData.label: qsTr("Web Clipper port:")
            from: 1
            to: 65535
            editable: true
            enabled: page.portEditable
            value: page.port
            // A port shows as typed, without digit grouping.
            textFromValue: (value, locale) => String(value)
            valueFromText: (text, locale) => Number(text)
            Accessible.name: qsTr("Web Clipper port")
            onValueModified: page.portEdited(value)
        }
    }
}
