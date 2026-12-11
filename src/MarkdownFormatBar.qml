pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as C
import QtQuick.Layouts
import org.kde.kirigami as K

// The formatting commands of a MarkdownEditor (JOPL-0046): headings, bold, italic, inline code,
// links, bulleted, numbered and task lists, and code blocks. Each button shows whether the selection
// has its format. The shortcuts work while the editor or the bar has the focus. When one row is too
// narrow, the last formatting buttons move into an overflow menu, attach first; the controls wrap
// to more rows only when even that does not fit. The last button switches the editor to raw
// Markdown and back (issue #44); raw Markdown takes no formatting commands. The attach button works
// in both modes.
Item {
    id: bar
    required property MarkdownEditor editor
    // The link picker's note search (JOPL-0189). While searchesNotes is true the picker shows a note
    // search: the owner answers its noteQuery with noteMatches, the matching notes as {id, title,
    // path}, best first, as the main search lists them. Otherwise the picker takes link targets only.
    property bool searchesNotes: false
    readonly property string noteQuery: bar.searchesNotes && linkDialog.visible ? noteSearchField.text.trim() : ""
    property var noteMatches: []
    // The user asked to attach files at the caret. The owner asks for the files and stores them.
    signal attachRequested()
    // Main clears icon names for a moment to reload them after a theme change.
    property bool hideIcons: false
    // The font of secondary text, such as note paths in the link picker. Main gives the small font
    // at the chosen text size (issue #71).
    property font smallFont: K.Theme.smallFont
    // A menu or dialog of the bar is open, so Escape belongs to it.
    readonly property bool popupOpen: headingMenu.visible || overflowMenu.visible || linkDialog.visible || tableMenu.visible
    // The first control, for keyboard navigation into the bar, and the height of one row of controls.
    readonly property Item firstControl: headingButton
    readonly property real rowHeight: headingButton.implicitHeight

    readonly property var current: bar.editor.selectionFormat
    // Raw Markdown has no formatting commands; the selection format is empty there.
    readonly property bool richCommands: !bar.editor.rawMode
    readonly property bool inlineAllowed: bar.richCommands && !bar.current.codeBlock && !bar.current.source
    readonly property bool blockAllowed: bar.richCommands && !bar.current.source && !bar.current.table
    readonly property bool commandsEnabled: bar.enabled && bar.editor.enabled
        && (bar.within(bar.Window.activeFocusItem, bar) || bar.within(bar.Window.activeFocusItem, bar.editor))

    implicitWidth: headingButton.implicitWidth
    implicitHeight: controls.implicitHeight
    Accessible.role: Accessible.ToolBar
    Accessible.name: qsTr("Formatting")

    // Whether the item is the ancestor or inside it.
    function within(item: Item, ancestor: Item): bool {
        for (let parent = item; parent; parent = parent.parent) {
            if (parent === ancestor)
                return true
        }
        return false
    }

    function iconFor(name: string): string {
        return bar.hideIcons ? "" : name
    }
    function withShortcut(label: string, shortcut: Shortcut): string {
        return shortcut?.nativeText ? qsTr("%1 (%2)").arg(label).arg(shortcut.nativeText) : label
    }
    function headingName(level: int): string {
        return level > 0 ? qsTr("Heading %1").arg(level) : qsTr("Normal text")
    }
    // The buttons that can move into the overflow menu, in the order they show. The last ones move first.
    readonly property var collapsible: [boldButton, italicButton, codeButton, linkButton, bulletButton,
        orderedButton, taskButton, codeBlockButton, tableButton, attachButton]
    // How many collapsible buttons show in the row: all of them when one row holds every control,
    // otherwise as many as fit next to the overflow button.
    readonly property int shownCount: {
        const gap = controls.spacing
        const fixed = headingButton.implicitWidth + gap + separator.width + gap + modeButton.implicitWidth
        const widths = bar.collapsible.map(button => gap + button.implicitWidth)
        if (widths.reduce((sum, width) => sum + width, fixed) <= bar.width)
            return widths.length
        let used = fixed + gap + overflowButton.implicitWidth
        let count = 0
        for (; count < widths.length && used + widths[count] <= bar.width; ++count)
            used += widths[count]
        return count
    }
    readonly property var overflowed: bar.collapsible.slice(bar.shownCount)
    // The mode button shows its label while every control fits in one row with it. A narrow bar
    // keeps the format buttons in the row and shows the mode as its icon and tooltip.
    readonly property bool modeLabelShown: {
        const gap = controls.spacing
        const all = bar.collapsible.reduce((sum, button) => sum + gap + button.implicitWidth,
            headingButton.implicitWidth + gap + separator.width + gap + modeProbe.implicitWidth)
        return all <= bar.width
    }

    // Outside a table, inserts one with a header row, two body rows and three columns. In a table,
    // opens the table menu under the table button, or under the overflow button when the table
    // button is in the overflow menu.
    function tableCommand() {
        if (!bar.current.table) {
            bar.editor.insertTable(2, 3)
            return
        }
        tableMenu.cells = bar.editor.tableAt()
        const anchor = tableButton.visible ? tableButton : overflowButton
        tableMenu.popup(anchor, 0, anchor.height)
    }

    function openLinkDialog() {
        linkField.text = bar.current.link ?? ""
        noteSearchField.text = ""
        linkDialog.hadLink = !!linkField.text
        linkDialog.open()
    }

    // The shortcut for one heading level; a Shortcut needs an item in the window.
    component HeadingShortcut: Item {
        id: headingShortcutItem
        required property int index
        readonly property Shortcut shortcut: headingShortcut
        Shortcut {
            id: headingShortcut
            sequence: "Ctrl+" + headingShortcutItem.index
            enabled: bar.commandsEnabled && headingButton.enabled
            onActivated: bar.editor.setHeading(headingShortcutItem.index)
        }
    }

    // Why a format cannot apply at the selection now, or "" when the bar has no reason to give.
    function unavailableReason(blockFormat: bool, boldFormat: bool): string {
        if (!bar.richCommands)
            return ""
        if (bar.current.source)
            return qsTr("Not available in text shown as its source")
        if (bar.current.codeBlock)
            return qsTr("Not available in a code block")
        if (blockFormat && bar.current.table)
            return qsTr("Not available in a table")
        if (boldFormat && bar.current.heading)
            return qsTr("Headings are already bold")
        return ""
    }

    component FormatButton: C.ToolButton {
        id: button
        property Shortcut shortcut: null
        property string iconName
        property bool active: false
        // A command, such as attach, rather than a format of the selection.
        property bool command: false
        // Why the button is disabled, shown on hover. A disabled button gets no hover, but its
        // handler does.
        property string reason
        readonly property string shownReason: button.enabled ? "" : button.reason
        visible: bar.overflowed.indexOf(button) < 0
        display: C.AbstractButton.IconOnly
        focusPolicy: Qt.StrongFocus
        icon.name: bar.iconFor(button.iconName)
        checked: button.active
        Accessible.checkable: !button.command
        Accessible.checked: button.active
        Accessible.description: button.shownReason
        HoverHandler { id: reasonHover }
        C.ToolTip.text: button.shownReason ? qsTr("%1: %2").arg(button.text).arg(button.shownReason)
                                           : bar.withShortcut(button.text, button.shortcut)
        C.ToolTip.visible: button.shownReason ? reasonHover.hovered : button.hovered || button.visualFocus
        C.ToolTip.delay: K.Units.toolTipDelay
    }

    // The controls, which wrap to more rows when the bar is narrow.
    Flow {
        id: controls
        width: bar.width
        spacing: K.Units.smallSpacing
        C.ToolButton {
            id: headingButton
            objectName: "formatHeading"
            text: bar.headingName(bar.current.heading ?? 0)
            focusPolicy: Qt.StrongFocus
            enabled: bar.blockAllowed && !bar.current.codeBlock
            checked: (bar.current.heading ?? 0) > 0
            Accessible.name: qsTr("Heading: %1").arg(text)
            // A down arrow says that the button opens a menu of paragraph styles. The KDE style
            // draws its own arrow for a ButtonMenu role, so the role stays a button.
            rightPadding: (mirrored ? leftInset : rightInset) + K.Units.smallSpacing + headingArrow.width + K.Units.smallSpacing
            indicator: K.Icon {
                id: headingArrow
                objectName: "formatHeadingArrow"
                x: headingButton.mirrored ? K.Units.smallSpacing : headingButton.width - width - K.Units.smallSpacing
                y: (headingButton.height - height) / 2
                width: K.Units.iconSizes.small
                height: width
                source: bar.iconFor("go-down-symbolic")
                color: headingButton.palette.buttonText
                isMask: true
            }
            // The label keeps the width of the longest name, so the other buttons do not move.
            implicitWidth: Math.max(implicitContentWidth, headingMetrics.advanceWidth) + leftPadding + rightPadding
            TextMetrics {
                id: headingMetrics
                font: headingButton.font
                text: bar.headingName(0).length > bar.headingName(6).length ? bar.headingName(0) : bar.headingName(6)
            }
            C.ToolTip.text: qsTr("Paragraph style")
            C.ToolTip.visible: headingButton.hovered || headingButton.visualFocus
            C.ToolTip.delay: K.Units.toolTipDelay
            onClicked: headingMenu.popup(headingButton, 0, headingButton.height)
        }
        C.Menu {
            id: headingMenu
            objectName: "formatHeadingMenu"
            onClosed: {
                if (!bar.editor.activeFocus)
                    headingButton.forceActiveFocus()
            }
            Repeater {
                model: 7
                C.MenuItem {
                    required property int index
                    objectName: "formatHeading" + index
                    text: bar.withShortcut(bar.headingName(index), headingShortcuts.count > index ? (headingShortcuts.itemAt(index) as HeadingShortcut)?.shortcut ?? null : null)
                    checkable: true
                    checked: (bar.current.heading ?? 0) === index
                    onTriggered: bar.editor.setHeading(index)
                }
            }
        }

        FormatButton {
            id: boldButton
            objectName: "formatBold"
            text: qsTr("Bold")
            iconName: "format-text-bold"
            shortcut: boldShortcut
            active: !!bar.current.bold
            enabled: bar.inlineAllowed && !bar.current.heading
            reason: bar.unavailableReason(false, true)
            onClicked: bar.editor.toggleFormat("bold", qsTr("bold text"))
        }
        FormatButton {
            id: italicButton
            objectName: "formatItalic"
            text: qsTr("Italic")
            iconName: "format-text-italic"
            shortcut: italicShortcut
            active: !!bar.current.italic
            enabled: bar.inlineAllowed
            reason: bar.unavailableReason(false, false)
            onClicked: bar.editor.toggleFormat("italic", qsTr("italic text"))
        }
        FormatButton {
            id: codeButton
            objectName: "formatCode"
            text: qsTr("Inline code")
            iconName: "format-text-code"
            shortcut: codeShortcut
            active: !!bar.current.code
            enabled: bar.inlineAllowed
            reason: bar.unavailableReason(false, false)
            onClicked: bar.editor.toggleFormat("code", qsTr("code"))
        }
        FormatButton {
            id: linkButton
            objectName: "formatLink"
            text: qsTr("Link…")
            iconName: "insert-link"
            shortcut: linkShortcut
            active: !!bar.current.link
            enabled: bar.inlineAllowed
            reason: bar.unavailableReason(false, false)
            onClicked: bar.openLinkDialog()
        }
        FormatButton {
            id: bulletButton
            objectName: "formatBulletList"
            text: qsTr("Bulleted list")
            iconName: "format-list-unordered"
            shortcut: bulletShortcut
            active: bar.current.list === "bullet" && !bar.current.task
            enabled: bar.blockAllowed && !bar.current.codeBlock
            reason: bar.unavailableReason(true, false)
            onClicked: bar.editor.toggleList("bullet")
        }
        FormatButton {
            id: orderedButton
            objectName: "formatOrderedList"
            text: qsTr("Numbered list")
            iconName: "format-list-ordered"
            shortcut: orderedShortcut
            active: bar.current.list === "ordered"
            enabled: bar.blockAllowed && !bar.current.codeBlock
            reason: bar.unavailableReason(true, false)
            onClicked: bar.editor.toggleList("ordered")
        }
        FormatButton {
            id: taskButton
            objectName: "formatTaskList"
            text: qsTr("Checklist")
            iconName: "checkbox"
            shortcut: taskShortcut
            active: !!bar.current.task
            enabled: bar.blockAllowed && !bar.current.codeBlock
            reason: bar.unavailableReason(true, false)
            onClicked: bar.editor.toggleList("task")
        }
        FormatButton {
            id: codeBlockButton
            objectName: "formatCodeBlock"
            text: qsTr("Code block")
            iconName: "code-context"
            shortcut: codeBlockShortcut
            active: !!bar.current.codeBlock
            enabled: bar.blockAllowed
            reason: bar.unavailableReason(true, false)
            onClicked: bar.editor.toggleCodeBlock()
        }
        FormatButton {
            id: tableButton
            objectName: "formatTable"
            text: bar.current.table ? qsTr("Table…") : qsTr("Insert table")
            iconName: "insert-table"
            active: !!bar.current.table
            // A table goes at the top level: not in a table, a code block or a quote.
            enabled: bar.richCommands && !bar.current.source && !bar.current.codeBlock
                && (!!bar.current.table || !bar.current.quote)
            onClicked: bar.tableCommand()
        }
        // The rows, columns and alignment of the table at the selection.
        C.Menu {
            id: tableMenu
            objectName: "formatTableMenu"
            // The cells at the selection when the menu opened; see MarkdownEditor.tableAt().
            property var cells: ({})
            readonly property bool severalRows: (tableMenu.cells.lastRow ?? 0) > (tableMenu.cells.firstRow ?? 0)
            readonly property bool severalColumns: (tableMenu.cells.lastColumn ?? 0) > (tableMenu.cells.firstColumn ?? 0)
            onClosed: {
                if (!bar.editor.activeFocus)
                    (tableButton.visible ? tableButton : overflowButton).forceActiveFocus()
            }
            C.MenuItem {
                objectName: "formatTableRowAbove"
                text: qsTr("Insert row above")
                // The header row stays the first row.
                enabled: (tableMenu.cells.firstRow ?? 0) > 0
                onTriggered: bar.editor.editTable("rowAbove")
            }
            C.MenuItem {
                objectName: "formatTableRowBelow"
                text: qsTr("Insert row below")
                onTriggered: bar.editor.editTable("rowBelow")
            }
            C.MenuItem {
                objectName: "formatTableColumnBefore"
                text: qsTr("Insert column before")
                onTriggered: bar.editor.editTable("columnBefore")
            }
            C.MenuItem {
                objectName: "formatTableColumnAfter"
                text: qsTr("Insert column after")
                onTriggered: bar.editor.editTable("columnAfter")
            }
            C.MenuSeparator {}
            Repeater {
                model: [
                    {action: "alignDefault", name: "", text: qsTr("Default alignment")},
                    {action: "alignLeft", name: "left", text: qsTr("Align left")},
                    {action: "alignCenter", name: "center", text: qsTr("Align center")},
                    {action: "alignRight", name: "right", text: qsTr("Align right")}
                ]
                C.MenuItem {
                    id: alignItem
                    required property var modelData
                    objectName: "formatTable" + modelData.action.charAt(0).toUpperCase() + modelData.action.slice(1)
                    text: modelData.text
                    checkable: true
                    checked: tableMenu.cells.alignment === modelData.name
                    onTriggered: {
                        bar.editor.editTable(alignItem.modelData.action)
                        alignItem.checked = Qt.binding(() => tableMenu.cells.alignment === alignItem.modelData.name)
                    }
                }
            }
            C.MenuSeparator {}
            C.MenuItem {
                objectName: "formatTableRemoveRows"
                text: tableMenu.severalRows ? qsTr("Delete rows") : qsTr("Delete row")
                onTriggered: bar.editor.editTable("removeRows")
            }
            C.MenuItem {
                objectName: "formatTableRemoveColumns"
                text: tableMenu.severalColumns ? qsTr("Delete columns") : qsTr("Delete column")
                onTriggered: bar.editor.editTable("removeColumns")
            }
            C.MenuItem {
                objectName: "formatTableRemove"
                text: qsTr("Delete table")
                onTriggered: bar.editor.editTable("removeTable")
            }
        }
        FormatButton {
            id: attachButton
            objectName: "formatAttach"
            text: qsTr("Attach files…")
            iconName: "mail-attachment"
            command: true
            enabled: bar.enabled && bar.editor.enabled && !bar.editor.loading
            onClicked: bar.attachRequested()
        }
        // Shows the buttons that do not fit in the row.
        C.ToolButton {
            id: overflowButton
            objectName: "formatOverflow"
            text: qsTr("More formatting")
            display: C.AbstractButton.IconOnly
            icon.name: bar.iconFor("overflow-menu")
            focusPolicy: Qt.StrongFocus
            visible: bar.overflowed.length > 0
            Accessible.name: text
            C.ToolTip.text: text
            C.ToolTip.visible: overflowButton.hovered || overflowButton.visualFocus
            C.ToolTip.delay: K.Units.toolTipDelay
            onClicked: overflowMenu.popup(overflowButton, 0, overflowButton.height)
        }
        C.Menu {
            id: overflowMenu
            objectName: "formatOverflowMenu"
            onClosed: {
                if (!bar.editor.activeFocus)
                    overflowButton.forceActiveFocus()
            }
            Repeater {
                model: bar.overflowed
                C.MenuItem {
                    id: overflowItem
                    required property FormatButton modelData
                    objectName: modelData.objectName + "Item"
                    text: bar.withShortcut(modelData.text, modelData.shortcut)
                    icon.name: modelData.icon.name
                    enabled: modelData.enabled
                    checkable: !modelData.command
                    checked: modelData.active
                    onTriggered: {
                        overflowItem.modelData.clicked()
                        // A checkable item toggles itself; the button's state stays the truth.
                        overflowItem.checked = Qt.binding(() => overflowItem.modelData.active)
                    }
                }
            }
        }
        K.Separator {
            id: separator
            height: headingButton.implicitHeight
            width: 1
        }
        FormatButton {
            id: modeButton
            objectName: "markdownModeButton"
            text: qsTr("Markdown source")
            iconName: "text-markdown"
            // A labeled toggle: it names the editor's mode, so the row needs no caption.
            display: bar.modeLabelShown ? C.AbstractButton.TextBesideIcon : C.AbstractButton.IconOnly
            shortcut: modeShortcut
            active: bar.editor.rawMode
            enabled: bar.editor.canToggleMode
            onClicked: bar.editor.toggleMode()
        }
    }

    // Measures the labeled mode button, so the row can choose the label without a binding loop.
    C.ToolButton {
        id: modeProbe
        visible: false
        display: C.AbstractButton.TextBesideIcon
        text: modeButton.text
        icon.name: modeButton.icon.name
        font: modeButton.font
    }
    // Ctrl+1 to Ctrl+6 make headings; Ctrl+0 makes normal text.
    Repeater {
        id: headingShortcuts
        model: 7
        HeadingShortcut {}
    }
    Shortcut {
        id: boldShortcut
        sequence: StandardKey.Bold
        enabled: bar.commandsEnabled && bar.inlineAllowed && !bar.current.heading
        onActivated: bar.editor.toggleFormat("bold", qsTr("bold text"))
    }
    Shortcut {
        id: italicShortcut
        sequence: StandardKey.Italic
        enabled: bar.commandsEnabled && bar.inlineAllowed
        onActivated: bar.editor.toggleFormat("italic", qsTr("italic text"))
    }
    Shortcut {
        id: codeShortcut
        sequence: "Ctrl+`"
        enabled: bar.commandsEnabled && bar.inlineAllowed
        onActivated: bar.editor.toggleFormat("code", qsTr("code"))
    }
    Shortcut {
        id: linkShortcut
        sequence: "Ctrl+K"
        enabled: bar.commandsEnabled && bar.inlineAllowed
        onActivated: bar.openLinkDialog()
    }
    Shortcut {
        id: bulletShortcut
        sequence: "Ctrl+Shift+8"
        enabled: bar.commandsEnabled && bar.blockAllowed && !bar.current.codeBlock
        onActivated: bar.editor.toggleList("bullet")
    }
    Shortcut {
        id: orderedShortcut
        sequence: "Ctrl+Shift+7"
        enabled: bar.commandsEnabled && bar.blockAllowed && !bar.current.codeBlock
        onActivated: bar.editor.toggleList("ordered")
    }
    Shortcut {
        id: taskShortcut
        sequence: "Ctrl+Shift+9"
        enabled: bar.commandsEnabled && bar.blockAllowed && !bar.current.codeBlock
        onActivated: bar.editor.toggleList("task")
    }
    Shortcut {
        id: modeShortcut
        objectName: "markdownModeShortcut"
        sequence: "Ctrl+Shift+M"
        enabled: bar.commandsEnabled && bar.editor.canToggleMode
        onActivated: bar.editor.toggleMode()
    }
    Shortcut {
        id: codeBlockShortcut
        sequence: "Ctrl+Shift+C"
        enabled: bar.commandsEnabled && bar.blockAllowed
        onActivated: bar.editor.toggleCodeBlock()
    }

    // Asks for the link target. An empty target removes the link.
    C.Dialog {
        id: linkDialog
        objectName: "linkDialog"
        property bool hadLink: false
        property NoteDragSource noteDragSource: null
        parent: C.Overlay.overlay
        // Centred in the window. Anchors do not apply inside a Flow.
        x: Math.round(((parent?.width ?? 0) - width) / 2)
        y: Math.round(((parent?.height ?? 0) - height) / 2)
        width: Math.min(K.Units.gridUnit * 25, (parent?.width ?? 0) - 2 * K.Units.largeSpacing)
        // Qt blocks drag events behind modal popups. Let a picker result reach the editor
        // while its drag is active and keep the backdrop dimmed.
        modal: !linkDialog.noteDragSource?.dragging
        dim: true
        title: linkDialog.hadLink ? qsTr("Edit link") : qsTr("Add link")
        closePolicy: C.Popup.CloseOnEscape
        function apply(href: string) {
            linkDialog.close()
            bar.editor.setLink(href)
        }
        // The notes that match the note search, at most 50.
        readonly property var noteMatches: bar.noteQuery ? (bar.noteMatches ?? []).slice(0, 50) : []
        readonly property var selectedNote: linkDialog.noteMatches[noteResults.currentIndex] ?? null
        function linkNote(note: var) {
            if (!note)
                return
            linkDialog.close()
            bar.editor.linkNote(note.id, note.title)
        }
        function moveNoteSelection(step: int) {
            const count = linkDialog.noteMatches.length
            if (count)
                noteResults.currentIndex = Math.max(0, Math.min(count - 1, noteResults.currentIndex + step))
        }
        contentItem: ColumnLayout {
            spacing: K.Units.mediumSpacing
            C.Label {
                id: linkLabel
                text: qsTr("Link target")
            }
            C.TextField {
                id: linkField
                objectName: "linkTarget"
                Layout.fillWidth: true
                placeholderText: "https://"
                inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase
                Accessible.name: linkLabel.text
                onAccepted: linkDialog.apply(linkField.text)
            }
            // Finds a note to link by its title or text, with the main search's matching. Up and Down
            // choose a result while the focus stays here; Enter links it. A result can also be
            // clicked or dragged into the text.
            C.Label {
                id: noteSearchLabel
                visible: bar.searchesNotes
                text: qsTr("Link to a note")
            }
            C.TextField {
                id: noteSearchField
                objectName: "linkNoteSearch"
                visible: bar.searchesNotes
                Layout.fillWidth: true
                placeholderText: qsTr("Search notes")
                Accessible.name: noteSearchLabel.text
                Accessible.description: linkDialog.selectedNote
                    ? [linkDialog.selectedNote.title || qsTr("Untitled note"), linkDialog.selectedNote.path,
                       qsTr("%1 of %2").arg(noteResults.currentIndex + 1).arg(linkDialog.noteMatches.length)]
                        .filter(part => !!part).join(", ")
                    : noteSearchField.text.trim() ? qsTr("No notes found") : ""
                onTextChanged: noteResults.currentIndex = 0
                Keys.onUpPressed: linkDialog.moveNoteSelection(-1)
                Keys.onDownPressed: linkDialog.moveNoteSelection(1)
                onAccepted: linkDialog.linkNote(linkDialog.selectedNote)
            }
            ListView {
                id: noteResults
                objectName: "linkNoteResults"
                visible: noteResults.count > 0
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(noteResults.contentHeight, K.Units.gridUnit * 10)
                clip: true
                // A mouse drag on a result drags the note; the wheel and the scroll bar scroll.
                acceptedButtons: Qt.NoButton
                model: linkDialog.noteMatches
                // The search field keeps the focus and describes the chosen result.
                Accessible.ignored: true
                C.ScrollBar.vertical: C.ScrollBar {}
                delegate: C.ItemDelegate {
                    id: noteResult
                    objectName: "linkNoteResult"
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    text: noteResult.modelData.title || qsTr("Untitled note")
                    highlighted: noteResult.ListView.isCurrentItem
                    focusPolicy: Qt.NoFocus
                    onClicked: linkDialog.linkNote(noteResult.modelData)
                    contentItem: ColumnLayout {
                        spacing: 0
                        C.Label {
                            Layout.fillWidth: true
                            text: noteResult.text
                            elide: Text.ElideRight
                            color: noteResult.highlighted ? K.Theme.highlightedTextColor : K.Theme.textColor
                        }
                        C.Label {
                            Layout.fillWidth: true
                            visible: !!noteResult.modelData.path
                            text: noteResult.modelData.path ?? ""
                            elide: Text.ElideMiddle
                            font: bar.smallFont
                            color: noteResult.highlighted ? K.Theme.highlightedTextColor : K.Theme.disabledTextColor
                        }
                    }
                    // Drag the result into the text to link it there. It sits under the result, so
                    // the result takes presses and clicks first.
                    NoteDragSource {
                        id: linkNoteDrag
                        objectName: "linkNoteDrag"
                        anchors.fill: parent
                        z: -1
                        noteId: noteResult.modelData.id
                        noteTitle: noteResult.modelData.title ?? ""
                        onDraggingChanged: {
                            if (linkNoteDrag.dragging)
                                linkDialog.noteDragSource = linkNoteDrag
                        }
                    }
                }
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                C.Button {
                    objectName: "removeLink"
                    visible: linkDialog.hadLink
                    text: qsTr("Remove link")
                    icon.name: bar.iconFor("remove-link")
                    onClicked: linkDialog.apply("")
                }
                C.Button {
                    text: qsTr("Cancel")
                    onClicked: linkDialog.close()
                }
                C.Button {
                    objectName: "applyLink"
                    text: linkDialog.hadLink ? qsTr("Change link") : qsTr("Add link")
                    enabled: !!linkField.text.trim()
                    onClicked: linkDialog.apply(linkField.text)
                }
            }
        }
        onOpened: linkField.forceActiveFocus()
        onClosed: bar.editor.forceActiveFocus()
        // A note dragged from the results into the text is linked there, so the picker is done.
        Connections {
            target: bar.editor
            enabled: linkDialog.visible
            function onNoteDropped() {
                linkDialog.close()
            }
        }
    }
}
