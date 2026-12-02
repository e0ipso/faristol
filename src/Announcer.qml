import QtQuick

// Speaks the accessible name of `target` through the screen reader once when the target
// appears and once each time its name changes while it is shown (JOPL-0142). Orca does not
// speak status bar or alert objects that appear, so progress, loading and error text needs
// an explicit announcement. Alerts are assertive; other roles are polite.
QtObject {
    id: announcer
    required property Item target
    readonly property string message: target.visible ? target.Accessible.name : ""
    property string spoken: ""

    function speak() {
        if (message === spoken)
            return
        spoken = message
        if (!message)
            return
        const politeness = target.Accessible.role === Accessible.AlertMessage
            ? Accessible.Assertive : Accessible.Polite
        target.Accessible.announce(message, politeness)
    }

    // Bindings that change the name and the role together settle before the announcement.
    onMessageChanged: Qt.callLater(announcer.speak)
    Component.onCompleted: speak()
}
