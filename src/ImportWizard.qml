pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as C
import QtQuick.Layouts
import QtQuick.Dialogs as D
import org.kde.kirigami as K
import org.kde.kirigamiaddons.formcard as FormCard
import com.canpicasoft.folio.markdown
import "MarkdownSections.js" as MarkdownSections

// Imports a Markdown file (JOPL-0138) or a Word document (JOPL-0139) as a new note in three steps:
// choose the file and confirm its type, choose the notebook, then review the title and a preview.
// pandoc converts a Word document to Markdown, and the window stores its images as resources
// (JOPL-0179); without pandoc the wizard explains how to get it. The dialog only collects
// the choices; it asks for the note with importRequested, and the window saves it. Closing the
// dialog at any step creates nothing.
C.Dialog {
    id: wizard
    objectName: "importWizard"
    modal: true
    title: qsTr("Import a document")

    // The notebooks to choose from, in library tree order: {id, label, depth, path}. `path` is the
    // full path that the review step shows.
    property var notebooks: []
    // The notebook chosen when the wizard opens, such as the open notebook, or "".
    property string defaultNotebookId: ""
    // The window is saving the note. The wizard cannot change or close until the save ends.
    property bool busy: false
    // Why the last import failed, from the window.
    property string problem: ""
    // Draws the preview in the review step, such as a NoteSections that shows `previewNote`.
    property Component previewComponent: null
    // True for the moment Main.refreshIcons() clears icons, so they load again from a new theme.
    property bool refreshingIcons: false

    // 0: file, 1: notebook, 2: review.
    // The notebooks that the user collapsed in the notebook step, as {id: true}.
    property var collapsedNotebooks: ({})
    // The notebook step's filter text. A filter shows each match with its parent notebooks.
    readonly property string notebookFilter: notebookFilterField.text.trim().toLocaleLowerCase()
    // The rows the notebook step shows, in tree order: {id, label, depth, hasChildren, expanded}.
    readonly property var notebookRows: treeRows(notebooks, collapsedNotebooks, notebookFilter)

    property int step: 0
    // The chosen file as MarkdownFile.read() or WordFile.finished() gives it, or null.
    property var file: null
    property string notebookId: ""
    // Converts Word documents with pandoc.
    readonly property alias wordFile: wordFile
    readonly property bool fileReady: file?.type === "markdown" || file?.type === "word"
    readonly property int skippedImages: fileReady ? file.skippedImages ?? 0 : 0
    // The images that pandoc extracted from a Word document, as WordFile.finished() lists them.
    // The window stores each one as a resource when it imports the note (JOPL-0179).
    readonly property var images: fileReady ? file.images ?? [] : []
    readonly property var resourceLinks: fileReady ? MarkdownSections.resourceLinks(file.text) : []
    // The preview shows the extracted images from their temporary files.
    readonly property var previewNote: fileReady ? {body: images.length ? wordFile.linkImages(file.text, imageFiles()) : file.text, markup_language: 1} : null
    readonly property string chosenTitle: titleField.text.trim()
    readonly property bool canGoOn: !busy && (step === 0 ? fileReady : step === 1 ? notebooks.some(row => row.id === notebookId) : !!chosenTitle)

    readonly property var stepTitles: [qsTr("Choose the file"), qsTr("Choose the notebook"), qsTr("Review the note")]

    // `images` are the Word document's extracted images that `body` links, or [].
    signal importRequested(string notebookId, string title, string body, var images)

    // Maps each extracted image's link to its temporary file's URL.
    function imageFiles() {
        const files = {}
        for (const image of images)
            files[image.link] = String(image.url)
        return files
    }

    // A button's text with "&" accelerator marks removed, for its accessible name.
    function withoutMnemonic(text: string): string {
        return text.replace(/&(&?)/g, "$1")
    }

    // The text of a button with "&" accelerator marks only while the button is enabled. A Qt Quick
    // button registers its accelerator with the enabled state it has at that moment and does not
    // update it, so an accelerator registered while the button was disabled never works
    // (JOPL-0198). Changing the text registers it again.
    function accelerated(text: string, enabled: bool): string {
        return enabled ? text : withoutMnemonic(text)
    }

    function themedIcon(name: string): string {
        return refreshingIcons ? "" : name
    }

    // The rows of the notebook tree `rows` ({id, label, depth}, in tree order) that show: without
    // a filter, the rows outside collapsed notebooks; with one, each match and its parents.
    function treeRows(rows: var, collapsed: var, filter: string): var {
        const shown = []
        if (filter) {
            const keep = rows.map(() => false)
            const trail = []
            rows.forEach((row, index) => {
                trail.length = Math.min(trail.length, row.depth)
                trail.push(index)
                if (row.label.toLocaleLowerCase().includes(filter))
                    trail.forEach(kept => keep[kept] = true)
            })
            rows.forEach((row, index) => {
                if (keep[index])
                    shown.push(treeRow(rows, index, true))
            })
            return shown
        }
        let hiddenBelow = -1
        rows.forEach((row, index) => {
            if (hiddenBelow >= 0 && row.depth > hiddenBelow)
                return
            hiddenBelow = collapsed[row.id] ? row.depth : -1
            shown.push(treeRow(rows, index, !collapsed[row.id]))
        })
        return shown
    }

    function treeRow(rows: var, index: int, expanded: bool): var {
        const row = rows[index]
        const hasChildren = (rows[index + 1]?.depth ?? -1) > row.depth
        return {id: row.id, label: row.label, depth: row.depth, hasChildren: hasChildren, expanded: hasChildren && expanded}
    }

    // True when the notebook `id` is inside the notebook `ancestorId`.
    function insideNotebook(id: string, ancestorId: string): bool {
        const start = notebooks.findIndex(row => row.id === ancestorId)
        if (start < 0)
            return false
        for (let index = start + 1; index < notebooks.length && notebooks[index].depth > notebooks[start].depth; ++index) {
            if (notebooks[index].id === id)
                return true
        }
        return false
    }

    // Expands or collapses the notebook `id`. Collapsing the parent of the chosen notebook chooses
    // the parent, as a tree view moves its current item.
    function setNotebookExpanded(id: string, expanded: bool) {
        if (busy || notebookFilter)
            return
        const collapsed = Object.assign({}, collapsedNotebooks)
        if (expanded)
            delete collapsed[id]
        else
            collapsed[id] = true
        if (!expanded && insideNotebook(notebookId, id))
            notebookId = id
        collapsedNotebooks = collapsed
    }

    // Chooses the notebook `offset` rows away from the chosen one in the notebook step, within the
    // rows that show.
    function moveNotebook(offset: int) {
        if (busy || !notebookRows.length)
            return
        const index = notebookRows.findIndex(row => row.id === notebookId)
        const target = index < 0 ? 0 : Math.max(0, Math.min(notebookRows.length - 1, index + offset))
        notebookId = notebookRows[target].id
    }

    // Right (Left in a right-to-left layout) expands the chosen notebook or goes to its first
    // child; Left collapses it or goes to its parent.
    function treeKey(event: KeyEvent) {
        const index = notebookRows.findIndex(row => row.id === notebookId)
        const row = notebookRows[index]
        if (busy || !row)
            return
        event.accepted = true
        const inward = (event.key === Qt.Key_Right) !== (notebookList.effectiveLayoutDirection === Qt.RightToLeft)
        if (inward) {
            if (row.hasChildren && !row.expanded)
                setNotebookExpanded(row.id, true)
            else if ((notebookRows[index + 1]?.depth ?? -1) > row.depth)
                notebookId = notebookRows[index + 1].id
            return
        }
        if (row.expanded && !notebookFilter) {
            setNotebookExpanded(row.id, false)
            return
        }
        for (let parent = index - 1; parent >= 0; --parent) {
            if (notebookRows[parent].depth < row.depth) {
                notebookId = notebookRows[parent].id
                return
            }
        }
    }

    // Starts the wizard again at the first step with nothing chosen.
    function start() {
        wordFile.cancel()
        wordFile.refresh()
        step = 0
        file = null
        problem = ""
        titleField.text = ""
        notebookFilterField.text = ""
        collapsedNotebooks = {}
        notebookId = notebooks.some(notebook => notebook.id === defaultNotebookId) ? defaultNotebookId : (notebooks[0]?.id ?? "")
        open()
    }

    // Reads the file the file dialog returned, or starts to convert a Word document. A file Folio
    // cannot import shows why.
    function chooseFile(url) {
        if (busy)
            return
        problem = ""
        if (wordFile.accepts(url)) {
            file = null
            titleField.text = ""
            wordFile.convert(url)
            return
        }
        wordFile.cancel()
        showFile(MarkdownFile.read(url))
    }

    function showFile(result) {
        file = result
        titleField.text = fileReady ? MarkdownSections.importTitle(file.text, file.fileName) : ""
        // The control that had focus may now be hidden.
        if (step === 0 && opened)
            Qt.callLater(focusStep)
    }

    function next() {
        if (!canGoOn)
            return
        if (step < 2) {
            ++step
            return
        }
        problem = ""
        importRequested(notebookId, chosenTitle, file.text, images)
    }

    // The desktop style's title-bar close button calls reject(), which ignores closePolicy. Like
    // Escape and Cancel, it does nothing while the window saves the note (JOPL-0167).
    function reject() {
        if (!busy)
            done(C.Dialog.Rejected)
    }

    function back() {
        if (!busy && step > 0)
            --step
    }

    // Moves focus into the step that is showing.
    // The file step focuses the button of the placeholder or of the chosen file, or the action of
    // the file's problem.
    function focusStep() {
        if (step === 0 && file && !fileReady) {
            focusFileProblem()
            return
        }
        const target = step === 0 ? (fileReady ? changeButton : chooseButton) : step === 1 ? notebookList : titleField
        target.forceActiveFocus(Qt.TabFocusReason)
    }

    // Moves focus to the action of the file's problem. Its tool bar places the button when the
    // window draws the next frame, so this waits for that frame when the button does not show yet.
    function focusFileProblem() {
        const button = actionButton(fileProblem, chooseAnotherFile)
        if (button) {
            button.forceActiveFocus(Qt.TabFocusReason)
            return
        }
        const window = fileProblem.hostWindow
        if (!window || !fileProblem.visible)
            return
        const retry = () => {
            window.frameSwapped.disconnect(retry)
            if (step === 0 && file && !fileReady)
                actionButton(fileProblem, chooseAnotherFile)?.forceActiveFocus(Qt.TabFocusReason)
        }
        window.frameSwapped.connect(retry)
    }

    // The visible button that shows `action` inside `item`, or null.
    function actionButton(item: Item, action: K.Action): Item {
        for (const child of item.children) {
            if (child.visible && child.action === action)
                return child
            const found = actionButton(child, action)
            if (found)
                return found
        }
        return null
    }

    onStepChanged: Qt.callLater(focusStep)
    onOpened: focusStep()
    onClosed: wordFile.cancel()
    closePolicy: busy ? C.Popup.NoAutoClose : C.Popup.CloseOnEscape

    WordFile {
        id: wordFile
        onFinished: result => wizard.showFile(result)
    }

    // The desktop's file dialog. On KDE and in a sandbox it is the portal's native dialog.
    D.FileDialog {
        id: fileDialog
        objectName: "importFileDialog"
        title: wordFile.available ? qsTr("Choose a document to import") : qsTr("Choose a Markdown file to import")
        fileMode: D.FileDialog.OpenFile
        nameFilters: (wordFile.available ? [qsTr("Documents (*.md *.markdown *.mdown *.mkd *.mkdn *.mdwn *.mdtext *.mdtxt *.txt *.text *.docx)"), qsTr("Word documents (*.docx)")] : [])
            .concat([qsTr("Markdown files (*.md *.markdown *.mdown *.mkd *.mkdn *.mdwn *.mdtext *.mdtxt *.txt *.text)"), qsTr("All files (*)")])
        onAccepted: wizard.chooseFile(selectedFile)
        onRejected: wizard.focusStep()
    }

    // Enter activates Next or Import from anywhere in a step, as the default button of a KDE
    // assistant does. A focused button that handles Enter itself takes it first.
    contentItem: ColumnLayout {
        spacing: K.Units.largeSpacing
        Keys.onReturnPressed: wizard.next()
        Keys.onEnterPressed: wizard.next()

        K.Heading {
            objectName: "importStep"
            Layout.fillWidth: true
            level: 2
            wrapMode: Text.Wrap
            text: wizard.stepTitles[wizard.step]
            Accessible.role: Accessible.Heading
            Accessible.name: [qsTr("Step 1 of 3: Choose the file"), qsTr("Step 2 of 3: Choose the notebook"), qsTr("Step 3 of 3: Review the note")][wizard.step]
        }

        // Only the step that shows takes part in the layout, so the dialog fits that step.
        ColumnLayout {
            objectName: "importFileStep"
            visible: wizard.step === 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: K.Units.mediumSpacing
            K.InlineMessage {
                objectName: "importPandocHint"
                Layout.fillWidth: true
                visible: !wordFile.available
                type: K.MessageType.Information
                text: qsTr("To import Word documents, install pandoc with Discover or your distribution's package manager. The package is usually named “pandoc”. Then open this dialog again.")
            }
            // Before a file is chosen, the step explains what to do and offers the file dialog
            // (KDE HIG: simple by default).
            K.PlaceholderMessage {
                objectName: "importFilePlaceholder"
                Layout.fillWidth: true
                Layout.topMargin: K.Units.largeSpacing
                Layout.bottomMargin: K.Units.largeSpacing
                visible: !wizard.file && !wordFile.converting
                type: K.PlaceholderMessage.Type.Actionable
                icon.name: wizard.themedIcon("document-import")
                text: qsTr("No file chosen")
                explanation: wordFile.available ? qsTr("Folio imports a Markdown file or a Word document as a new note. The file stays as it is.") : qsTr("Folio imports a Markdown file as a new note. The file stays as it is.")
                // The step's own button rather than helpfulAction, so it keeps its name and takes
                // the step's focus.
                C.Button {
                    id: chooseButton
                    objectName: "importChooseFile"
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: K.Units.largeSpacing
                    text: wizard.accelerated(qsTr("Choose &File…"), enabled)
                    Accessible.name: wizard.withoutMnemonic(text)
                    icon.name: wizard.themedIcon("document-open")
                    Keys.onReturnPressed: clicked()
                    Keys.onEnterPressed: clicked()
                    enabled: !wizard.busy
                    onClicked: fileDialog.open()
                }
            }
            // The chosen file: its type icon, name, full path and size.
            FormCard.FormCard {
                objectName: "importFileSummary"
                Layout.fillWidth: true
                Layout.leftMargin: 0
                Layout.rightMargin: 0
                maximumWidth: width
                visible: wizard.fileReady
                FormCard.AbstractFormDelegate {
                    focusPolicy: Qt.NoFocus
                    hoverEnabled: false
                    background: null
                    Accessible.ignored: true
                    contentItem: RowLayout {
                        spacing: K.Units.largeSpacing
                        K.Icon {
                            objectName: "importFileIcon"
                            Layout.alignment: Qt.AlignTop
                            implicitWidth: K.Units.iconSizes.medium
                            implicitHeight: K.Units.iconSizes.medium
                            source: wizard.themedIcon(wizard.file?.type === "word" ? "application-vnd.openxmlformats-officedocument.wordprocessingml.document" : "text-markdown")
                            fallback: wizard.themedIcon("text-x-generic")
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            C.Label {
                                objectName: "importFileName"
                                Layout.fillWidth: true
                                elide: Text.ElideMiddle
                                textFormat: Text.PlainText
                                font.bold: true
                                text: wizard.file?.fileName ?? ""
                            }
                            C.Label {
                                id: filePath
                                objectName: "importFilePath"
                                Layout.fillWidth: true
                                elide: Text.ElideMiddle
                                textFormat: Text.PlainText
                                color: K.Theme.disabledTextColor
                                text: wizard.file?.path ?? ""
                                // The path is shortened in the middle, so hovering shows all of it.
                                HoverHandler { id: pathHover }
                                C.ToolTip.visible: pathHover.hovered && filePath.truncated
                                C.ToolTip.text: filePath.text
                                C.ToolTip.delay: K.Units.toolTipDelay
                            }
                            C.Label {
                                objectName: "importFileSize"
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                color: K.Theme.disabledTextColor
                                text: (wizard.file?.size ?? -1) >= 0 ? Qt.locale().formattedDataSize(wizard.file.size) : ""
                                visible: !!text
                            }
                        }
                        C.Button {
                            id: changeButton
                            objectName: "importChangeFile"
                            Layout.alignment: Qt.AlignVCenter
                            text: wizard.accelerated(qsTr("Choose &Another File…"), enabled)
                            Accessible.name: wizard.withoutMnemonic(text)
                            icon.name: wizard.themedIcon("document-open")
                            Keys.onReturnPressed: clicked()
                            Keys.onEnterPressed: clicked()
                            enabled: !wizard.busy
                            onClicked: fileDialog.open()
                        }
                    }
                }
            }
            K.InlineMessage {
                objectName: "importConverting"
                Layout.fillWidth: true
                visible: wordFile.converting
                type: K.MessageType.Information
                text: qsTr("Converting the Word document with pandoc…")
            }
            K.InlineMessage {
                objectName: "importDetectedType"
                Layout.fillWidth: true
                visible: wizard.fileReady
                type: K.MessageType.Positive
                text: wizard.file?.type === "word" ? qsTr("Folio converted the Word document to Markdown. Choose Next to import it.") : qsTr("Folio detected a Markdown document. Choose Next to import it as Markdown.")
            }
            // A file Folio cannot import says why, and offers the file dialog again (KDE HIG:
            // actionable errors).
            K.InlineMessage {
                id: fileProblem
                objectName: "importFileProblem"
                // The window, whose next frame places the action's button.
                readonly property var hostWindow: Window.window
                Layout.fillWidth: true
                visible: !!wizard.file && !wizard.fileReady
                type: K.MessageType.Error
                text: wizard.file?.reason ?? ""
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
                actions: [
                    K.Action {
                        id: chooseAnotherFile
                        objectName: "importChooseAnotherFile"
                        text: qsTr("Choose Another File…")
                        icon.name: wizard.themedIcon("document-open")
                        enabled: !wizard.busy
                        onTriggered: fileDialog.open()
                    }
                ]
            }
        }

        ColumnLayout {
            objectName: "importNotebookStep"
            visible: wizard.step === 1
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: K.Units.mediumSpacing
            C.Label {
                id: notebookLabel
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Choose the notebook for the new note.")
            }
            K.SearchField {
                id: notebookFilterField
                objectName: "importNotebookFilter"
                Layout.fillWidth: true
                enabled: !wizard.busy
                autoAccept: false
                placeholderText: qsTr("Filter notebooks…")
                Accessible.name: qsTr("Filter notebooks")
                KeyNavigation.down: notebookList
            }
            // A framed tree, as the view of a KDE dialog shows a folder tree.
            C.ScrollView {
                objectName: "importNotebookFrame"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 6 * K.Units.gridUnit
                K.StyleHints.showFramedBackground: true
                ListView {
                    id: notebookList
                    objectName: "importNotebookList"
                    clip: true
                    model: wizard.notebookRows
                    // The chosen notebook drives the current row. A new model, after an expand,
                    // a collapse or a filter, resets the current row, so the keys below move the
                    // choice instead of the list's own key navigation.
                    keyNavigationEnabled: false
                    activeFocusOnTab: true
                    Accessible.role: Accessible.List
                    Accessible.name: notebookLabel.text
                    function showChosen() {
                        currentIndex = wizard.notebookRows.findIndex(row => row.id === wizard.notebookId)
                    }
                    onModelChanged: showChosen()
                    Component.onCompleted: showChosen()
                    Connections {
                        target: wizard
                        function onNotebookIdChanged() {
                            notebookList.showChosen()
                        }
                    }
                    Keys.onReturnPressed: wizard.next()
                    Keys.onEnterPressed: wizard.next()
                    Keys.onLeftPressed: event => wizard.treeKey(event)
                    Keys.onRightPressed: event => wizard.treeKey(event)
                    Keys.onUpPressed: wizard.moveNotebook(-1)
                    Keys.onDownPressed: wizard.moveNotebook(1)
                    Keys.onPressed: event => {
                        if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                            event.accepted = true
                            wizard.moveNotebook(event.key === Qt.Key_Home ? -wizard.notebookRows.length : wizard.notebookRows.length)
                        }
                    }
                    delegate: C.ItemDelegate {
                        id: notebookRow
                        required property var modelData
                        required property int index
                        objectName: "importNotebook"
                        width: ListView.view.width
                        leftPadding: K.Units.smallSpacing + modelData.depth * K.Units.gridUnit
                        text: modelData.label
                        highlighted: modelData.id === wizard.notebookId
                        focusPolicy: Qt.NoFocus
                        enabled: !wizard.busy
                        Accessible.role: Accessible.ListItem
                        Accessible.name: text
                        Accessible.selected: highlighted
                        Accessible.description: !modelData.hasChildren ? "" : modelData.expanded ? qsTr("Expanded") : qsTr("Collapsed")
                        onClicked: wizard.notebookId = modelData.id
                        contentItem: RowLayout {
                            spacing: K.Units.smallSpacing
                            // Expands or collapses a notebook with children. A filter keeps every
                            // match's parents open.
                            K.Icon {
                                objectName: "importNotebookExpander"
                                implicitWidth: K.Units.iconSizes.small
                                implicitHeight: K.Units.iconSizes.small
                                opacity: notebookRow.modelData.hasChildren ? (wizard.notebookFilter ? 0.4 : 1) : 0
                                source: wizard.themedIcon(notebookRow.modelData.expanded ? "go-down-symbolic"
                                    : notebookRow.mirrored ? "go-previous-symbolic" : "go-next-symbolic")
                                TapHandler {
                                    enabled: notebookRow.modelData.hasChildren && !wizard.notebookFilter
                                    onTapped: wizard.setNotebookExpanded(notebookRow.modelData.id, !notebookRow.modelData.expanded)
                                }
                            }
                            K.Icon {
                                implicitWidth: K.Units.iconSizes.smallMedium
                                implicitHeight: K.Units.iconSizes.smallMedium
                                source: wizard.themedIcon(notebookRow.modelData.expanded ? "folder-open" : "folder")
                            }
                            C.Label {
                                Layout.fillWidth: true
                                text: notebookRow.text
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                color: notebookRow.highlighted ? K.Theme.highlightedTextColor : K.Theme.textColor
                            }
                        }
                    }

                    K.PlaceholderMessage {
                        objectName: "importNotebookPlaceholder"
                        anchors.centerIn: parent
                        width: parent.width - 2 * K.Units.largeSpacing
                        visible: notebookList.count === 0
                        icon.name: wizard.themedIcon(wizard.notebookFilter ? "edit-none" : "folder")
                        text: wizard.notebookFilter ? qsTr("No notebook matches the filter") : qsTr("No notebooks")
                        explanation: wizard.notebookFilter ? qsTr("Check the spelling, or clear the filter to see every notebook.")
                            : qsTr("Create a notebook in the library first, then import the file into it.")
                    }
                }
            }
        }

        ColumnLayout {
            objectName: "importReviewStep"
            visible: wizard.step === 2
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: K.Units.mediumSpacing
            // The new note's title and its notebook, as labelled form rows.
            K.FormLayout {
                objectName: "importReviewForm"
                Layout.fillWidth: true
                C.TextField {
                    id: titleField
                    objectName: "importTitle"
                    Layout.fillWidth: true
                    K.FormData.label: qsTr("Title:")
                    enabled: !wizard.busy
                    placeholderText: qsTr("Add a title to import")
                    Accessible.name: qsTr("Title")
                    onAccepted: wizard.next()
                }
                RowLayout {
                    Layout.fillWidth: true
                    K.FormData.label: qsTr("Destination:")
                    spacing: K.Units.smallSpacing
                    K.Icon {
                        Layout.alignment: Qt.AlignTop
                        implicitWidth: K.Units.iconSizes.small
                        implicitHeight: K.Units.iconSizes.small
                        source: wizard.themedIcon("folder")
                    }
                    // The notebook's full path, so a nested notebook is not ambiguous.
                    C.Label {
                        objectName: "importDestination"
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: wizard.notebooks.find(notebook => notebook.id === wizard.notebookId)?.path ?? ""
                        Accessible.name: qsTr("Destination: %1").arg(text)
                    }
                }
            }
            K.InlineMessage {
                objectName: "importResourceWarning"
                Layout.fillWidth: true
                visible: wizard.resourceLinks.length > 0
                type: K.MessageType.Warning
                text: qsTr("This file links %n Joplin attachment(s) that Folio does not import. The links stay in the note, but they open only where Joplin has those attachments.", "", wizard.resourceLinks.length)
            }
            K.InlineMessage {
                objectName: "importImageWarning"
                Layout.fillWidth: true
                visible: wizard.skippedImages > 0
                type: K.MessageType.Warning
                text: qsTr("Folio skipped %n image(s) in this Word document because they are not image files that it can attach.", "", wizard.skippedImages)
            }
            K.Heading {
                objectName: "importPreviewHeading"
                Layout.fillWidth: true
                level: 4
                text: qsTr("Preview")
                Accessible.role: Accessible.Heading
            }
            // A framed View surface, so the note's own headings read as the note and not as the
            // dialog's.
            C.ScrollView {
                objectName: "importPreview"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 6 * K.Units.gridUnit
                contentWidth: availableWidth
                K.StyleHints.showFramedBackground: true
                Accessible.name: qsTr("Preview")
                // Keeps the note's text off the frame.
                Item {
                    width: parent.width
                    implicitHeight: previewLoader.implicitHeight + 2 * K.Units.largeSpacing
                    Loader {
                        id: previewLoader
                        x: K.Units.largeSpacing
                        y: K.Units.largeSpacing
                        width: parent.width - 2 * K.Units.largeSpacing
                        active: wizard.step === 2 && !!wizard.previewNote
                        sourceComponent: wizard.previewComponent
                    }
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

    // The assistant footer of KDE (KAssistantDialog, Plasma Welcome): Back stays at the left on
    // every step, the step indicator in the middle, and Cancel and the default Next or Import at
    // the right.
    footer: ColumnLayout {
        spacing: 0

        K.Separator {
            Layout.fillWidth: true
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: K.Units.largeSpacing
            spacing: K.Units.mediumSpacing

            C.Button {
                objectName: "importBack"
                text: wizard.accelerated(qsTr("&Back"), enabled)
                Accessible.name: wizard.withoutMnemonic(text)
                icon.name: wizard.themedIcon("go-previous")
                enabled: !wizard.busy && wizard.step > 0
                onClicked: wizard.back()
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()
            }

            Item {
                Layout.fillWidth: true
                implicitHeight: indicator.implicitHeight

                C.PageIndicator {
                    id: indicator
                    objectName: "importStepIndicator"
                    anchors.centerIn: parent
                    count: wizard.stepTitles.length
                    currentIndex: wizard.step
                    interactive: false
                    Accessible.role: Accessible.Indicator
                    Accessible.name: qsTr("Step %1 of %2").arg(wizard.step + 1).arg(count)
                }
            }

            C.BusyIndicator {
                objectName: "importBusy"
                visible: wizard.busy
                running: wizard.busy
                Layout.preferredWidth: K.Units.iconSizes.smallMedium
                Layout.preferredHeight: K.Units.iconSizes.smallMedium
                Accessible.name: qsTr("Importing the note")
            }

            C.Button {
                objectName: "importCancel"
                text: wizard.accelerated(qsTr("&Cancel"), enabled)
                Accessible.name: wizard.withoutMnemonic(text)
                icon.name: wizard.themedIcon("dialog-cancel")
                enabled: !wizard.busy
                onClicked: wizard.close()
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()
            }

            C.Button {
                objectName: "importNext"
                text: wizard.accelerated(wizard.step < 2 ? qsTr("&Next") : wizard.busy ? qsTr("Importing…") : qsTr("&Import"), enabled)
                Accessible.name: wizard.withoutMnemonic(text)
                icon.name: wizard.themedIcon(wizard.step < 2 ? "go-next" : "dialog-ok-apply")
                highlighted: true
                enabled: wizard.canGoOn
                onClicked: wizard.next()
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()
            }
        }
    }
}
