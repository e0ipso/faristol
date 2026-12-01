import QtQuick
import QtQuick.Controls as C
import QtQuick.Layouts

Item {
    id: bar
    required property var trail
    signal navigate(var notebook)
    implicitHeight: 40
    readonly property real labelLimit: Math.min(196, Math.max(75, width - 58))
    readonly property var segments: {
        const labels = trail.map(book => Math.min(labelLimit, metrics.advanceWidth(book.label) + 24))
        const full = labels.reduce((sum, w) => sum + w + 17, -17)
        if (full <= width || trail.length < 2)
            return trail
        let first = trail.length - 1
        let space = width - 49 - labels[first]
        while (first > 1 && space >= labels[first-1] + 17) {
            --first
            space -= labels[first] + 17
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
            width: visible ? 32 : 0
            anchors.verticalCenter: parent.verticalCenter
            text: "…"
            Accessible.name: qsTr("Show notebook path")
            C.ToolTip.text: Accessible.name
            C.ToolTip.visible: hovered
            onClicked: ancestors.open()
        }
        Repeater {
            model: bar.segments.filter(segment => segment !== null)
            Row {
                required property var modelData
                required property int index
                height: strip.height
                C.Label {
                    visible: index > 0 || overflow.visible
                    width: visible ? 17 : 0
                    anchors.verticalCenter: parent.verticalCenter
                    text: "›"
                    horizontalAlignment: Text.AlignHCenter
                }
                C.ToolButton {
                    width: Math.min(bar.labelLimit,metrics.advanceWidth(text)+24)
                    anchors.verticalCenter: parent.verticalCenter
                    text: modelData.label
                    Accessible.name: text
                    contentItem: C.Label {
                        text: parent.text
                        elide: Text.ElideRight
                        font.bold: modelData.id === bar.trail[bar.trail.length-1]?.id
                        verticalAlignment: Text.AlignVCenter
                        horizontalAlignment: Text.AlignHCenter
                    }
                    C.ToolTip.text: text
                    C.ToolTip.visible: hovered && contentItem.truncated
                    onClicked: bar.navigate(modelData)
                }
            }
        }
    }
    C.Popup {
        id: ancestors
        y: bar.height
        width: Math.min(380,bar.Window.window.width-40)
        height: Math.min(list.contentHeight+topPadding+bottomPadding,bar.Window.window.height*.60)
        focus: true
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
                const b=bar.trail[index]
                ancestors.close()
                if(b)bar.navigate(b)
            }
            Keys.onReturnPressed: choose(currentIndex)
            Keys.onEnterPressed: choose(currentIndex)
            Keys.onPressed: event => {
                if(event.key === Qt.Key_Home || event.key === Qt.Key_End){
                    currentIndex = event.key === Qt.Key_Home ? 0 : count-1
                    event.accepted = true
                }
            }
            delegate: C.ItemDelegate {
                required property var modelData
                required property int index
                width: ListView.view.width
                text: modelData.label
                highlighted: list.currentIndex===index
                onClicked: list.choose(index)
            }
        }
    }
}
