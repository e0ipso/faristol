.pragma library

// The one queue that every Announcer in a QML engine sends its messages through (JOPL-0200).
// Orca 49 and later ignore an announcement that Orca handles less than 0.1 seconds after the
// previous one from the same application. When Orca is busy, it can handle two announcements
// sent apart almost at once, so spacing alone is not enough. The queue therefore sends all
// messages that wait together, such as those that appear in the same event-loop turn, as one
// announcement, and keeps announcements at least `gap` milliseconds apart.
const gap = 250

const waiting = []
let lastTime = -Infinity
let timer = null

// Asks for `announcer`'s message to be spoken in the next announcement. An announcer waits in
// the queue at most once; its message is read when the announcement is sent.
function request(announcer) {
    if (waiting.indexOf(announcer) < 0)
        waiting.push(announcer)
    if (!timer || !timer.running)
        schedule(Math.max(0, lastTime + gap - Date.now()))
}

// Removes `announcer` from the queue, for example when it is destroyed.
function withdraw(announcer) {
    const index = waiting.indexOf(announcer)
    if (index >= 0)
        waiting.splice(index, 1)
}

// Speaks the waiting messages in one announcement, in the order they were requested. It is
// assertive when one of them is an alert, and comes from that alert's announcer.
function flush() {
    const delay = lastTime + gap - Date.now()
    if (delay > 0) {
        schedule(delay)
        return
    }
    const messages = []
    let speaker = null
    let assertive = false
    for (const announcer of waiting.splice(0)) {
        const message = announcer.take()
        if (!message)
            continue
        messages.push(message)
        const alert = announcer.isAlert()
        if (!speaker || (alert && !assertive))
            speaker = announcer
        assertive = assertive || alert
    }
    if (!speaker)
        return
    speaker.announce(messages.join(" "), assertive)
    lastTime = Date.now()
}

// A zero delay still waits for the event loop, so the other messages of this turn join in.
function schedule(delay) {
    if (!timer) {
        timer = Qt.createComponent("QtQuick", "Timer").createObject(null)
        timer.triggered.connect(flush)
    }
    timer.interval = delay
    timer.restart()
}
