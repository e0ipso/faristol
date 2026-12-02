import QtQuick
import QtQuick.Controls as C
import QtQuick.Layouts
import org.kde.kirigami as K

// The Configure Folio page (JOPL-0065). It shows Folio's own preferences and reports changes
// through signals, so Main stores them. The token, the host and KDE theming are never shown.
// Sort order (JOPL-0135) joins this form.
K.Page {
    id: page
    // The stored Web Clipper port.
    required property int port
    // The open sync folder, or an empty string.
    required property string syncFolder
    // The notebook card size on the shelf: "small", "medium" or "large" (JOPL-0134).
    required property string cardSize
    // Whether the port can change now. An open draft keeps its original port.
    property bool portEditable: true
    // Whether another sync folder can be chosen now.
    property bool syncFolderEditable: true
    signal portEdited(int port)
    signal cardSizeEdited(string size)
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

        K.Separator {
            K.FormData.isSection: true
            K.FormData.label: qsTr("Shelf")
        }
        C.ComboBox {
            objectName: "cardSizePreference"
            K.FormData.label: qsTr("Notebook card size:")
            textRole: "text"
            valueRole: "value"
            model: [
                {value: "small", text: qsTr("Small")},
                {value: "medium", text: qsTr("Medium")},
                {value: "large", text: qsTr("Large")}
            ]
            // Read from the model, not indexOfValue(), which does not notify when the model loads.
            readonly property int storedIndex: model.findIndex(entry => entry.value === page.cardSize)
            currentIndex: storedIndex
            Accessible.name: qsTr("Notebook card size")
            // A choice replaces the currentIndex binding, so restore it: Restore defaults
            // changes cardSize later.
            onActivated: {
                page.cardSizeEdited(currentValue)
                currentIndex = Qt.binding(() => storedIndex)
            }
        }
    }
}
