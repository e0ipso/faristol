pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as C
import QtQuick.Layouts
import org.kde.kirigami as K
import "NoteLink.js" as NoteLink
import "NotebookTreeRows.js" as NotebookTreeRows

C.ScrollView {
    id: tree

    required property var notebooks
    required property var currentPath
    required property string libraryKey
    property bool canNavigate: true
    property bool canCreateNote: false
    property bool canCreateNotebook: false
    // Whether the library can move notebooks to the Trash. With a `trashReason`, the menu item
    // stays shown but disabled and says why.
    property bool canTrash: false
    property string trashReason: ""
    // Whether the library can rename notebooks. A notebook that Faristol cannot write to keeps
    // the item shown but disabled.
    property bool canRename: false
    // Why the notebook `notebookId` cannot be renamed, or "": a function (notebookId) => string.
    property var renameReason: null
    // Whether the library can move notebooks to another notebook or the top level (issue #100). A
    // notebook that cannot move keeps the item shown but disabled, with the reason.
    property bool canMove: false
    // Why the notebook `notebookId` cannot move, or "": a function (notebookId) => string.
    property var moveReason: null
    // Whether the menu offers Copy Notebook ID, which copies the ID that the automation API uses
    // (issue #93).
    property bool canCopyId: false
    property bool refreshingIcons: false
    // Whether a note dragged from a note list (NoteDragSource) can move into a notebook now:
    // a function (noteId, notebookId) => bool. Without it, the rows refuse note drags.
    property var canDropNote: null
    // Whether a notebook dragged from another row can move into a notebook now: a function
    // (notebookId, parentId) => bool. Without it, the rows refuse notebook drags.
    property var canDropNotebook: null
    readonly property alias navigationFocus: view.activeFocus
    // While another pane owns the selection, such as the open note in the notebook contents, the
    // open notebook gets a quiet tint and bold text in place of the full highlight. The tree's own
    // keyboard focus always shows the full highlight.
    property bool quietSelection: false
    // The index of the cursor row among the visible rows, or -1.
    readonly property alias cursorIndex: view.currentIndex

    signal notebookActivated(string notebookId)
    signal newNotebookRequested(string notebookId)
    signal newNoteRequested(string notebookId)
    signal trashNotebookRequested(string notebookId)
    signal renameNotebookRequested(string notebookId)
    signal moveNotebookRequested(string notebookId)
    signal copyIdRequested(string notebookId)
    // A note was dropped on the row of a notebook that canDropNote accepts.
    signal noteMoveRequested(string noteId, string notebookId)
    // A notebook was dropped on the row of the notebook `parentId`, which canDropNotebook accepts.
    // The menu's Move… item sends moveNotebookRequested instead, which has no target yet.
    signal notebookDropped(string notebookId, string parentId)

    property var expandedIds: new Set()
    property string cursorId: ""
    readonly property string currentId: currentPath[currentPath.length - 1] ?? ""
    readonly property string currentPathKey: JSON.stringify(currentPath)
    readonly property var visibleRows: NotebookTreeRows.visibleRows(notebooks, id => expandedIds.has(id))

    C.ScrollBar.horizontal.policy: C.ScrollBar.AlwaysOff

    onLibraryKeyChanged: {
        expandedIds = new Set()
        cursorId = ""
        revealCurrent()
    }
    // Refreshing rows can produce the same path again. Keep the tree cursor and expansion.
    onCurrentPathKeyChanged: revealCurrent()
    onCursorIdChanged: view.syncCursor()
    Component.onCompleted: revealCurrent()

    function revealCurrent() {
        const branches = new Set(expandedIds)
        for (const id of currentPath)
            branches.add(id)
        if (branches.size !== expandedIds.size)
            expandedIds = branches
        cursorId = currentPath[currentPath.length - 1] ?? ""
    }

    function setBranchExpanded(notebookId, expanded) {
        if (expandedIds.has(notebookId) === expanded)
            return
        const branches = new Set(expandedIds)
        if (expanded)
            branches.add(notebookId)
        else
            branches.delete(notebookId)
        expandedIds = branches
    }

    function setExpanded(row, expanded) {
        if (!row?.hasChildren)
            return
        cursorId = row.id
        setBranchExpanded(row.id, expanded)
    }

    function moveCursor(index) {
        if (visibleRows.length)
            cursorId = visibleRows[Math.max(0, Math.min(index, visibleRows.length - 1))].id
    }

    // Moves the cursor to the row at `index`, clamped to the visible rows, and gives the tree the
    // keyboard focus.
    function focusRow(index) {
        if (!visibleRows.length)
            return false
        moveCursor(index)
        view.forceActiveFocus(Qt.TabFocusReason)
        return true
    }

    // Expands the parents of the notebook `notebookId`, moves the cursor to its row and gives the
    // tree the keyboard focus. Returns whether the tree has the notebook.
    function revealNotebook(notebookId) {
        const target = notebooks.findIndex(row => row.id === notebookId)
        if (target < 0)
            return false
        // The rows are in depth-first order, so a parent is the nearest row above with less depth.
        const branches = new Set(expandedIds)
        for (let index = target - 1, depth = notebooks[target].depth; index >= 0 && depth > 0; --index) {
            if (notebooks[index].depth < depth) {
                branches.add(notebooks[index].id)
                depth = notebooks[index].depth
            }
        }
        if (branches.size !== expandedIds.size)
            expandedIds = branches
        cursorId = notebookId
        view.syncCursor()
        view.forceActiveFocus(Qt.TabFocusReason)
        return true
    }

    function activate(row) {
        if (canNavigate && row && row.id !== currentId)
            notebookActivated(row.id)
    }

    function branchKey(inward) {
        const index = view.currentIndex
        const row = visibleRows[index]
        if (!row)
            return
        if (inward) {
            if (row.hasChildren && !row.expanded)
                setExpanded(row, true)
            else if (row.expanded)
                moveCursor(index + 1)
        } else if (row.expanded) {
            setExpanded(row, false)
        } else {
            for (let parent = index - 1; parent >= 0; --parent) {
                if (visibleRows[parent].depth < row.depth) {
                    moveCursor(parent)
                    return
                }
            }
        }
    }

    function icon(name) {
        return refreshingIcons ? "" : name
    }

    // Whether the row of the notebook `notebookId` can start a drag of that notebook.
    function canDragNotebook(notebookId) {
        const reason = moveReason
        return canNavigate && canMove && !(typeof reason === "function" && reason(notebookId))
    }

    // The move that a drop of the drag or drop `event` on the row of `notebookId` makes, as a
    // function to call, or null when the row cannot take what the event carries.
    function dropMove(event, notebookId) {
        if (!(event.supportedActions & Qt.MoveAction))
            return null
        const isNotebook = event.formats.includes(NoteLink.notebookMimeType)
        const accepts = isNotebook ? canDropNotebook : canDropNote
        const id = isNotebook ? NoteLink.parseNotebook(event.getDataAsString(NoteLink.notebookMimeType))
                              : NoteLink.parse(event.getDataAsString(NoteLink.mimeType))?.id
        if (!id || typeof accepts !== "function" || !accepts(id, notebookId))
            return null
        return isNotebook ? () => notebookDropped(id, notebookId) : () => noteMoveRequested(id, notebookId)
    }

    function openContextMenu(row, item, x, y, focusReason) {
        if (!row || !item || !canNavigate || !(canCreateNote || canCreateNotebook || canRename || canMove || canTrash || canCopyId))
            return false
        const point = item.mapToItem(tree, x, y)
        cursorId = row.id
        view.forceActiveFocus(focusReason)
        contextMenu.notebookId = row.id
        contextMenu.popup(tree, point.x, point.y)
        return true
    }

    C.Menu {
        id: contextMenu
        objectName: "notebookTreeMenu"
        property string notebookId
        property var creationAction: null
        readonly property string renameRefusal: typeof tree.renameReason === "function" && notebookId ? tree.renameReason(notebookId) : ""
        readonly property string moveRefusal: {
            const reason = tree.moveReason
            return typeof reason === "function" && notebookId ? reason(notebookId) : ""
        }

        function afterClose(action) {
            if (visible)
                creationAction = action
            else
                Qt.callLater(action, notebookId)
        }

        // The menu restores its own focus as it closes. Open the draft or dialog after that.
        onClosed: {
            if (creationAction) {
                Qt.callLater(creationAction, notebookId)
                creationAction = null
            }
        }

        C.MenuItem {
            objectName: "treeNewNotebook"
            text: qsTr("New notebook")
            icon.name: tree.icon("folder-new")
            visible: tree.canCreateNotebook
            enabled: tree.canNavigate && tree.canCreateNotebook
            onTriggered: contextMenu.afterClose(tree.newNotebookRequested)
        }
        C.MenuItem {
            objectName: "treeNewNote"
            text: qsTr("New note")
            icon.name: tree.icon("list-add")
            visible: tree.canCreateNote
            enabled: tree.canNavigate && tree.canCreateNote
            onTriggered: contextMenu.afterClose(tree.newNoteRequested)
        }
        C.MenuSeparator {
            visible: (tree.canRename || tree.canCopyId) && (tree.canCreateNotebook || tree.canCreateNote)
        }
        C.MenuItem {
            objectName: "treeRenameNotebook"
            text: qsTr("Rename…")
            icon.name: tree.icon("edit-rename")
            visible: tree.canRename
            enabled: tree.canNavigate && tree.canRename && !contextMenu.renameRefusal
            Accessible.name: text
            Accessible.description: contextMenu.renameRefusal
            onTriggered: contextMenu.afterClose(tree.renameNotebookRequested)
        }
        C.MenuItem {
            objectName: "treeCopyNotebookId"
            text: qsTr("Copy Notebook ID")
            icon.name: tree.icon("edit-copy")
            visible: tree.canCopyId
            enabled: tree.canCopyId && !!contextMenu.notebookId
            onTriggered: contextMenu.afterClose(tree.copyIdRequested)
        }
        C.MenuSeparator {
            visible: (tree.canMove || tree.canTrash) && (tree.canCreateNotebook || tree.canCreateNote || tree.canRename || tree.canCopyId)
        }
        C.MenuItem {
            id: moveItem
            objectName: "treeMoveNotebook"
            text: qsTr("Move…")
            icon.name: tree.icon("edit-move")
            visible: tree.canMove
            enabled: tree.canNavigate && tree.canMove && !contextMenu.moveRefusal
            // As for trashItem.
            HoverHandler { id: moveHover }
            C.ToolTip.text: contextMenu.moveRefusal
            C.ToolTip.visible: !!contextMenu.moveRefusal && (moveHover.hovered || moveItem.highlighted)
            Accessible.name: text
            Accessible.description: contextMenu.moveRefusal
            onTriggered: contextMenu.afterClose(tree.moveNotebookRequested)
        }
        C.MenuItem {
            id: trashItem
            objectName: "treeTrashNotebook"
            text: qsTr("Move to Trash…")
            icon.name: tree.icon("user-trash")
            visible: tree.canTrash
            enabled: tree.canNavigate && tree.canTrash && !tree.trashReason
            // A disabled item gets no hover, but its handler does, so the reason still shows.
            HoverHandler { id: trashHover }
            C.ToolTip.text: tree.trashReason
            C.ToolTip.visible: !!tree.trashReason && (trashHover.hovered || trashItem.highlighted)
            Accessible.name: text
            Accessible.description: tree.trashReason
            onTriggered: contextMenu.afterClose(tree.trashNotebookRequested)
        }
    }

    contentItem: ListView {
        id: view
        objectName: "notebookTreeList"
        clip: true
        reuseItems: true
        // A mouse drag on a row drags the notebook (issue #100); the wheel and the scroll bar scroll.
        acceptedButtons: Qt.NoButton
        // Set `rows`, not `model`. New rows reset the list, which then scrolls to the cursor, so the
        // first row in view that is still there goes back to its place.
        property var rows: tree.visibleRows
        onRowsChanged: {
            // IDs, because an array read from `model` follows the property to its new rows.
            const before = (model ?? []).map(row => row.id)
            const places = new Map(rows.map((row, index) => [row.id, index]))
            const atStart = atYBeginning
            let top = Math.max(0, indexAt(0, contentY))
            const offset = contentY - (itemAtIndex(top)?.y ?? contentY)
            while (top < before.length && !places.has(before[top]))
                ++top
            model = rows
            if (top >= before.length || !before.includes(tree.cursorId))
                return
            if (atStart) {
                positionViewAtBeginning()
            } else {
                positionViewAtIndex(places.get(before[top]), ListView.Beginning)
                contentY += offset
                returnToBounds()
            }
            if (activeFocus)
                positionViewAtIndex(currentIndex, ListView.Contain)
        }
        keyNavigationEnabled: false
        activeFocusOnTab: true
        Accessible.role: Accessible.Tree
        Accessible.name: qsTr("Notebook tree")

        function syncCursor() {
            const index = tree.visibleRows.findIndex(row => row.id === tree.cursorId)
            currentIndex = index >= 0 ? index : (count ? 0 : -1)
            if (index >= 0 && visible)
                positionViewAtIndex(index, ListView.Contain)
        }
        onModelChanged: syncCursor()
        Component.onCompleted: syncCursor()
        Keys.onUpPressed: tree.moveCursor(currentIndex - 1)
        Keys.onDownPressed: tree.moveCursor(currentIndex + 1)
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                tree.moveCursor(event.key === Qt.Key_Home ? 0 : count - 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && event.modifiers & Qt.ShiftModifier)) {
                const item = itemAtIndex(currentIndex)
                if (item)
                    event.accepted = tree.openContextMenu(tree.visibleRows[currentIndex], item,
                                                          item.width / 2, item.height / 2, Qt.OtherFocusReason)
            } else if (event.key === Qt.Key_Delete && event.matches(StandardKey.Delete)) {
                // Delete moves the cursor's notebook to the Trash, as KDE's Move to Trash. The
                // key check leaves out the Emacs-style Ctrl+D that StandardKey.Delete can include.
                const row = tree.visibleRows[currentIndex]
                if (row && tree.canNavigate && tree.canTrash && !tree.trashReason) {
                    tree.trashNotebookRequested(row.id)
                    event.accepted = true
                }
            }
        }
        Keys.onLeftPressed: tree.branchKey(tree.mirrored)
        Keys.onRightPressed: tree.branchKey(!tree.mirrored)
        Keys.onReturnPressed: tree.activate(tree.visibleRows[currentIndex])
        Keys.onEnterPressed: tree.activate(tree.visibleRows[currentIndex])
        Keys.onSpacePressed: tree.activate(tree.visibleRows[currentIndex])

        delegate: Item {
            id: row
            required property var modelData
            required property int index
            width: view.width
            height: controls.implicitHeight
            // Whether a note or a notebook that can move here is dragged over the row.
            property bool dropTarget: false

            // A pooled or reused row never keeps the drop state of the drag that it last showed.
            ListView.onPooled: row.dropTarget = false
            ListView.onReused: row.dropTarget = false

            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: point => tree.openContextMenu(row.modelData, row, point.position.x, point.position.y, Qt.MouseFocusReason)
            }

            // Drags the notebook to another row (issue #100). It sits under the row's controls, so
            // they get presses first, as with NoteDragSource. It offers only a move.
            Item {
                id: notebookDrag
                objectName: "notebookTreeDrag"
                readonly property bool dragging: dragHandler.active
                readonly property var mimeData: NoteLink.notebookMimeData(row.modelData.id)

                anchors.fill: parent
                z: -1
                enabled: tree.canDragNotebook(row.modelData.id)
                Drag.dragType: Drag.Automatic
                Drag.supportedActions: Qt.MoveAction
                Drag.proposedAction: Qt.MoveAction
                Drag.mimeData: notebookDrag.mimeData
                Drag.active: dragHandler.active

                DragHandler {
                    id: dragHandler
                    // The row stays in place; the platform shows the drag.
                    target: null
                }
            }

            // Takes a note dragged from a note list (issue #19) or a notebook dragged from another
            // row (issue #100) as a move to this notebook. The editor takes the note drag as a copy
            // (a link), which its source proposes, and refuses the notebook drag.
            DropArea {
                objectName: "notebookTreeDrop"
                anchors.fill: parent
                keys: [NoteLink.mimeType, NoteLink.notebookMimeType]
                onEntered: drag => {
                    row.dropTarget = !!tree.dropMove(drag, row.modelData.id)
                    if (row.dropTarget)
                        drag.accept(Qt.MoveAction)
                    else
                        drag.accepted = false
                }
                onExited: row.dropTarget = false
                onDropped: drop => {
                    row.dropTarget = false
                    const move = tree.dropMove(drop, row.modelData.id)
                    if (!move) {
                        drop.accepted = false
                        return
                    }
                    drop.accept(Qt.MoveAction)
                    move()
                }
            }

            RowLayout {
                id: controls
                anchors.fill: parent
                anchors.leftMargin: K.Units.smallSpacing + Math.min(row.modelData.depth * K.Units.gridUnit,
                                                                    Math.floor(row.width / 2))
                spacing: 0

                C.ToolButton {
                    objectName: "notebookTreeExpander"
                    visible: row.modelData.hasChildren
                    Layout.preferredWidth: K.Units.gridUnit
                    focusPolicy: Qt.NoFocus
                    display: C.AbstractButton.IconOnly
                    icon.name: tree.icon(row.modelData.expanded ? "go-down-symbolic"
                                                              : mirrored ? "go-previous-symbolic" : "go-next-symbolic")
                    icon.width: K.Units.iconSizes.small
                    text: row.modelData.expanded ? qsTr("Collapse %1").arg(row.modelData.label)
                                                : qsTr("Expand %1").arg(row.modelData.label)
                    Accessible.name: text
                    onClicked: {
                        view.forceActiveFocus(Qt.MouseFocusReason)
                        tree.setExpanded(row.modelData, !row.modelData.expanded)
                    }
                }
                Item {
                    visible: !row.modelData.hasChildren
                    Layout.preferredWidth: K.Units.gridUnit
                }
                C.ItemDelegate {
                    id: entry
                    objectName: "notebookTreeEntry"
                    Layout.fillWidth: true
                    focusPolicy: Qt.NoFocus
                    text: row.modelData.label
                    // The open notebook, highlighted in full or in the quiet style.
                    readonly property bool current: row.modelData.id === tree.currentId
                    readonly property bool quiet: current && tree.quietSelection && !view.activeFocus
                    highlighted: current && !quiet
                    enabled: tree.canNavigate
                    Accessible.role: Accessible.TreeItem
                    Accessible.name: text
                    Accessible.selected: current
                    Accessible.description: !row.modelData.hasChildren ? "" : row.modelData.expanded ? qsTr("Expanded") : qsTr("Collapsed")
                    onClicked: {
                        tree.cursorId = row.modelData.id
                        view.forceActiveFocus(Qt.MouseFocusReason)
                        tree.activate(row.modelData)
                    }
                    contentItem: RowLayout {
                        spacing: K.Units.smallSpacing
                        K.Icon {
                            Layout.preferredWidth: K.Units.iconSizes.sizeForLabels
                            Layout.preferredHeight: Layout.preferredWidth
                            source: tree.icon(row.modelData.expanded ? "folder-open" : "folder")
                        }
                        C.Label {
                            Layout.fillWidth: true
                            text: entry.text
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            font.bold: entry.quiet
                            color: !entry.enabled ? K.Theme.disabledTextColor
                                                  : entry.highlighted ? K.Theme.highlightedTextColor : K.Theme.textColor
                        }
                    }
                    // The quiet selection: a low tint on the style's background shape.
                    Rectangle {
                        objectName: "notebookTreeQuietSelection"
                        x: entry.leftInset
                        y: entry.topInset
                        width: entry.width - entry.leftInset - entry.rightInset
                        height: entry.height - entry.topInset - entry.bottomInset
                        z: -1
                        visible: entry.quiet
                        color: Qt.alpha(K.Theme.highlightColor, 0.2)
                        radius: K.Units.cornerRadius
                    }
                    // The notebook that a dragged note or notebook moves to on a drop, drawn under the label.
                    Rectangle {
                        objectName: "notebookTreeDropHighlight"
                        x: entry.leftInset
                        y: entry.topInset
                        width: entry.width - entry.leftInset - entry.rightInset
                        height: entry.height - entry.topInset - entry.bottomInset
                        z: -1
                        visible: row.dropTarget
                        color: Qt.alpha(K.Theme.highlightColor, 0.25)
                        radius: K.Units.cornerRadius
                        border.color: K.Theme.highlightColor
                        border.width: Math.max(1, K.Units.smallSpacing / 2)
                    }
                    Rectangle {
                        // The style insets its background from the row; the ring follows it.
                        x: entry.leftInset
                        y: entry.topInset
                        width: entry.width - entry.leftInset - entry.rightInset
                        height: entry.height - entry.topInset - entry.bottomInset
                        visible: view.activeFocus && row.index === view.currentIndex
                        color: "transparent"
                        radius: K.Units.cornerRadius
                        border.color: K.Theme.focusColor
                        border.width: Math.max(1, K.Units.smallSpacing / 2)
                    }
                }
            }
        }
    }
}
