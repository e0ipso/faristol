pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as C
import QtQuick.Layouts
import org.kde.kirigami as K
import "NotebookTreeRows.js" as NotebookTreeRows

// Chooses the notebook scope of an API grant or an MCP consent as a tree. A scope includes the
// subnotebooks of the chosen notebook, so the picker highlights them, and a label below the tree
// shows the full path of the choice. Only the top level shows at first; the picker expands the
// parents of the chosen notebook. The Move dialog chooses one notebook, so it turns the subtree
// highlight off (showCovered) and gives the tree its own name (accessibleName).
FocusScope {
    id: picker

    // The notebooks in depth-first order, as FaristolApiHost::notebooks() gives them:
    // {value, text, depth, parent, path}.
    property var notebooks: []
    // Shows a pinned row first, with the value "".
    property bool allowAll: false
    // The label of the pinned row.
    property string pinnedLabel: qsTr("All notebooks")
    // Lets the user choose the pinned row. Off, the row shows as disabled.
    property bool pinnedEnabled: true
    // The chosen notebook ID, "" for the pinned row, or "-" for no choice. An ID that is not in
    // `notebooks` is no choice too. The picker writes it when the user chooses a row.
    property string selectedId: "-"
    // The notebooks that show their children.
    property var expandedIds: new Set()
    // The name of the tree for assistive technology.
    property string accessibleName: qsTr("Notebook scope")
    // Highlights the subnotebooks of the choice as inside it. Off, the choice is one notebook and
    // nothing is covered.
    property bool showCovered: true

    // {id, label, depth, parent, path} for each notebook, in tree order.
    readonly property var treeRows: (notebooks ?? []).map(row => ({
        id: String(row.value ?? ""),
        label: String(row.text ?? ""),
        depth: row.depth ?? 0,
        parent: String(row.parent ?? ""),
        path: String(row.path ?? row.text ?? "")
    }))
    readonly property var rowsById: rowMap(treeRows)
    readonly property var rows: NotebookTreeRows.visibleRows(treeRows, id => expandedIds.has(id))
    // The rows that show: {id, label, depth, hasChildren, expanded}, and `all` on the pinned row.
    // The pinned row is the list's header, so it stays in view while the notebooks scroll.
    readonly property var shown: allowAll
        ? [{id: "", label: pinnedLabel, depth: 0, hasChildren: false, expanded: false, all: true}].concat(rows)
        : rows
    // The index in `shown` of the first notebook row.
    readonly property int firstNotebookIndex: allowAll ? 1 : 0
    // The layout is right to left. A ListView reports its own direction, which does not follow the
    // application, so the picker asks a control.
    readonly property bool rightToLeft: frame.mirrored || Application.layoutDirection === Qt.RightToLeft
    readonly property bool hasSelection: (allowAll && selectedId === "") || rowsById.has(selectedId)
    // The index of the chosen row in the rows that show, or -1. The pinned row is 0 when it shows.
    readonly property int currentIndex: hasSelection ? shown.findIndex(row => row.id === selectedId) : -1
    // The chosen notebook ID, "" for the pinned row, or undefined when nothing is chosen.
    readonly property var currentValue: currentIndex >= 0 ? selectedId : undefined
    readonly property int count: shown.length
    readonly property string currentPath: currentIndex < 0 ? ""
        : selectedId === "" ? pinnedLabel : rowsById.get(selectedId)?.path ?? ""
    // The notebooks inside the scope but not chosen themselves: the descendants of the chosen
    // notebook, or every notebook when the pinned row is chosen.
    readonly property var coveredIds: {
        const covered = new Set()
        if (!showCovered || currentIndex < 0)
            return covered
        if (selectedId === "") {
            for (const row of treeRows)
                covered.add(row.id)
            return covered
        }
        const start = treeRows.findIndex(row => row.id === selectedId)
        for (let index = start + 1; index < treeRows.length && treeRows[index].depth > treeRows[start].depth; ++index)
            covered.add(treeRows[index].id)
        return covered
    }

    implicitWidth: layout.implicitWidth
    implicitHeight: layout.implicitHeight
    // The list carries the name for assistive technology; the scope only passes focus to it.
    Accessible.name: accessibleName
    Accessible.ignored: true

    onSelectedIdChanged: reveal(rowsById)
    // A refresh keeps the expansion and drops a choice that is gone. It builds its own map, because
    // `rowsById` can still hold the old notebooks while this handler runs. A dialog that calls
    // reset() after it sets `notebooks` replaces the expansion and the choice.
    onNotebooksChanged: {
        const byId = rowMap(treeRowsOf(notebooks))
        if (selectedId !== "" && selectedId !== "-" && !byId.has(selectedId))
            selectedId = "-"
        reveal(byId)
    }
    Component.onCompleted: reveal(rowsById)

    function treeRowsOf(list) {
        return (list ?? []).map(row => ({id: String(row.value ?? ""), parent: String(row.parent ?? "")}))
    }

    function rowMap(list) {
        const byId = new Map()
        for (const row of list)
            byId.set(row.id, row)
        return byId
    }

    function isCovered(id: string): bool {
        return coveredIds.has(id)
    }

    // Expands the parents of the chosen notebook, so that its row shows. `byId` maps each
    // notebook ID to its row.
    function reveal(byId) {
        const branches = new Set(expandedIds)
        const seen = new Set()
        let id = byId.get(selectedId)?.parent ?? ""
        while (id && byId.has(id) && !seen.has(id)) {
            seen.add(id)
            branches.add(id)
            id = byId.get(id).parent
        }
        if (branches.size !== expandedIds.size)
            expandedIds = branches
    }

    // Starts afresh when a dialog opens: collapses the tree below the top level, chooses `id` and
    // expands the path to it. Call it after `notebooks` is set. It reveals the path itself, because
    // assigning the same `selectedId` again does not.
    function reset(id: string) {
        expandedIds = new Set()
        selectedId = id
        reveal(rowsById)
    }

    // Chooses a row for the user, except a disabled pinned row.
    function choose(id: string) {
        if (id === "" && !pinnedEnabled)
            return
        selectedId = id
    }

    // True when the notebook `id` is inside the notebook `ancestorId`.
    function isInside(id: string, ancestorId: string): bool {
        const start = treeRows.findIndex(row => row.id === ancestorId)
        if (start < 0)
            return false
        for (let index = start + 1; index < treeRows.length && treeRows[index].depth > treeRows[start].depth; ++index) {
            if (treeRows[index].id === id)
                return true
        }
        return false
    }

    // Expands or collapses the notebook `id`. Collapsing a parent of the chosen notebook chooses
    // the parent, as a tree view moves its current item.
    function setExpanded(id: string, expand: bool) {
        if (expandedIds.has(id) === expand)
            return
        if (!expand && isInside(selectedId, id))
            choose(id)
        const branches = new Set(expandedIds)
        if (expand)
            branches.add(id)
        else
            branches.delete(id)
        expandedIds = branches
    }

    // Chooses the row at `index` in the rows that show, kept within the rows that the user can choose.
    function moveTo(index: int) {
        const first = pinnedEnabled ? 0 : firstNotebookIndex
        if (first >= shown.length)
            return
        const target = shown[Math.max(first, Math.min(shown.length - 1, index))]
        if (currentIndex < 0 || target.id !== selectedId)
            choose(target.id)
    }

    // Moves `offset` rows from the chosen row. With no choice, it chooses the first row that it can.
    function move(offset: int) {
        moveTo(currentIndex < 0 ? 0 : currentIndex + offset)
    }

    // Right (Left in a right-to-left layout) expands the chosen notebook or goes to its first
    // child; Left collapses it or goes to its parent.
    function treeKey(event: KeyEvent) {
        const index = currentIndex
        const row = shown[index]
        if (!row)
            return
        event.accepted = true
        const inward = (event.key === Qt.Key_Right) !== rightToLeft
        if (inward) {
            if (row.hasChildren && !row.expanded)
                setExpanded(row.id, true)
            else if (row.expanded && (shown[index + 1]?.depth ?? -1) > row.depth)
                choose(shown[index + 1].id)
            return
        }
        if (row.expanded) {
            setExpanded(row.id, false)
            return
        }
        for (let parent = index - 1; parent >= 0 && !shown[parent].all; --parent) {
            if (shown[parent].depth < row.depth) {
                choose(shown[parent].id)
                return
            }
        }
    }

    ColumnLayout {
        id: layout
        anchors.fill: parent
        spacing: K.Units.smallSpacing

        // A framed tree with a bounded height, so it scrolls inside a dialog with a capped height.
        C.ScrollView {
            id: frame
            objectName: "notebookScopeFrame"
            // A control is a focus scope, so it passes the picker's focus on to the list.
            focus: true
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: 8 * K.Units.gridUnit
            Layout.minimumHeight: 4 * K.Units.gridUnit
            K.StyleHints.showFramedBackground: true
            C.ScrollBar.horizontal.policy: C.ScrollBar.AlwaysOff

            ListView {
                id: list
                objectName: "notebookScopeList"
                clip: true
                focus: true
                model: picker.rows
                header: picker.allowAll ? allRow : null
                headerPositioning: ListView.OverlayHeader
                // The chosen notebook drives the current row. A new model, after an expand or a
                // collapse, resets the current row, so the keys below move the choice instead of
                // the list's own key navigation.
                keyNavigationEnabled: false
                activeFocusOnTab: true
                Accessible.role: Accessible.Tree
                Accessible.name: picker.Accessible.name
                Accessible.description: picker.Accessible.description

                function showChosen() {
                    currentIndex = picker.currentIndex - picker.firstNotebookIndex
                    // A list that has not laid out its rows yet ignores positionViewAtIndex().
                    Qt.callLater(scrollToChosen)
                }
                // Scrolls the chosen notebook into view below the pinned row.
                function scrollToChosen() {
                    if (currentIndex < 0) {
                        positionViewAtBeginning()
                        return
                    }
                    positionViewAtIndex(currentIndex, ListView.Contain)
                    const item = itemAtIndex(currentIndex)
                    const top = contentY + (headerItem?.height ?? 0)
                    if (item && item.y < top)
                        contentY -= top - item.y
                }
                onModelChanged: showChosen()
                // The list has no height while it loads, so it shows the choice again once it has one.
                onHeightChanged: showChosen()
                Component.onCompleted: showChosen()
                Connections {
                    target: picker
                    function onCurrentIndexChanged() {
                        list.showChosen()
                    }
                }
                Keys.onUpPressed: picker.move(-1)
                Keys.onDownPressed: picker.move(1)
                Keys.onLeftPressed: event => picker.treeKey(event)
                Keys.onRightPressed: event => picker.treeKey(event)
                Keys.onPressed: event => {
                    if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                        event.accepted = true
                        picker.moveTo(event.key === Qt.Key_Home ? 0 : picker.count - 1)
                    }
                }

                delegate: Item {
                    id: row
                    objectName: "notebookScopeRow"
                    required property var modelData
                    required property int index
                    readonly property bool selected: index + picker.firstNotebookIndex === picker.currentIndex
                    // Inside the chosen scope, but not chosen itself.
                    readonly property bool covered: picker.coveredIds.has(modelData.id)
                    width: ListView.view.width
                    height: controls.implicitHeight

                    Rectangle {
                        objectName: "notebookScopeCovered"
                        anchors.fill: parent
                        visible: row.covered
                        color: Qt.alpha(K.Theme.highlightColor, 0.25)
                    }

                    RowLayout {
                        id: controls
                        anchors.fill: parent
                        anchors.leftMargin: K.Units.smallSpacing + Math.min(row.modelData.depth * K.Units.gridUnit,
                                                                            Math.floor(row.width / 2))
                        spacing: 0

                        C.ToolButton {
                            objectName: "notebookScopeExpander"
                            visible: row.modelData.hasChildren
                            Layout.preferredWidth: K.Units.gridUnit
                            focusPolicy: Qt.NoFocus
                            display: C.AbstractButton.IconOnly
                            icon.name: row.modelData.expanded ? "go-down-symbolic"
                                : picker.rightToLeft ? "go-previous-symbolic" : "go-next-symbolic"
                            icon.width: K.Units.iconSizes.small
                            text: row.modelData.expanded ? qsTr("Collapse %1").arg(row.modelData.label)
                                : qsTr("Expand %1").arg(row.modelData.label)
                            Accessible.name: text
                            onClicked: {
                                list.forceActiveFocus(Qt.MouseFocusReason)
                                picker.setExpanded(row.modelData.id, !row.modelData.expanded)
                            }
                        }
                        Item {
                            visible: !row.modelData.hasChildren
                            Layout.preferredWidth: K.Units.gridUnit
                        }
                        C.ItemDelegate {
                            id: entry
                            objectName: "notebookScopeEntry"
                            Layout.fillWidth: true
                            focusPolicy: Qt.NoFocus
                            text: row.modelData.label
                            highlighted: row.selected
                            Accessible.role: Accessible.TreeItem
                            Accessible.name: text
                            Accessible.selected: highlighted
                            Accessible.description: !row.modelData.hasChildren ? ""
                                : row.modelData.expanded ? qsTr("Expanded") : qsTr("Collapsed")
                            onClicked: {
                                list.forceActiveFocus(Qt.MouseFocusReason)
                                picker.choose(row.modelData.id)
                            }
                            contentItem: RowLayout {
                                spacing: K.Units.smallSpacing
                                K.Icon {
                                    Layout.preferredWidth: K.Units.iconSizes.sizeForLabels
                                    Layout.preferredHeight: Layout.preferredWidth
                                    source: row.modelData.expanded ? "folder-open" : "folder"
                                }
                                C.Label {
                                    Layout.fillWidth: true
                                    text: entry.text
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    color: entry.highlighted ? K.Theme.highlightedTextColor : K.Theme.textColor
                                }
                            }
                            Rectangle {
                                anchors.fill: parent
                                visible: list.activeFocus && row.selected
                                color: "transparent"
                                radius: K.Units.cornerRadius
                                border.color: K.Theme.focusColor
                                border.width: Math.max(1, K.Units.smallSpacing / 2)
                            }
                        }
                    }
                }

                // The pinned row stays above the notebooks as they scroll. Its opaque view
                // background hides the rows that scroll below it.
                Component {
                    id: allRow
                    Rectangle {
                        objectName: "notebookScopeAllRow"
                        readonly property bool selected: picker.currentIndex === 0
                        width: ListView.view.width
                        height: allEntry.implicitHeight + allSeparator.height
                        z: 2
                        K.Theme.colorSet: K.Theme.View
                        K.Theme.inherit: false
                        color: K.Theme.backgroundColor

                        // A disabled row lets the pointer through to the notebooks that scroll
                        // below it, so this area stops it.
                        MouseArea {
                            anchors.fill: parent
                            enabled: !picker.pinnedEnabled
                            hoverEnabled: true
                        }
                        C.ItemDelegate {
                            id: allEntry
                            objectName: "notebookScopeEntry"
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.leftMargin: K.Units.smallSpacing + K.Units.gridUnit
                            enabled: picker.pinnedEnabled
                            focusPolicy: Qt.NoFocus
                            text: picker.pinnedLabel
                            highlighted: parent.selected
                            Accessible.role: Accessible.TreeItem
                            Accessible.name: text
                            Accessible.selected: highlighted
                            onClicked: {
                                list.forceActiveFocus(Qt.MouseFocusReason)
                                picker.choose("")
                            }
                            contentItem: RowLayout {
                                spacing: K.Units.smallSpacing
                                K.Icon {
                                    Layout.preferredWidth: K.Units.iconSizes.sizeForLabels
                                    Layout.preferredHeight: Layout.preferredWidth
                                    source: "view-list-tree"
                                }
                                C.Label {
                                    Layout.fillWidth: true
                                    text: allEntry.text
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    color: !allEntry.enabled ? K.Theme.disabledTextColor
                                        : allEntry.highlighted ? K.Theme.highlightedTextColor : K.Theme.textColor
                                }
                            }
                            Rectangle {
                                anchors.fill: parent
                                visible: list.activeFocus && allEntry.highlighted
                                color: "transparent"
                                radius: K.Units.cornerRadius
                                border.color: K.Theme.focusColor
                                border.width: Math.max(1, K.Units.smallSpacing / 2)
                            }
                        }
                        K.Separator {
                            id: allSeparator
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                        }
                    }
                }
            }
        }

        // The full path of the choice, which tells notebooks with the same title apart. A long
        // path keeps its end, the chosen notebook, on one line; the tooltip and assistive
        // technology get the full path.
        C.Label {
            objectName: "notebookScopePath"
            Layout.fillWidth: true
            text: picker.currentPath
            textFormat: Text.PlainText
            elide: Text.ElideLeft
            Accessible.name: text
            C.ToolTip.text: text
            C.ToolTip.visible: truncated && pathHover.hovered
            C.ToolTip.delay: K.Units.toolTipDelay
            HoverHandler {
                id: pathHover
            }
        }
    }
}
