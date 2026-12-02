pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as C
import QtQuick.Layouts
import org.kde.kirigami as K

// The formatting commands of a MarkdownEditor (JOPL-0046): headings, bold, italic, inline code,
// links, bulleted, numbered and task lists, and code blocks. Each button shows whether the selection
// has its format. The shortcuts work while the editor or the bar has the focus. The buttons wrap to
// more rows when the bar is narrow.
Item {
    id: bar
    required property MarkdownEditor editor
    // Main clears icon names for a moment to reload them after a theme change.
    property bool hideIcons: false
    // A menu or dialog of the bar is open, so Escape belongs to it.
    readonly property bool popupOpen: headingMenu.visible || linkDialog.visible
    // The first control, for keyboard navigation into the bar, and the height of one row of controls.
    readonly property Item firstControl: headingButton
    readonly property real rowHeight: headingButton.implicitHeight

    readonly property var current: bar.editor.selectionFormat
    readonly property bool inlineAllowed: !bar.current.codeBlock && !bar.current.source
    readonly property bool blockAllowed: !bar.current.source && !bar.current.table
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
    function openLinkDialog() {
        linkField.text = bar.current.link ?? ""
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

    component FormatButton: C.ToolButton {
        id: button
        property Shortcut shortcut: null
        property string iconName
        property bool active: false
        display: C.AbstractButton.IconOnly
        focusPolicy: Qt.StrongFocus
        icon.name: bar.iconFor(button.iconName)
        checked: button.active
        Accessible.checkable: true
        Accessible.checked: button.active
        C.ToolTip.text: bar.withShortcut(button.text, button.shortcut)
        C.ToolTip.visible: button.hovered || button.visualFocus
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
            objectName: "formatBold"
            text: qsTr("Bold")
            iconName: "format-text-bold"
            shortcut: boldShortcut
            active: !!bar.current.bold
            enabled: bar.inlineAllowed && !bar.current.heading
            onClicked: bar.editor.toggleFormat("bold", qsTr("bold text"))
        }
        FormatButton {
            objectName: "formatItalic"
            text: qsTr("Italic")
            iconName: "format-text-italic"
            shortcut: italicShortcut
            active: !!bar.current.italic
            enabled: bar.inlineAllowed
            onClicked: bar.editor.toggleFormat("italic", qsTr("italic text"))
        }
        FormatButton {
            objectName: "formatCode"
            text: qsTr("Inline code")
            iconName: "format-text-code"
            shortcut: codeShortcut
            active: !!bar.current.code
            enabled: bar.inlineAllowed
            onClicked: bar.editor.toggleFormat("code", qsTr("code"))
        }
        FormatButton {
            objectName: "formatLink"
            text: qsTr("Link…")
            iconName: "insert-link"
            shortcut: linkShortcut
            active: !!bar.current.link
            enabled: bar.inlineAllowed
            onClicked: bar.openLinkDialog()
        }
        FormatButton {
            objectName: "formatBulletList"
            text: qsTr("Bulleted list")
            iconName: "format-list-unordered"
            shortcut: bulletShortcut
            active: bar.current.list === "bullet" && !bar.current.task
            enabled: bar.blockAllowed && !bar.current.codeBlock
            onClicked: bar.editor.toggleList("bullet")
        }
        FormatButton {
            objectName: "formatOrderedList"
            text: qsTr("Numbered list")
            iconName: "format-list-ordered"
            shortcut: orderedShortcut
            active: bar.current.list === "ordered"
            enabled: bar.blockAllowed && !bar.current.codeBlock
            onClicked: bar.editor.toggleList("ordered")
        }
        FormatButton {
            objectName: "formatTaskList"
            text: qsTr("Checklist")
            iconName: "checkbox"
            shortcut: taskShortcut
            active: !!bar.current.task
            enabled: bar.blockAllowed && !bar.current.codeBlock
            onClicked: bar.editor.toggleList("task")
        }
        FormatButton {
            objectName: "formatCodeBlock"
            text: qsTr("Code block")
            iconName: "code-context"
            shortcut: codeBlockShortcut
            active: !!bar.current.codeBlock
            enabled: bar.blockAllowed
            onClicked: bar.editor.toggleCodeBlock()
        }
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
        parent: C.Overlay.overlay
        // Centred in the window. Anchors do not apply inside a Flow.
        x: Math.round(((parent?.width ?? 0) - width) / 2)
        y: Math.round(((parent?.height ?? 0) - height) / 2)
        width: Math.min(K.Units.gridUnit * 25, (parent?.width ?? 0) - 2 * K.Units.largeSpacing)
        modal: true
        title: linkDialog.hadLink ? qsTr("Edit link") : qsTr("Add link")
        closePolicy: C.Popup.CloseOnEscape
        function apply(href: string) {
            linkDialog.close()
            bar.editor.setLink(href)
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
    }
}
