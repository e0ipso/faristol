import QtQuick
import QtQuick.Controls as C
import QtQuick.Layouts
import QtMultimedia
import org.kde.kirigami as K

// A video attachment with the controls of an HTML video player (JOPL-0129): play and pause, a
// seek bar, the time, mute and volume. Every control takes keyboard focus; the seek and volume
// bars move with the arrow keys. The video starts only when the reader asks for it.
Rectangle {
    id: video
    objectName: "noteVideo"
    required property NoteStyle noteStyle
    // A ready Library.resource() entry of kind "video".
    required property var resource
    // True for the moment Main.refreshIcons() clears icons, so they load again from a new theme.
    property bool refreshingIcons: false

    readonly property string name: resource.title ?? ""
    readonly property alias player: player
    readonly property bool playing: player.playbackState === MediaPlayer.PlayingState
    readonly property alias playButton: playButton
    readonly property alias seekBar: seekBar
    readonly property alias volumeBar: volumeBar
    readonly property alias muteButton: muteButton

    // mm:ss, or h:mm:ss for an hour or more.
    function timeText(milliseconds: real): string {
        const total = Math.max(0, Math.floor(milliseconds / 1000))
        const seconds = String(total % 60).padStart(2, "0")
        const minutes = Math.floor(total / 60) % 60
        const hours = Math.floor(total / 3600)
        return hours ? hours + ":" + String(minutes).padStart(2, "0") + ":" + seconds : minutes + ":" + seconds
    }
    function iconFor(name: string): string {
        return refreshingIcons ? "" : name
    }
    function toggle() {
        if (playing)
            player.pause()
        else
            player.play()
    }

    implicitHeight: column.implicitHeight + 2 * border.width
    color: noteStyle.videoBackground
    border.width: 1
    border.color: noteStyle.attachmentBorder
    radius: noteStyle.attachmentRadius
    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Video %1").arg(name)

    MediaPlayer {
        id: player
        source: video.resource.source ?? ""
        videoOutput: output
        audioOutput: AudioOutput {
            id: audio
        }
    }

    ColumnLayout {
        id: column
        x: video.border.width
        y: video.border.width
        width: parent.width - 2 * video.border.width
        spacing: 0
        VideoOutput {
            id: output
            objectName: "noteVideoOutput"
            readonly property real ratio: sourceRect.width > 0 ? sourceRect.height / sourceRect.width : 9 / 16
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(width * ratio, video.noteStyle.videoMaxHeight)
            fillMode: VideoOutput.PreserveAspectFit
            Accessible.ignored: true
            // A click on the picture plays or pauses, as in a web page.
            TapHandler {
                onTapped: video.toggle()
            }
            // A play sign on a disc of the window colour, so it reads on any picture.
            Rectangle {
                anchors.centerIn: parent
                visible: !video.playing
                width: K.Units.iconSizes.huge + 2 * K.Units.largeSpacing
                height: width
                radius: width / 2
                color: Qt.alpha(K.Theme.backgroundColor, 0.8)
                K.Icon {
                    anchors.centerIn: parent
                    source: video.iconFor("media-playback-start")
                    implicitWidth: K.Units.iconSizes.huge
                    implicitHeight: K.Units.iconSizes.huge
                }
                Accessible.ignored: true
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: K.Units.smallSpacing
            spacing: K.Units.smallSpacing
            C.ToolButton {
                id: playButton
                objectName: "noteVideoPlay"
                display: C.AbstractButton.IconOnly
                focusPolicy: Qt.StrongFocus
                text: video.playing ? qsTr("Pause") : qsTr("Play")
                icon.name: video.iconFor(video.playing ? "media-playback-pause" : "media-playback-start")
                Accessible.name: video.playing ? qsTr("Pause %1").arg(video.name) : qsTr("Play %1").arg(video.name)
                C.ToolTip.text: text
                C.ToolTip.visible: hovered
                onClicked: video.toggle()
            }
            C.Slider {
                id: seekBar
                objectName: "noteVideoSeek"
                Layout.fillWidth: true
                focusPolicy: Qt.StrongFocus
                from: 0
                to: Math.max(1, player.duration)
                value: player.position
                // Ten steps for a short video, five seconds for a long one.
                stepSize: Math.max(100, Math.min(5000, player.duration / 10))
                // A media bar has no tick marks.
                K.StyleHints.tickMarkStepSize: -1
                enabled: player.seekable
                Accessible.name: qsTr("Seek")
                onMoved: player.setPosition(value)
            }
            C.Label {
                objectName: "noteVideoTime"
                textFormat: Text.PlainText
                font.features: {"tnum": 1}
                color: video.noteStyle.attachmentSecondaryText
                text: qsTr("%1 / %2").arg(video.timeText(player.position)).arg(video.timeText(player.duration))
            }
            C.ToolButton {
                id: muteButton
                objectName: "noteVideoMute"
                display: C.AbstractButton.IconOnly
                focusPolicy: Qt.StrongFocus
                checkable: true
                checked: audio.muted
                text: audio.muted ? qsTr("Unmute") : qsTr("Mute")
                icon.name: video.iconFor(audio.muted || audio.volume === 0 ? "audio-volume-muted" : "audio-volume-high")
                C.ToolTip.text: text
                C.ToolTip.visible: hovered
                onToggled: audio.muted = checked
            }
            C.Slider {
                id: volumeBar
                objectName: "noteVideoVolume"
                Layout.preferredWidth: 5 * K.Units.gridUnit
                focusPolicy: Qt.StrongFocus
                from: 0
                to: 1
                stepSize: 0.1
                K.StyleHints.tickMarkStepSize: -1
                value: audio.volume
                Accessible.name: qsTr("Volume")
                onMoved: audio.volume = value
            }
        }
    }
}
