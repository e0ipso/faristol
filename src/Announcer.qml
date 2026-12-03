import QtQuick
import "AnnouncementQueue.js" as AnnouncementQueue

// Speaks the accessible name of `target` through the screen reader once when the target
// appears and once each time its name changes while it is shown (JOPL-0142). Orca does not
// speak status bar or alert objects that appear, so progress, loading and error text needs
// an explicit announcement. Alerts are assertive; other roles are polite. All announcers share
// one queue, which speaks messages that appear together as one announcement so that Orca 49
// and later do not drop any of them (JOPL-0200).
QtObject {
    id: announcer
    required property Item target
    readonly property string message: target.visible ? target.Accessible.name : ""
    property string spoken: ""

    function speak() {
        if (!message)
            spoken = ""
        else if (message !== spoken)
            AnnouncementQueue.request(announcer)
    }

    // Called by the queue when the announcement is sent. Returns the message to speak, or ""
    // when it was hidden or already spoken by then.
    function take() {
        if (!message || message === spoken)
            return ""
        spoken = message
        return message
    }

    function isAlert() {
        return target.Accessible.role === Accessible.AlertMessage
    }

    function announce(text, assertive) {
        target.Accessible.announce(text, assertive ? Accessible.Assertive : Accessible.Polite)
    }

    // Bindings that change the name and the role together settle before the announcement.
    onMessageChanged: Qt.callLater(announcer.speak)
    Component.onCompleted: speak()
    Component.onDestruction: AnnouncementQueue.withdraw(announcer)
}
