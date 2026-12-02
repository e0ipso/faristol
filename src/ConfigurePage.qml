import QtQuick
import QtQuick.Controls as C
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
    signal portEdited(int port)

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
        C.Label {
            objectName: "syncFolderPreference"
            K.FormData.label: qsTr("Sync folder:")
            text: page.syncFolder || qsTr("None")
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
            color: page.syncFolder ? K.Theme.textColor : K.Theme.disabledTextColor
            Accessible.name: qsTr("Sync folder: %1").arg(text)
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
