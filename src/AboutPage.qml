pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as C
import QtQuick.Layouts
import org.kde.kirigami as K
import org.kde.kirigamiaddons.formcard as FormCard

// The About Faristol page: identity, version, homepage, license and the libraries in use.
C.Page {
    id: page
    // main.cpp and the connected test harness expose AboutInfo as `aboutInfo`.
    // qmllint disable unqualified
    property var info: typeof aboutInfo !== "undefined" ? aboutInfo : null
    // qmllint enable unqualified
    readonly property real cardWidth: Math.max(0, scroll.availableWidth - 2 * K.Units.largeSpacing)

    padding: 0
    background: null
    implicitHeight: Math.min(form.implicitHeight, 30 * K.Units.gridUnit)
    implicitWidth: 34 * K.Units.gridUnit

    function prepare() {
        viewport.contentY = viewport.originY
    }

    function focusFirstField() {
        homepageButton.forceActiveFocus(Qt.TabFocusReason)
    }

    // Keep the keyboard's focused control in view as Tab moves between cards.
    Connections {
        target: page.Window.window
        function onActiveFocusItemChanged() {
            if (!page.visible)
                return
            const focus = page.Window.window.activeFocusItem
            let ancestor = focus
            while (ancestor && ancestor !== form)
                ancestor = ancestor.parent
            if (ancestor !== form)
                return
            const top = focus.mapToItem(form, 0, 0).y
            const bottom = top + focus.height
            if (top < viewport.contentY)
                viewport.contentY = top
            else if (bottom > viewport.contentY + viewport.height)
                viewport.contentY = bottom - viewport.height
        }
    }

    contentItem: C.ScrollView {
        id: scroll
        contentWidth: availableWidth
        C.ScrollBar.horizontal.policy: C.ScrollBar.AlwaysOff

        Flickable {
            id: viewport
            contentHeight: form.implicitHeight
            // A Flickable does not clip, so scrolled cards would draw over the dialog title.
            clip: true
            ColumnLayout {
                id: form
                width: viewport.width
                spacing: 0

                FormCard.FormCard {
                    Layout.topMargin: K.Units.largeSpacing
                    maximumWidth: page.cardWidth
                    FormCard.AbstractFormDelegate {
                        focusPolicy: Qt.NoFocus
                        hoverEnabled: false
                        background: null
                        Accessible.ignored: true
                        contentItem: RowLayout {
                            spacing: K.Units.largeSpacing
                            K.Icon {
                                // The app icon compiled into Faristol, so it shows without an icon theme.
                                source: "qrc:/faristol/icons/com.canpicasoft.faristol.svg"
                                Layout.preferredWidth: K.Units.iconSizes.huge
                                Layout.preferredHeight: K.Units.iconSizes.huge
                                Accessible.ignored: true
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: K.Units.smallSpacing
                                ScaledHeading {
                                    objectName: "aboutName"
                                    Layout.fillWidth: true
                                    level: 1
                                    text: qsTr("Faristol")
                                    textFormat: Text.PlainText
                                    wrapMode: Text.Wrap
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: K.Units.smallSpacing
                                    C.Label {
                                        text: qsTr("Version")
                                        Accessible.ignored: true
                                    }
                                    C.Label {
                                        objectName: "aboutVersion"
                                        Layout.fillWidth: true
                                        text: Qt.application.version
                                        textFormat: Text.PlainText
                                        wrapMode: Text.Wrap
                                        Accessible.name: qsTr("Version %1").arg(text)
                                    }
                                }
                                C.Label {
                                    Layout.fillWidth: true
                                    text: qsTr("© Can Picasoft S.L.")
                                    textFormat: Text.PlainText
                                    wrapMode: Text.Wrap
                                }
                            }
                        }
                    }
                }

                FormCard.FormCard {
                    Layout.topMargin: K.Units.largeSpacing
                    maximumWidth: page.cardWidth
                    FormCard.FormButtonDelegate {
                        id: homepageButton
                        objectName: "aboutHomepage"
                        readonly property string url: "https://canpicasoft.com/"
                        text: qsTr("Homepage")
                        description: url
                        icon.name: "internet-services"
                        Accessible.name: qsTr("Homepage %1").arg(url)
                        onClicked: Qt.openUrlExternally(url)
                    }
                }

                FormCard.FormHeader {
                    title: qsTr("License")
                    maximumWidth: page.cardWidth
                }
                FormCard.FormCard {
                    maximumWidth: page.cardWidth
                    FormCard.FormButtonDelegate {
                        id: licenseButton
                        objectName: "aboutLicenseButton"
                        text: qsTr("GNU General Public License v3.0 or later")
                        icon.name: "license"
                        Accessible.name: text
                        onClicked: licenseDialog.open()
                    }
                }

                FormCard.FormHeader {
                    title: qsTr("Libraries in use")
                    maximumWidth: page.cardWidth
                }
                FormCard.FormCard {
                    Layout.bottomMargin: K.Units.largeSpacing
                    maximumWidth: page.cardWidth
                    Repeater {
                        objectName: "aboutLibraries"
                        model: page.info?.libraries ?? []
                        FormCard.FormTextDelegate {
                            required property var modelData
                            textItem.textFormat: Text.PlainText
                            descriptionItem.textFormat: Text.PlainText
                            descriptionItem.wrapMode: Text.Wrap
                            text: modelData.name
                            description: modelData.version
                                ? qsTr("%1 · %2").arg(modelData.version).arg(modelData.license)
                                : modelData.license
                        }
                    }
                }
            }
        }
    }

    C.Dialog {
        id: licenseDialog
        objectName: "aboutLicenseDialog"
        modal: true
        parent: page.C.Overlay.overlay
        anchors.centerIn: parent
        width: parent ? Math.min(parent.width - 2 * K.Units.gridUnit, 40 * K.Units.gridUnit) : 0
        height: parent ? Math.min(parent.height - 2 * K.Units.gridUnit, 32 * K.Units.gridUnit) : 0
        title: qsTr("GNU General Public License v3.0 or later")
        standardButtons: C.Dialog.Close
        onOpened: licenseText.forceActiveFocus(Qt.TabFocusReason)
        onClosed: licenseButton.forceActiveFocus(Qt.TabFocusReason)

        contentItem: C.ScrollView {
            C.ScrollBar.horizontal.policy: C.ScrollBar.AlwaysOff
            C.TextArea {
                id: licenseText
                objectName: "aboutLicenseText"
                readOnly: true
                wrapMode: Text.Wrap
                textFormat: TextEdit.PlainText
                text: page.info?.licenseText ?? ""
                Accessible.name: qsTr("License text")
            }
        }
    }
}
