pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as C
import QtQuick.Layouts
import QtQuick.Dialogs as D
import org.kde.kirigami as K
import com.canpicasoft.folio.markdown
import "MarkdownSections.js" as MarkdownSections

// Imports a Markdown file as a new note (JOPL-0138) in three steps: choose the file and confirm
// its type, choose the notebook, then review the title and a preview. The dialog only collects
// the choices; it asks for the note with importRequested, and the window saves it. Closing the
// dialog at any step creates nothing.
C.Dialog {
    id: wizard
    objectName: "importWizard"
    modal: true
    title: qsTr("Import a document")

    // The notebooks to choose from, in library tree order: {id, label, depth}.
    property var notebooks: []
    // The notebook chosen when the wizard opens, such as the open notebook, or "".
    property string defaultNotebookId: ""
    // The window is saving the note. The wizard cannot change or close until the save ends.
    property bool busy: false
    // Why the last import failed, from the window.
    property string problem: ""
    // Draws the preview in the review step, such as a NoteSections that shows `previewNote`.
    property Component previewComponent: null

    // 0: file, 1: notebook, 2: review.
    property int step: 0
    // The chosen file as MarkdownFile.read() returns it, or null.
    property var file: null
    property string notebookId: ""
    readonly property bool fileReady: file?.type === "markdown"
    readonly property var resourceLinks: fileReady ? MarkdownSections.resourceLinks(file.text) : []
    readonly property var previewNote: fileReady ? {body: file.text, markup_language: 1} : null
    readonly property string chosenTitle: titleField.text.trim()
    readonly property bool canGoOn: !busy && (step === 0 ? fileReady : step === 1 ? !!notebookId : !!chosenTitle)

    signal importRequested(string notebookId, string title, string body)

    // Starts the wizard again at the first step with nothing chosen.
    function start() {
        step = 0
        file = null
        problem = ""
        titleField.text = ""
        notebookId = notebooks.some(notebook => notebook.id === defaultNotebookId) ? defaultNotebookId : (notebooks[0]?.id ?? "")
        open()
    }

    // Reads the file the file dialog returned. A file Folio cannot import shows why.
    function chooseFile(url) {
        if (busy)
            return
        file = MarkdownFile.read(url)
        problem = ""
        titleField.text = fileReady ? MarkdownSections.importTitle(file.text, file.fileName) : ""
    }

    function next() {
        if (!canGoOn)
            return
        if (step < 2) {
            ++step
            return
        }
        problem = ""
        importRequested(notebookId, chosenTitle, file.text)
    }

    function back() {
        if (!busy && step > 0)
            --step
    }

    // Moves focus into the step that is showing.
    function focusStep() {
        const target = step === 0 ? chooseButton : step === 1 ? notebookList : titleField
        target.forceActiveFocus(Qt.TabFocusReason)
    }

    onStepChanged: Qt.callLater(focusStep)
    onOpened: focusStep()
    closePolicy: busy ? C.Popup.NoAutoClose : C.Popup.CloseOnEscape

    // The desktop's file dialog. On KDE and in a sandbox it is the portal's native dialog.
    D.FileDialog {
        id: fileDialog
        objectName: "importFileDialog"
        title: qsTr("Choose a Markdown file to import")
        fileMode: D.FileDialog.OpenFile
        nameFilters: [qsTr("Markdown files (*.md *.markdown *.mdown *.mkd *.mkdn *.mdwn *.mdtext *.mdtxt *.txt *.text)"), qsTr("All files (*)")]
        onAccepted: wizard.chooseFile(selectedFile)
        onRejected: wizard.focusStep()
    }

    contentItem: ColumnLayout {
        spacing: K.Units.largeSpacing

        C.Label {
            objectName: "importStep"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            font.bold: true
            text: [qsTr("Step 1 of 3: Choose the file"), qsTr("Step 2 of 3: Choose the notebook"), qsTr("Step 3 of 3: Review the note")][wizard.step]
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }

        StackLayout {
            id: steps
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: wizard.step

            ColumnLayout {
                spacing: K.Units.mediumSpacing
                C.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Folio imports a Markdown file as a new note. The file stays as it is.")
                }
                RowLayout {
                    Layout.fillWidth: true
                    C.Button {
                        id: chooseButton
                        objectName: "importChooseFile"
                        text: qsTr("Choose file…")
                        icon.name: "document-open"
                        enabled: !wizard.busy
                        onClicked: fileDialog.open()
                    }
                    C.Label {
                        objectName: "importFileName"
                        Layout.fillWidth: true
                        elide: Text.ElideMiddle
                        text: wizard.file?.fileName ?? qsTr("No file chosen")
                    }
                }
                K.InlineMessage {
                    objectName: "importDetectedType"
                    Layout.fillWidth: true
                    visible: wizard.fileReady
                    type: K.MessageType.Information
                    text: qsTr("Folio detected a Markdown document. Choose Next to import it as Markdown.")
                }
                K.InlineMessage {
                    objectName: "importFileProblem"
                    Layout.fillWidth: true
                    visible: !!wizard.file && !wizard.fileReady
                    type: K.MessageType.Error
                    text: wizard.file?.reason ?? ""
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: text
                }
                Item { Layout.fillHeight: true }
            }

            ColumnLayout {
                spacing: K.Units.mediumSpacing
                C.Label {
                    id: notebookLabel
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Choose the notebook for the new note.")
                }
                C.ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: 6 * K.Units.gridUnit
                    ListView {
                        id: notebookList
                        objectName: "importNotebookList"
                        clip: true
                        model: wizard.notebooks
                        currentIndex: wizard.notebooks.findIndex(notebook => notebook.id === wizard.notebookId)
                        keyNavigationEnabled: true
                        activeFocusOnTab: true
                        Accessible.role: Accessible.List
                        Accessible.name: notebookLabel.text
                        onCurrentIndexChanged: {
                            if (currentIndex >= 0 && wizard.notebooks[currentIndex])
                                wizard.notebookId = wizard.notebooks[currentIndex].id
                        }
                        Keys.onReturnPressed: wizard.next()
                        Keys.onEnterPressed: wizard.next()
                        delegate: C.ItemDelegate {
                            id: notebookRow
                            required property var modelData
                            required property int index
                            objectName: "importNotebook"
                            width: ListView.view.width
                            leftPadding: K.Units.largeSpacing + modelData.depth * K.Units.gridUnit
                            text: modelData.label
                            highlighted: modelData.id === wizard.notebookId
                            focusPolicy: Qt.NoFocus
                            enabled: !wizard.busy
                            Accessible.role: Accessible.ListItem
                            Accessible.name: text
                            Accessible.selected: highlighted
                            onClicked: wizard.notebookId = modelData.id
                        }
                    }
                }
            }

            ColumnLayout {
                spacing: K.Units.mediumSpacing
                C.Label {
                    id: titleLabel
                    text: qsTr("Title")
                }
                C.TextField {
                    id: titleField
                    objectName: "importTitle"
                    Layout.fillWidth: true
                    enabled: !wizard.busy
                    placeholderText: qsTr("Add a title to import")
                    Accessible.name: titleLabel.text
                    onAccepted: wizard.next()
                }
                C.Label {
                    objectName: "importDestination"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("New note in %1").arg(wizard.notebooks.find(notebook => notebook.id === wizard.notebookId)?.label ?? "")
                }
                K.InlineMessage {
                    objectName: "importResourceWarning"
                    Layout.fillWidth: true
                    visible: wizard.resourceLinks.length > 0
                    type: K.MessageType.Warning
                    text: qsTr("This file links %n Joplin attachment(s) that Folio does not import. The links stay in the note, but they open only where Joplin has those attachments.", "", wizard.resourceLinks.length)
                }
                C.ScrollView {
                    objectName: "importPreview"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: 6 * K.Units.gridUnit
                    contentWidth: availableWidth
                    Accessible.name: qsTr("Preview")
                    Loader {
                        width: parent.width
                        active: wizard.step === 2 && !!wizard.previewNote
                        sourceComponent: wizard.previewComponent
                    }
                }
                K.InlineMessage {
                    objectName: "importProblem"
                    Layout.fillWidth: true
                    visible: !!wizard.problem
                    type: K.MessageType.Error
                    text: wizard.problem
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: text
                }
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight
            C.Button {
                objectName: "importCancel"
                text: qsTr("Cancel")
                icon.name: "dialog-cancel"
                enabled: !wizard.busy
                onClicked: wizard.close()
            }
            C.Button {
                objectName: "importBack"
                visible: wizard.step > 0
                text: qsTr("Back")
                icon.name: "go-previous"
                enabled: !wizard.busy
                onClicked: wizard.back()
            }
            C.Button {
                objectName: "importNext"
                text: wizard.step < 2 ? qsTr("Next") : wizard.busy ? qsTr("Importing…") : qsTr("Import")
                icon.name: wizard.step < 2 ? "go-next" : "document-import"
                enabled: wizard.canGoOn
                onClicked: wizard.next()
            }
        }
    }
}
