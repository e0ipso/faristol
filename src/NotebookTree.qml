pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as C
import QtQuick.Layouts
import org.kde.kirigami as K
import "NotebookTreeRows.js" as NotebookTreeRows

C.ScrollView {
    id: tree

    required property var notebooks
    required property var currentPath
    required property string libraryKey
    property bool canNavigate: true
    property bool refreshingIcons: false
    readonly property alias navigationFocus: view.activeFocus

    signal notebookActivated(string notebookId)

    property var expandedIds: new Set()
    property string cursorId: ""
    readonly property string currentId: currentPath[currentPath.length - 1] ?? ""
    readonly property var visibleRows: NotebookTreeRows.visibleRows(notebooks, id => expandedIds.has(id))

    C.ScrollBar.horizontal.policy: C.ScrollBar.AlwaysOff

    onLibraryKeyChanged: {
        expandedIds = new Set()
        cursorId = ""
        revealCurrent()
    }
    onCurrentPathChanged: revealCurrent()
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

    function setExpanded(row, expanded) {
        if (!row?.hasChildren)
            return
        cursorId = row.id
        const branches = new Set(expandedIds)
        if (expanded)
            branches.add(row.id)
        else
            branches.delete(row.id)
        expandedIds = branches
    }

    function moveCursor(index) {
        if (visibleRows.length)
            cursorId = visibleRows[Math.max(0, Math.min(index, visibleRows.length - 1))].id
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

    ListView {
        id: view
        objectName: "notebookTreeList"
        clip: true
        reuseItems: true
        model: tree.visibleRows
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
                    highlighted: row.modelData.id === tree.currentId
                    enabled: tree.canNavigate
                    Accessible.role: Accessible.TreeItem
                    Accessible.name: text
                    Accessible.selected: highlighted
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
                            color: !entry.enabled ? K.Theme.disabledTextColor
                                                  : entry.highlighted ? K.Theme.highlightedTextColor : K.Theme.textColor
                        }
                    }
                    Rectangle {
                        anchors.fill: parent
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
