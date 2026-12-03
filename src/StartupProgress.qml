import QtQuick
import QtQuick.Controls as C
import QtQuick.Layouts
import org.kde.kirigami as K

// The small window that shows while WindowStartup builds Main in slices (JOPL-0229). It stays
// light, so it draws at once, and Main replaces it when it is complete.
C.ApplicationWindow {
    id: progress
    objectName: "startupProgress"
    visible: true
    title: qsTr("Joplin Folio")
    width: K.Units.gridUnit * 18
    height: content.implicitHeight + 2 * K.Units.largeSpacing
    K.Theme.colorSet: K.Theme.Window
    color: K.Theme.backgroundColor
    font: K.Theme.defaultFont

    RowLayout {
        id: content
        anchors.fill: parent
        anchors.margins: K.Units.largeSpacing
        spacing: K.Units.largeSpacing

        C.BusyIndicator {
            running: progress.visible
            Layout.preferredWidth: K.Units.iconSizes.medium
            Layout.preferredHeight: Layout.preferredWidth
            Accessible.ignored: true
        }
        C.Label {
            objectName: "startupProgressText"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Opening Joplin Folio…")
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
        }
    }
}
