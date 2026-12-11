pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as C
import QtQuick.Dialogs as D
import QtQuick.Layouts
import org.kde.kirigami as K
import org.kde.kirigamiaddons.formcard as FormCard
import "ReadableColor.js" as ReadableColor

C.Page {
    id: page
    required property var host
    property int port: 8443
    property string address: "127.0.0.1"
    property var addresses: []
    property var clients: []
    property string actionMessage: ""
    readonly property real cardWidth: Math.max(0, scroll.availableWidth - 2 * K.Units.largeSpacing)

    padding: 0
    background: null
    implicitHeight: Math.min(form.implicitHeight, 30 * K.Units.gridUnit) + footer.implicitHeight
    implicitWidth: 34 * K.Units.gridUnit

    function reloadClients() {
        clients = host ? host.registeredClients() : []
    }

    function grantSummary(grant) {
        if (!grant)
            return qsTr("No access to the selected library")
        const row = (host?.notebooks ?? []).find(entry => entry.value === grant.root)
        const scope = grant.root ? qsTr("Notebook subtree %1").arg(row ? row.path : grant.root) : qsTr("All notebooks")
        const permissions = [qsTr("Read")]
        if (grant.notesWrite)
            permissions.push(qsTr("Write notes"))
        if (grant.notebooksWrite)
            permissions.push(qsTr("Manage notebooks"))
        // The path can hold "%1", so no arg() call runs after the path is in.
        return [scope, permissions.join(qsTr(", "))].join("\n")
    }

    function prepare() {
        address = host.storedAddress
        port = host.storedPort
        addresses = host.localAddresses()
        if (!addresses.includes(address))
            addresses = [address].concat(addresses)
        reloadClients()
        actionMessage = ""
        viewport.contentY = viewport.originY
    }

    function focusFirstField() {
        if (addressBox.enabled)
            addressBox.forceActiveFocus(Qt.TabFocusReason)
        else
            listenerButton.forceActiveFocus(Qt.TabFocusReason)
    }

    function showSecret(registration) {
        generatedId.text = registration.id
        generatedSecret.text = registration.secret
        secretDialog.open()
    }

    Connections {
        target: page.host
        function onClientsChanged() { page.reloadClients() }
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

    component Details: FormCard.FormTextDelegate {
        textItem.textFormat: Text.PlainText
        descriptionItem.textFormat: Text.PlainText
        descriptionItem.wrapMode: Text.Wrap
    }

    component Controls: FormCard.AbstractFormDelegate {
        default property alias controls: buttons.data
        verticalPadding: K.Units.smallSpacing
        focusPolicy: Qt.NoFocus
        hoverEnabled: false
        background: null
        Accessible.ignored: true
        contentItem: RowLayout {
            id: buttons
            spacing: K.Units.smallSpacing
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

                FormCard.FormHeader {
                    title: qsTr("Listener")
                    maximumWidth: page.cardWidth
                }
                FormCard.FormCard {
                    maximumWidth: page.cardWidth
                    Details {
                        id: listenerStatus
                        objectName: "apiListenerStatus"
                        text: page.host?.running ? qsTr("API server running") : qsTr("API server stopped")
                        description: page.host?.running ? String(page.host.listeningUrl) : ""
                        Accessible.role: Accessible.StatusBar
                        Accessible.name: description ? qsTr("%1 at %2").arg(text).arg(description) : text
                        Announcer { target: listenerStatus }
                    }
                    FormCard.FormDelegateSeparator {}
                    Details {
                        objectName: "apiSelectedLibrary"
                        text: qsTr("Selected library")
                        description: page.host?.selectedLibrary || qsTr("None")
                    }
                    Details {
                        visible: !page.host?.selectedLibrary
                        text: qsTr("Current library")
                        description: page.host?.currentLibrary || qsTr("Open a library and wait for it to finish loading.")
                    }
                    // The library choice has its own row, apart from the listener's address.
                    Controls {
                        visible: !page.host?.selectedLibrary
                        C.Button {
                            objectName: "apiUseCurrentLibrary"
                            text: qsTr("Use current library")
                            icon.name: "folder-open"
                            enabled: !!page.host?.currentLibrary
                            Accessible.description: qsTr("Choose which library the API server will serve when you start it.")
                            onClicked: {
                                if (page.host.selectCurrentLibrary()) {
                                    page.actionMessage = qsTr("Library selected.")
                                    listenerButton.forceActiveFocus(Qt.TabFocusReason)
                                }
                            }
                        }
                    }
                    FormCard.FormDelegateSeparator {}
                    Details {
                        text: qsTr("Listen address")
                        description: qsTr("Use loopback for agents on this computer or select a specific local address.")
                    }
                    Controls {
                        C.ComboBox {
                            id: addressBox
                            objectName: "apiListenAddress"
                            Layout.fillWidth: true
                            model: page.addresses
                            currentIndex: page.addresses.indexOf(page.address)
                            enabled: !page.host?.running
                            Accessible.name: qsTr("Listen address")
                            onActivated: {
                                page.address = currentText
                                currentIndex = Qt.binding(() => page.addresses.indexOf(page.address))
                            }
                        }
                        C.Button {
                            id: listenerButton
                            objectName: "apiStartStop"
                            text: page.host?.running ? qsTr("Stop") : qsTr("Start")
                            icon.name: page.host?.running ? "media-playback-stop" : "media-playback-start"
                            Accessible.name: page.host?.running ? qsTr("Stop API server") : qsTr("Start API server")
                            enabled: page.host?.running || !!page.host?.selectedLibrary
                            onClicked: {
                                page.actionMessage = ""
                                if (page.host.running)
                                    page.host.stop()
                                else
                                    page.host.start(page.address, page.port)
                            }
                        }
                    }
                    Controls {
                        C.CheckBox {
                            id: startAtLaunch
                            objectName: "apiStartAtLaunch"
                            text: qsTr("Start the API server when Faristol opens")
                            enabled: page.host?.listenerStored ?? false
                            checked: page.host?.startAtLaunch ?? false
                            Accessible.description: startAtLaunchDetails.text
                            onToggled: {
                                page.actionMessage = ""
                                page.host.startAtLaunch = checked
                                checked = Qt.binding(() => page.host?.startAtLaunch ?? false)
                            }
                        }
                    }
                    Details {
                        id: startAtLaunchDetails
                        objectName: "apiStartAtLaunchDetails"
                        text: !page.host?.listenerStored ? qsTr("Start the API server once to choose this.")
                            : page.host.storedPort === 0
                            ? qsTr("Uses %1 on an available port and the library %2, from the last successful start.")
                                .arg(page.host.storedAddress).arg(page.host.storedLibrary)
                            : qsTr("Uses %1:%2 and the library %3, from the last successful start.")
                                .arg(page.host.storedAddress).arg(page.host.storedPort).arg(page.host.storedLibrary)
                    }
                    Controls {
                        C.Button {
                            objectName: "apiExportConnection"
                            text: qsTr("Export connection settings…")
                            icon.name: "document-export"
                            enabled: page.host?.running ?? false
                            onClicked: exportDialog.open()
                        }
                    }
                }

                FormCard.FormHeader {
                    title: qsTr("MCP Server")
                    maximumWidth: page.cardWidth
                }
                FormCard.FormCard {
                    maximumWidth: page.cardWidth
                    Controls {
                        C.CheckBox {
                            objectName: "apiMcpEnabled"
                            text: qsTr("Enable MCP Server")
                            checked: page.host?.mcpEnabled ?? false
                            onToggled: {
                                page.actionMessage = ""
                                page.host.mcpEnabled = checked
                            }
                        }
                    }
                    Details {
                        id: mcpStatus
                        objectName: "apiMcpStatus"
                        focusPolicy: Qt.TabFocus
                        readonly property string url: String(page.host?.mcpUrl ?? "")
                        // Other addresses serve registered clients only: they sign in with approval in this window, or use client_credentials.
                        readonly property string access: (page.host?.listeningOnLoopback ?? true) ? ""
                            : qsTr("Only registered clients with a notebook grant can connect here. They get the MCP tools that their grants allow. They sign in with approval in this window, or with client credentials.")
                        text: url ? qsTr("MCP endpoint available")
                            : page.host?.mcpEnabled ? qsTr("MCP endpoint unavailable") : qsTr("MCP is off")
                        description: url ? [url, access].filter(line => line).join("\n")
                            : page.host?.mcpEnabled ? qsTr("Start the API server with a library selected.")
                            : qsTr("Lets approved local clients read the selected library over MCP. Registered clients can also make the changes that their grants allow.")
                        Accessible.role: Accessible.StatusBar
                        Accessible.name: qsTr("%1. %2").arg(text).arg(description)
                        background: Rectangle {
                            visible: mcpStatus.visualFocus
                            color: "transparent"
                            border.color: K.Theme.focusColor
                            border.width: Math.max(1, K.Units.smallSpacing / 2)
                            radius: K.Units.smallSpacing
                        }
                        Announcer { target: mcpStatus }
                    }
                    Controls {
                        C.Button {
                            objectName: "apiCopyMcpUrl"
                            text: qsTr("Copy MCP URL")
                            icon.name: "edit-copy"
                            enabled: mcpStatus.url !== ""
                            onClicked: {
                                if (page.host.copyMcpUrl())
                                    page.actionMessage = qsTr("MCP URL copied.")
                            }
                        }
                    }
                }

                FormCard.FormHeader {
                    title: qsTr("Registered clients")
                    maximumWidth: page.cardWidth
                }
                FormCard.FormCard {
                    maximumWidth: page.cardWidth
                    Details {
                        visible: page.clients.length === 0
                        text: qsTr("No registered clients")
                    }
                    Repeater {
                        model: page.clients
                        ColumnLayout {
                            id: clientRow
                            required property var modelData
                            required property int index
                            Layout.fillWidth: true
                            spacing: 0
                            FormCard.FormDelegateSeparator { visible: clientRow.index > 0 }
                            // The client's name and its grants first. The ID follows, muted and
                            // selectable, so it can be copied.
                            Details {
                                objectName: "apiClientGrant"
                                Layout.fillWidth: true
                                text: clientRow.modelData.name
                                description: page.grantSummary(clientRow.modelData.grant)
                            }
                            FormCard.AbstractFormDelegate {
                                Layout.fillWidth: true
                                verticalPadding: 0
                                focusPolicy: Qt.NoFocus
                                hoverEnabled: false
                                background: null
                                contentItem: TextEdit {
                                    objectName: "apiClientId"
                                    text: clientRow.modelData.id
                                    readOnly: true
                                    selectByMouse: true
                                    activeFocusOnTab: true
                                    textFormat: TextEdit.PlainText
                                    wrapMode: TextEdit.WrapAnywhere
                                    font: K.Theme.smallFont
                                    color: ReadableColor.secondary(K.Theme.textColor, K.Theme.backgroundColor)
                                    selectionColor: K.Theme.highlightColor
                                    selectedTextColor: K.Theme.highlightedTextColor
                                    Accessible.role: Accessible.EditableText
                                    Accessible.name: qsTr("Client ID of %1").arg(clientRow.modelData.name)
                                    Accessible.readOnly: true
                                }
                            }
                            Controls {
                                Layout.fillWidth: true
                                C.Button {
                                    objectName: "apiEditGrant"
                                    text: qsTr("Edit grants…")
                                    icon.name: "document-edit"
                                    Accessible.name: qsTr("Edit grants for %1").arg(clientRow.modelData.name)
                                    enabled: !!page.host?.selectedLibrary
                                    onClicked: grantDialog.showFor(clientRow.modelData)
                                }
                                C.Button {
                                    objectName: "apiRotateClient"
                                    text: qsTr("Rotate secret…")
                                    icon.name: "view-refresh"
                                    Accessible.name: qsTr("Rotate secret for %1").arg(clientRow.modelData.name)
                                    onClicked: clientAction.showFor(clientRow.modelData, true)
                                }
                                C.Button {
                                    objectName: "apiRevokeClient"
                                    text: qsTr("Revoke…")
                                    icon.name: "edit-delete"
                                    Accessible.name: qsTr("Revoke %1").arg(clientRow.modelData.name)
                                    onClicked: clientAction.showFor(clientRow.modelData, false)
                                }
                            }
                        }
                    }
                    FormCard.FormDelegateSeparator { visible: page.clients.length > 0 }
                    Controls {
                        C.Button {
                            objectName: "apiCreateClient"
                            text: qsTr("Create client…")
                            icon.name: "list-add"
                            enabled: !!page.host?.selectedLibrary
                            onClicked: grantDialog.showFor(null)
                        }
                    }
                }

                FormCard.FormHeader {
                    title: qsTr("Recent API activity")
                    maximumWidth: page.cardWidth
                }
                FormCard.FormCard {
                    maximumWidth: page.cardWidth
                    Details {
                        visible: (page.host?.activity.length ?? 0) === 0
                        text: qsTr("No recent mutations")
                    }
                    Repeater {
                        model: page.host?.activity ?? []
                        Details {
                            id: mutationRow
                            required property var modelData
                            objectName: "apiMutationActivity"
                            focusPolicy: Qt.TabFocus
                            Accessible.role: Accessible.StaticText
                            Accessible.name: qsTr("%1. %2").arg(text).arg(description)
                            background: Rectangle {
                                visible: mutationRow.visualFocus
                                color: "transparent"
                                border.color: K.Theme.focusColor
                                border.width: Math.max(1, K.Units.smallSpacing / 2)
                                radius: K.Units.smallSpacing
                            }
                            text: qsTr("%1 · %2").arg(modelData.operation).arg(modelData.outcome)
                            description: qsTr("Client %1\nItem %2\n%3").arg(modelData.client)
                                .arg(modelData.itemId || qsTr("None"))
                                .arg(Qt.formatDateTime(modelData.time, Locale.ShortFormat))
                        }
                    }
                }
            }
        }
    }

    // Keep feedback visible while the user is working in any card.
    footer: ColumnLayout {
        spacing: 0
        K.InlineMessage {
            id: feedback
            objectName: "apiFeedback"
            Layout.fillWidth: true
            Layout.margins: visible ? K.Units.smallSpacing : 0
            text: page.host?.errorString || page.host?.refreshMessage || page.actionMessage
            visible: text !== ""
            type: page.host?.errorString ? K.MessageType.Error
                : page.host?.refreshMessage ? K.MessageType.Warning : K.MessageType.Information
            Accessible.role: type === K.MessageType.Error ? Accessible.AlertMessage : Accessible.StatusBar
            Accessible.name: text
            Announcer { target: feedback }
        }
    }

    D.FileDialog {
        id: exportDialog
        objectName: "apiConnectionFileDialog"
        title: qsTr("Export connection settings")
        fileMode: D.FileDialog.SaveFile
        defaultSuffix: "json"
        nameFilters: [qsTr("JSON files (*.json)")]
        onAccepted: {
            page.actionMessage = ""
            if (page.host.saveConnectionSettings(selectedFile))
                page.actionMessage = qsTr("Connection settings exported.")
        }
    }

    C.Dialog {
        id: grantDialog
        objectName: "apiGrantDialog"
        modal: true
        anchors.centerIn: parent
        width: Math.min(page.width, 30 * K.Units.gridUnit)
        property string clientId: ""
        readonly property bool creating: clientId === ""
        property var choices: []
        readonly property bool valid: !!page.host?.selectedLibrary
            && (!creating || clientName.text.trim() !== "") && notebookPicker.currentIndex >= 0
        title: creating ? qsTr("Create client") : qsTr("Edit client grants")
        standardButtons: C.Dialog.Ok | C.Dialog.Cancel

        function showFor(client) {
            page.actionMessage = ""
            clientId = client?.id ?? ""
            clientName.text = client?.name ?? ""
            notesWrite.checked = client?.grant?.notesWrite ?? false
            notebooksWrite.checked = client?.grant?.notebooksWrite ?? false
            choices = page.host.notebooks
            notebookPicker.reset(client?.grant?.root ?? "-")
            open()
        }

        onOpened: {
            standardButton(C.Dialog.Ok).enabled = Qt.binding(() => grantDialog.valid)
            if (creating)
                clientName.forceActiveFocus(Qt.TabFocusReason)
            else
                notebookPicker.forceActiveFocus(Qt.TabFocusReason)
        }
        onAccepted: {
            if (!valid)
                return
            const id = notebookPicker.currentValue
            if (creating) {
                const registration = page.host.createClient(clientName.text, id, notesWrite.checked, notebooksWrite.checked)
                if (registration.secret)
                    Qt.callLater(page.showSecret, registration)
            } else if (page.host.setClientGrant(clientId, id, notesWrite.checked, notebooksWrite.checked)) {
                page.actionMessage = qsTr("Client grants saved.")
            }
        }

        contentItem: ColumnLayout {
            spacing: K.Units.smallSpacing
            C.Label {
                visible: grantDialog.creating
                text: qsTr("Client name")
            }
            C.TextField {
                id: clientName
                objectName: "apiClientName"
                Layout.fillWidth: true
                visible: grantDialog.creating
                maximumLength: 128
                Accessible.name: qsTr("Client name")
            }
            C.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Notebook scope")
            }
            NotebookScopePicker {
                id: notebookPicker
                objectName: "apiNotebookScope"
                Layout.fillWidth: true
                notebooks: grantDialog.choices
                allowAll: true
            }
            C.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Clients can read within their notebook scope. Write grants apply to the REST API and to MCP.")
            }
            C.CheckBox {
                id: notesWrite
                objectName: "apiGrantNotesWrite"
                text: qsTr("Allow note writes")
            }
            C.CheckBox {
                id: notebooksWrite
                objectName: "apiGrantNotebooksWrite"
                text: qsTr("Allow notebook management")
            }
        }
    }

    C.Dialog {
        id: clientAction
        objectName: "apiClientAction"
        modal: true
        anchors.centerIn: parent
        width: Math.min(page.width, 27 * K.Units.gridUnit)
        property string clientId: ""
            property string clientName: ""
        property bool rotating: false
        title: rotating ? qsTr("Rotate client secret?") : qsTr("Revoke client?")
        standardButtons: C.Dialog.Yes | C.Dialog.Cancel

        function showFor(client, rotate) {
            page.actionMessage = ""
            clientAction.clientId = client.id
            clientAction.clientName = client.name
            clientAction.rotating = rotate
            open()
        }

        onOpened: standardButton(C.Dialog.Cancel).forceActiveFocus(Qt.TabFocusReason)
        onAccepted: {
            if (rotating) {
                const registration = page.host.rotateClient(clientId)
                if (registration.secret)
                    Qt.callLater(page.showSecret, registration)
            } else if (page.host.revokeClient(clientId)) {
                page.actionMessage = qsTr("Client revoked.")
            }
        }
        contentItem: C.Label {
            text: clientAction.rotating ? qsTr("Rotate the secret for %1? Its existing secret and tokens will expire immediately.").arg(clientAction.clientName)
                : qsTr("Revoke %1? Its access to Faristol will end immediately.").arg(clientAction.clientName)
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
    }

    C.Dialog {
        id: secretDialog
        objectName: "apiSecretDialog"
        modal: true
        anchors.centerIn: parent
        width: Math.min(page.width, 30 * K.Units.gridUnit)
        title: qsTr("Client credentials")
        standardButtons: C.Dialog.Close
        onOpened: generatedId.forceActiveFocus(Qt.TabFocusReason)
        onClosed: {
            generatedId.clear()
            generatedSecret.clear()
        }

        contentItem: ColumnLayout {
            spacing: K.Units.smallSpacing
            C.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Save this secret in your agent’s credential store. Faristol shows it only once.")
            }
            C.Label { text: qsTr("Client ID") }
            C.TextField {
                id: generatedId
                objectName: "apiGeneratedId"
                Layout.fillWidth: true
                readOnly: true
                selectByMouse: true
                Accessible.name: qsTr("Client ID")
            }
            C.Label { text: qsTr("Client secret") }
            C.TextField {
                id: generatedSecret
                objectName: "apiGeneratedSecret"
                Layout.fillWidth: true
                readOnly: true
                selectByMouse: true
                Accessible.name: qsTr("Client secret")
            }
        }
    }
}
