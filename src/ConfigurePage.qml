import QtQuick
import QtQuick.Controls as C
import QtQuick.Layouts
import org.kde.kirigami as K

// The Configure Folio page (JOPL-0065). It shows Folio's own preferences and reports changes
// through signals, so Main stores them. The token, the host and KDE theming are never shown.
K.Page {
    id: page
    // The stored Web Clipper port.
    required property int port
    // The open sync folder, or an empty string.
    required property string syncFolder
    // The notebook card size on the shelf: "small", "medium" or "large" (JOPL-0134).
    required property string cardSize
    // The notebook and note sort orders, as "<key>-<direction>" (JOPL-0135).
    required property string notebookOrder
    required property string noteOrder
    // Whether the port can change now. An open draft keeps its original port.
    property bool portEditable: true
    // Whether another sync folder can be chosen now.
    property bool syncFolderEditable: true
    signal portEdited(int port)
    signal cardSizeEdited(string size)
    signal notebookOrderEdited(string order)
    signal noteOrderEdited(string order)

    readonly property var sortOrders: [
        {value: "title-asc", text: qsTr("Title, A to Z")},
        {value: "title-desc", text: qsTr("Title, Z to A")},
        {value: "updated-desc", text: qsTr("Last updated, newest first")},
        {value: "updated-asc", text: qsTr("Last updated, oldest first")},
        {value: "created-desc", text: qsTr("Created, newest first")},
        {value: "created-asc", text: qsTr("Created, oldest first")}
    ]

    // A list of {value, text} choices that shows the stored value and reports the user's choice.
    component Choice: C.ComboBox {
        id: choice
        // The stored value.
        required property string chosen
        signal chosenEdited(string value)
        textRole: "text"
        valueRole: "value"
        // Read from the model, not indexOfValue(), which does not notify when the model loads.
        readonly property int chosenIndex: model.findIndex(entry => entry.value === chosen)
        currentIndex: chosenIndex
        // A choice replaces the currentIndex binding, so restore it: Restore defaults changes
        // the stored value later.
        onActivated: {
            choice.chosenEdited(currentValue)
            currentIndex = Qt.binding(() => choice.chosenIndex)
        }
    }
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
            K.FormData.label: qsTr("Display")
        }
        Choice {
            objectName: "cardSizePreference"
            K.FormData.label: qsTr("Notebook card size:")
            model: [
                {value: "small", text: qsTr("Small")},
                {value: "medium", text: qsTr("Medium")},
                {value: "large", text: qsTr("Large")}
            ]
            chosen: page.cardSize
            Accessible.name: qsTr("Notebook card size")
            onChosenEdited: value => page.cardSizeEdited(value)
        }
        Choice {
            objectName: "notebookOrderPreference"
            K.FormData.label: qsTr("Sort notebooks by:")
            model: page.sortOrders
            chosen: page.notebookOrder
            Accessible.name: qsTr("Sort notebooks by")
            onChosenEdited: value => page.notebookOrderEdited(value)
        }
        Choice {
            objectName: "noteOrderPreference"
            K.FormData.label: qsTr("Sort notes by:")
            model: page.sortOrders
            chosen: page.noteOrder
            Accessible.name: qsTr("Sort notes by")
            onChosenEdited: value => page.noteOrderEdited(value)
        }
    }
}
