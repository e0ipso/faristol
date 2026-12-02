pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as C
import QtQuick.Window
import org.kde.kirigami as K

Item {
    id: bar
    required property var trail
    signal navigate(var notebook)
    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Notebook path")
    implicitWidth: trail.length ? 9 * K.Units.gridUnit : 0
    implicitHeight: trail.length ? overflow.implicitHeight : 0
    readonly property real labelLimit: 12 * K.Units.gridUnit
    readonly property real labelPadding: 2 * K.Units.mediumSpacing
    readonly property real separatorWidth: Math.ceil(metrics.advanceWidth("›")) + 2 * K.Units.smallSpacing
    readonly property real overflowWidth: overflow.implicitWidth + separatorWidth
    readonly property var hostWindow: Window.window

    function labelWidth(label) {
        return Math.min(labelLimit, Math.ceil(metrics.advanceWidth(label)) + labelPadding)
    }

    readonly property var segments: {
        const labels = trail.map(book => labelWidth(book.label))
        const full = labels.reduce((sum, w) => sum + w + separatorWidth, -separatorWidth)
        if (full <= width || trail.length < 2)
            return trail
        let first = trail.length - 1
        let space = width - overflowWidth - labels[first]
        while (first > 1 && space >= labels[first-1] + separatorWidth) {
            --first
            space -= labels[first] + separatorWidth
        }
        return [null].concat(trail.slice(first))
    }
    FontMetrics { id: metrics; font: overflow.font }
    Row {
        id: strip
        height: parent.height
        C.ToolButton {
            id: overflow
            visible: bar.segments[0] === null
            anchors.verticalCenter: parent.verticalCenter
            text: "…"
            font.bold: true
            focusPolicy: Qt.StrongFocus
            Accessible.name: qsTr("Show notebook path")
            C.ToolTip.text: Accessible.name
            C.ToolTip.visible: hovered
            onClicked: ancestors.open()
        }
        Repeater {
            model: bar.segments.filter(segment => segment !== null)
            Row {
                id: segment
                required property var modelData
                required property int index
                readonly property real labelSpace: Math.max(0, Math.min(bar.labelWidth(modelData.label),
                    bar.width - (overflow.visible ? bar.overflowWidth : 0)))
                height: strip.height
                C.Label {
                    visible: segment.index > 0 || overflow.visible
                    width: bar.separatorWidth
                    anchors.verticalCenter: parent.verticalCenter
                    text: "›"
                    horizontalAlignment: Text.AlignHCenter
                    Accessible.ignored: true
                }
                C.ToolButton {
                    id: crumb
                    readonly property string label: segment.modelData.label
                    readonly property bool current: segment.modelData.id === bar.trail[bar.trail.length-1]?.id
                    width: segment.labelSpace
                    anchors.verticalCenter: parent.verticalCenter
                    focusPolicy: Qt.StrongFocus
                    font.bold: current
                    text: crumbMetrics.elidedText(label, Text.ElideRight,
                                                 Math.max(0, segment.labelSpace - bar.labelPadding))
                    FontMetrics {id: crumbMetrics; font: crumb.font}
                    Accessible.name: label
                    Accessible.description: current ? qsTr("Current location") : ""
                    C.ToolTip.text: label
                    C.ToolTip.visible: hovered && text !== label
                    onClicked: bar.navigate(segment.modelData)
                }
            }
        }
    }
    C.Popup {
        id: ancestors
        y: bar.height
        margins: K.Units.largeSpacing
        width: Math.min(22*K.Units.gridUnit,(bar.hostWindow?.width ?? bar.width)-2*margins)
        height: Math.min(list.contentHeight+topPadding+bottomPadding,(bar.hostWindow?.height ?? 0)*.60)
        focus: true
        // The notebook chosen in the menu. The bar navigates once the popup has closed and
        // returned focus, so the new view can take focus.
        property var chosen: null
        onClosed: {
            const b = chosen
            chosen = null
            if (b)
                bar.navigate(b)
        }
        onOpened: {
            list.currentIndex = bar.trail.length-1
            list.positionViewAtEnd()
            list.forceActiveFocus()
        }
        contentItem: ListView {
            id: list
            clip: true
            model: bar.trail
            keyNavigationWraps: false
            C.ScrollBar.vertical: C.ScrollBar {}
            function choose(index) {
                ancestors.chosen = bar.trail[index] ?? null
                ancestors.close()
            }
            Keys.onReturnPressed: choose(currentIndex)
            Keys.onEnterPressed: choose(currentIndex)
            Keys.onPressed: event => {
                if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                    if (event.key === Qt.Key_Home) {
                        currentIndex = 0
                        positionViewAtBeginning()
                    } else {
                        currentIndex = count - 1
                        positionViewAtEnd()
                        // The KDE style adds bottom padding when the last delegate is laid out.
                        Qt.callLater(() => {
                            if (ancestors.opened && list.currentIndex === list.count - 1)
                                list.positionViewAtEnd()
                        })
                    }
                    event.accepted = true
                }
            }
            delegate: C.ItemDelegate {
                required property var modelData
                required property int index
                width: ListView.view.width
                text: modelData.label
                highlighted: list.currentIndex===index
                Accessible.selected: highlighted
                onClicked: list.choose(index)
            }
        }
    }
}
