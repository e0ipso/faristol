import QtQuick
import QtQuick.Controls as C
import QtQuick.Layouts
import org.kde.kirigami as K
import org.kde.kirigamiaddons.formcard as FormCard
import "NotebookArtwork.js" as NotebookArtwork
import "ReadableColor.js" as ReadableColor

// The Configure Faristol page (JOPL-0065), as FormCard groups (JOPL-0168). It shows Faristol's own
// preferences and reports changes through signals, so Main stores them at once.
K.Page {
    id: page
    // The stored Web Clipper port.
    required property int port
    // The open sync folder, or an empty string.
    required property string syncFolder
    // The notebook card size on the shelf, including "none" for cards without artwork.
    required property string cardSize
    // The text size step, such as "normal" (issue #71).
    required property string textSize
    // The shelf card's width and height for each card size, as Main's cardDimensions (JOPL-0173).
    property var cardDimensions: ({})
    // The notebook and note sort orders, as "<key>-<direction>" (JOPL-0135).
    required property string notebookOrder
    required property string noteOrder
    // Whether the port can change now. An open draft keeps its original port.
    property bool portEditable: true
    // The stored Joplin Server account as "email on host", or an empty string (plan 10).
    property string serverAccount: ""
    // Whether the Joplin Server account can change now.
    property bool serverEditable: true
    // Why the last sign-out could not remove the saved sign-in, or an empty string.
    property string serverProblem: ""
    // Whether another sync folder can be chosen now.
    property bool syncFolderEditable: true
    // Why the port or the sync folder cannot change now. Shown under a disabled control.
    property string lockedReason: ""
    property bool apiServerAvailable: false
    // Background mode (issue #40): whether Faristol can run in the background, the stored
    // setting, and whether the desktop has a status icon area. Restore defaults keeps the setting.
    property bool backgroundModeAvailable: false
    property bool runInBackground: false
    property bool trayAvailable: false
    signal runInBackgroundEdited(bool enabled)
    signal openApiServer()
    signal openAbout()
    signal portEdited(int port)
    signal cardSizeEdited(string size)
    signal textSizeEdited(string size)
    signal notebookOrderEdited(string order)
    signal noteOrderEdited(string order)
    // The user asks to choose another sync folder (JOPL-0104). Main opens the folder dialog.
    signal chooseSyncFolder()
    // The user asks to sign in to a Joplin Server account, or to sign out of the stored one. Main
    // opens the sign-in dialog, or removes the stored sign-in and closes that library.
    signal signInServer()
    signal signOutServer()

    readonly property var sortOrders: [
        {value: "title-asc", text: qsTr("Title, A to Z")},
        {value: "title-desc", text: qsTr("Title, Z to A")},
        {value: "updated-desc", text: qsTr("Last updated, newest first")},
        {value: "updated-asc", text: qsTr("Last updated, oldest first")},
        {value: "created-desc", text: qsTr("Created, newest first")},
        {value: "created-asc", text: qsTr("Created, oldest first")}
    ]

    // One setting in a FormCard: its name and a one-sentence description, with the control after
    // them. The control keeps its own focus and accessible name, so the row itself takes no focus.
    component Setting: FormCard.AbstractFormDelegate {
        id: setting
        // The setting's name.
        required property string label
        // One sentence on what the setting does, or why it cannot change now.
        required property string description
        // The control, placed after the name.
        default property alias control: controlSlot.data

        // Compact rows, so the page fits a 600 px window with a 16 pt font.
        verticalPadding: K.Units.smallSpacing
        focusPolicy: Qt.NoFocus
        hoverEnabled: false
        background: null
        Accessible.ignored: true
        contentItem: RowLayout {
            spacing: K.Units.largeSpacing
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0
                C.Label {
                    Layout.fillWidth: true
                    text: setting.label
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    Accessible.ignored: true
                }
                C.Label {
                    Layout.fillWidth: true
                    text: setting.description
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: ReadableColor.secondary(K.Theme.textColor, K.Theme.backgroundColor)
                    Accessible.ignored: true
                }
            }
            RowLayout {
                id: controlSlot
                Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                spacing: K.Units.smallSpacing
            }
        }
    }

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

    title: qsTr("Configure Faristol")
    padding: 0
    // The dialog draws the background; the cards sit on it.
    background: null
    implicitHeight: form.implicitHeight + topPadding + bottomPadding
    implicitWidth: form.implicitWidth + leftPadding + rightPadding
    // The cards fill the dialog, with a margin that shows their rounded edges.
    readonly property real cardWidth: Math.max(0, scroll.availableWidth - 2 * K.Units.largeSpacing)

    // Whether text names a port from 1 to 65535.
    function validPort(text: string): bool {
        return /^[0-9]+$/.test(text) && Number(text) >= 1 && Number(text) <= 65535
    }

    function focusFirstField() {
        portBox.forceActiveFocus(Qt.TabFocusReason)
    }

    function focusApiServer() {
        apiServerSettings.forceActiveFocus(Qt.TabFocusReason)
    }

    function focusAbout() {
        aboutButton.forceActiveFocus(Qt.TabFocusReason)
    }

    // Reports a typed port once the edit ends: Return, leaving the field, or closing the dialog
    // (JOPL-0193). The spin box keeps its last valid value, so text that is not a port reports
    // nothing new.
    function commitPort() {
        if (page.portEditable && portBox.value !== page.port)
            page.portEdited(portBox.value)
    }

    // Shows the stored port again. A typed port replaces the field's binding to the stored port,
    // so a later change to the stored port, or Restore defaults, sets the field here (JOPL-0195).
    function showStoredPort() {
        portBox.value = page.port
        // A style that sets the value only when the edit ends (Fusion, on macOS) keeps typed text
        // when the value does not change, and would store that text when the edit ends. The text
        // is replaced as typing replaces it, which keeps the style's binding to displayText.
        const input = portBox.contentItem as TextInput
        const shown = String(portBox.value) // As portBox.textFromValue shows a port.
        if (input && input.text !== shown) {
            input.remove(0, input.length)
            input.insert(0, shown)
        }
    }

    onPortChanged: showStoredPort()

    // Scrolls the page so the keyboard's focused control shows, if it is on the page.
    function revealFocus() {
        if (!page.visible || !page.Window.window)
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

    // Keep the keyboard's focused control in view as Tab moves between rows, as on the API Server
    // page. The page scrolls when the window is too short for it (issue #71).
    Connections {
        target: page.Window.window
        function onActiveFocusItemChanged() {
            page.revealFocus()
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
                objectName: "configureForm"
                width: viewport.width
                spacing: 0
                // A new text size changes the row heights and moves the focused control, so show
                // it again once the layout settles (issue #71).
                onHeightChanged: Qt.callLater(page.revealFocus)

                FormCard.FormHeader {
                    title: qsTr("Library")
                    topPadding: K.Units.smallSpacing
                    maximumWidth: page.cardWidth
                }
                FormCard.FormCard {
                    maximumWidth: page.cardWidth
                    Setting {
                        id: syncFolderSetting
                        label: qsTr("Sync folder")
                        description: !page.syncFolderEditable && page.lockedReason ? page.lockedReason
                            : qsTr("Faristol reads and saves notes here.")
                        C.Label {
                            id: syncFolderPath
                            objectName: "syncFolderPreference"
                            Layout.maximumWidth: 10 * K.Units.gridUnit
                            text: page.syncFolder || qsTr("None")
                            textFormat: Text.PlainText
                            elide: Text.ElideMiddle
                            color: page.syncFolder ? K.Theme.textColor : K.Theme.disabledTextColor
                            Accessible.name: qsTr("Sync folder: %1").arg(text)
                            // The path is shortened in the middle, so hovering shows all of it.
                            property alias pathToolTip: pathToolTip
                            HoverHandler { id: syncFolderHover }
                            C.ToolTip {
                                id: pathToolTip
                                visible: syncFolderHover.hovered && page.syncFolder !== ""
                                text: page.syncFolder
                                delay: K.Units.toolTipDelay
                            }
                        }
                        C.Button {
                            objectName: "chooseSyncFolderPreference"
                            text: qsTr("Choose…")
                            icon.name: "document-open-folder"
                            enabled: page.syncFolderEditable
                            Accessible.name: qsTr("Choose sync folder")
                            Accessible.description: syncFolderSetting.description
                            onClicked: page.chooseSyncFolder()
                        }
                    }
                    FormCard.FormDelegateSeparator {}
                    Setting {
                        id: serverSetting
                        objectName: "serverAccountPreference"
                        label: qsTr("Joplin Server")
                        description: !page.serverEditable && page.lockedReason ? page.lockedReason
                            : page.serverAccount ? qsTr("Signed in as %1.").arg(page.serverAccount)
                            : qsTr("Read the notes of your Joplin Server account. Its password stays out of Faristol's settings.")
                        // One action at a time, so the row fits a narrow dialog: sign in without a stored
                        // account, sign out with one.
                        C.Button {
                            objectName: "serverSignInPreference"
                            visible: !page.serverAccount
                            text: qsTr("Sign in…")
                            icon.name: "network-connect"
                            enabled: page.serverEditable
                            Accessible.name: qsTr("Sign in to Joplin Server")
                            Accessible.description: serverSetting.description
                            onClicked: page.signInServer()
                        }
                        C.Button {
                            objectName: "serverSignOutPreference"
                            visible: !!page.serverAccount
                            text: qsTr("Sign out")
                            icon.name: "network-disconnect"
                            enabled: page.serverEditable
                            Accessible.name: qsTr("Sign out of Joplin Server")
                            Accessible.description: serverSetting.description
                            onClicked: page.signOutServer()
                        }
                    }
                    K.InlineMessage {
                        objectName: "serverSignOutProblem"
                        Layout.fillWidth: true
                        Layout.margins: K.Units.smallSpacing
                        type: K.MessageType.Error
                        visible: page.serverProblem !== ""
                        text: page.serverProblem
                        Accessible.role: Accessible.AlertMessage
                        Accessible.name: text
                    }
                    FormCard.FormDelegateSeparator {}
                    Setting {
                        id: portSetting
                        label: qsTr("Web Clipper port")
                        description: !page.portEditable && page.lockedReason ? page.lockedReason
                            : qsTr("Where Joplin's Web Clipper listens.")
                        C.SpinBox {
                            id: portBox
                            objectName: "portPreference"
                            from: 1
                            to: 65535
                            editable: true
                            enabled: page.portEditable
                            value: page.port
                            // A port shows as typed, without digit grouping.
                            textFromValue: (value, locale) => String(value)
                            valueFromText: (text, locale) => Number(text)
                            Accessible.name: qsTr("Web Clipper port")
                            Accessible.description: portStatus.visible ? portStatus.text : portSetting.description
                            // The desktop style sets the value from each typed valid prefix and reports it
                            // as modified before the field reports its new text. The arrow keys and the spin
                            // buttons change the value, and so the text, before they report it. So a
                            // modified value that the last reported text already shows is a step and is
                            // stored at once; a typed value waits for commitPort (JOPL-0193).
                            // Not a binding: it must not follow a typed value before the text does.
                            property string shownText
                            Component.onCompleted: shownText = (contentItem as TextInput).text
                            onValueModified: {
                                if (Number(shownText) === value)
                                    page.portEdited(value)
                            }
                            Connections {
                                target: portBox.contentItem as TextInput
                                function onTextChanged() {
                                    portBox.shownText = (portBox.contentItem as TextInput).text
                                }
                                function onEditingFinished() {
                                    page.commitPort()
                                }
                            }
                        }
                    }
                    K.InlineMessage {
                        id: portStatus
                        objectName: "portStatus"
                        Layout.fillWidth: true
                        Layout.margins: K.Units.smallSpacing
                        type: K.MessageType.Error
                        // The spin box keeps its last valid value until the typed text is a port.
                        visible: page.portEditable && !page.validPort((portBox.contentItem as TextInput)?.text ?? "")
                        text: qsTr("Enter a port from 1 to 65535.")
                    }
                }

                FormCard.FormCard {
                    visible: page.apiServerAvailable
                    Layout.topMargin: K.Units.largeSpacing
                    maximumWidth: page.cardWidth
                    FormCard.FormButtonDelegate {
                        id: apiServerSettings
                        objectName: "apiServerSettings"
                        text: qsTr("API Server")
                        icon.name: "network-server"
                        Accessible.name: text
                        onClicked: page.openApiServer()
                    }
                }

                FormCard.FormCard {
                    visible: page.backgroundModeAvailable
                    Layout.topMargin: K.Units.largeSpacing
                    maximumWidth: page.cardWidth
                    Setting {
                        id: backgroundSetting
                        label: qsTr("Keep running in the background when the window is closed")
                        description: page.trayAvailable
                            ? qsTr("Closing the window hides it, the API server keeps running, and the status icon brings the window back or quits Faristol.")
                            : qsTr("This desktop has no status icon area, so closing the window quits Faristol.")
                        C.Switch {
                            id: backgroundSwitch
                            objectName: "runInBackgroundPreference"
                            enabled: page.trayAvailable
                            // Without a status icon area, closing quits whatever the stored setting says.
                            checked: page.runInBackground && page.trayAvailable
                            Accessible.name: backgroundSetting.label
                            Accessible.description: backgroundSetting.description
                            // A toggle replaces the checked binding, so restore it: the stored setting and
                            // the status icon area can change later.
                            onToggled: {
                                page.runInBackgroundEdited(checked)
                                checked = Qt.binding(() => page.runInBackground && page.trayAvailable)
                            }
                        }
                    }
                }

                FormCard.FormHeader {
                    title: qsTr("Display")
                    topPadding: K.Units.largeSpacing
                    maximumWidth: page.cardWidth
                }
                FormCard.FormCard {
                    maximumWidth: page.cardWidth
                    Setting {
                        id: cardSizeSetting
                        label: qsTr("Notebook card size")
                        description: qsTr("Choose a cover size or show just the title panel.")
                        // A sample notebook card with the shelf's cover and the shelf card's dimensions for
                        // the chosen size (JOPL-0173). It shows at one fixed scale, so the sizes keep their
                        // proportions and the largest fits the row without making it taller.
                        Item {
                            id: cardSample
                            readonly property size largest: Object.keys(page.cardDimensions).reduce((big, size) =>
                                Qt.size(Math.max(big.width, page.cardDimensions[size].width),
                                        Math.max(big.height, page.cardDimensions[size].height)), Qt.size(0, 0))
                            readonly property real previewScale: largest.width > 0 && largest.height > 0
                                ? Math.min(8 * K.Units.gridUnit / largest.width, 3 * K.Units.gridUnit / largest.height) : 0
                            visible: previewScale > 0
                            Layout.preferredWidth: largest.width * previewScale
                            Layout.preferredHeight: largest.height * previewScale
                            Accessible.ignored: true
                            Rectangle {
                                id: sampleCard
                                objectName: "cardSizeSample"
                                readonly property size dimensions: page.cardDimensions[page.cardSize] ?? Qt.size(0, 0)
                                readonly property bool showArtwork: page.cardSize !== "none"
                                // The default scheme argument reads the colour scheme, so the binding follows
                                // it, as the shelf's artworkFor() does.
                                readonly property var artwork: NotebookArtwork.forMotif(0)
                                anchors.left: parent.left
                                anchors.verticalCenter: parent.verticalCenter
                                width: dimensions.width
                                height: dimensions.height
                                scale: cardSample.previewScale
                                transformOrigin: Item.Left
                                color: artwork.paper
                                // The shelf card's artwork and spine.
                                Jacket {
                                    visible: sampleCard.showArtwork
                                    x: K.Units.smallSpacing + K.Units.mediumSpacing
                                    y: K.Units.smallSpacing
                                    width: parent.width - x - K.Units.smallSpacing
                                    height: Math.round(parent.height * .52)
                                    paper: sampleCard.artwork.paper
                                    ink: sampleCard.artwork.ink
                                    spot: sampleCard.artwork.spot
                                    motif: sampleCard.artwork.motif
                                }
                                Rectangle {
                                    visible: sampleCard.showArtwork
                                    x: 2 * K.Units.smallSpacing
                                    y: K.Units.smallSpacing
                                    width: 1
                                    height: parent.height - 2 * K.Units.smallSpacing
                                    color: sampleCard.artwork.ink
                                    opacity: .24
                                }
                                C.Label {
                                    visible: !sampleCard.showArtwork
                                    anchors.centerIn: parent
                                    width: Math.max(0, parent.width - 4 * K.Units.largeSpacing)
                                    text: qsTr("Notebook")
                                    color: sampleCard.artwork.ink
                                    font.family: "serif"
                                    font.bold: true
                                    font.pixelSize: Math.round(K.Units.gridUnit * 1.5)
                                    elide: Text.ElideRight
                                    textFormat: Text.PlainText
                                }
                            }
                        }
                        Choice {
                            objectName: "cardSizePreference"
                            model: [
                                {value: "none", text: qsTr("None")},
                                {value: "small", text: qsTr("Small")},
                                {value: "medium", text: qsTr("Medium")},
                                {value: "large", text: qsTr("Large")}
                            ]
                            chosen: page.cardSize
                            Accessible.name: qsTr("Notebook card size")
                            Accessible.description: cardSizeSetting.description
                            onChosenEdited: value => page.cardSizeEdited(value)
                        }
                    }
                    FormCard.FormDelegateSeparator {}
                    Setting {
                        id: textSizeSetting
                        label: qsTr("Text size")
                        description: qsTr("Make text in Faristol smaller or bigger.")
                        Choice {
                            objectName: "textSizeChoice"
                            model: [
                                {value: "verySmall", text: qsTr("Very small")},
                                {value: "small", text: qsTr("Small")},
                                {value: "normal", text: qsTr("Normal")},
                                {value: "big", text: qsTr("Big")},
                                {value: "veryBig", text: qsTr("Very big")}
                            ]
                            chosen: page.textSize
                            Accessible.name: qsTr("Text size")
                            Accessible.description: textSizeSetting.description
                            onChosenEdited: value => page.textSizeEdited(value)
                        }
                    }
                    FormCard.FormDelegateSeparator {}
                    Setting {
                        id: notebookOrderSetting
                        label: qsTr("Sort notebooks by")
                        description: qsTr("The order of notebooks on the shelf.")
                        Choice {
                            objectName: "notebookOrderPreference"
                            model: page.sortOrders
                            chosen: page.notebookOrder
                            Accessible.name: qsTr("Sort notebooks by")
                            Accessible.description: notebookOrderSetting.description
                            onChosenEdited: value => page.notebookOrderEdited(value)
                        }
                    }
                    FormCard.FormDelegateSeparator {}
                    Setting {
                        id: noteOrderSetting
                        label: qsTr("Sort notes by")
                        description: qsTr("The order of notes in a notebook.")
                        Choice {
                            objectName: "noteOrderPreference"
                            model: page.sortOrders
                            chosen: page.noteOrder
                            Accessible.name: qsTr("Sort notes by")
                            Accessible.description: noteOrderSetting.description
                            onChosenEdited: value => page.noteOrderEdited(value)
                        }
                    }
                }

                // The scope of the dialog's Restore Defaults button, whose label depends on the style.
                FormCard.FormSectionText {
                    objectName: "restoreDefaultsScope"
                    Layout.maximumWidth: page.cardWidth
                    text: qsTr("Defaults reset the text size, port, card size, sort orders and sidebar.")
                }

                FormCard.FormCard {
                    Layout.topMargin: K.Units.largeSpacing
                    maximumWidth: page.cardWidth
                    FormCard.FormButtonDelegate {
                        id: aboutButton
                        objectName: "aboutButton"
                        text: qsTr("About Faristol")
                        icon.name: "help-about"
                        Accessible.name: text
                        onClicked: page.openAbout()
                    }
                }
            }
        }
    }
}
