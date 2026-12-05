import QtQuick
import QtTest
import "../src" as Faristol
import "../src/Sample.js" as Sample

// The app opens Main through WindowStartup (JOPL-0229): a small progress window shows at once
// and Main builds in slices, so the event loop keeps running until Main replaces it.
TestCase {
    id: test
    name: "Startup"
    when: windowShown

    // connectedtest.cpp exposes the harness objects as context properties.
    // qmllint disable unqualified
    readonly property var startup: harnessStartup
    // qmllint enable unqualified

    property var win: null
    property string startupError
    property int ticks: 0

    Component { id: faristol; Faristol.Main { fixtureBooks: Sample.books; fixtureNotes: Sample.notes() } }
    Component { id: progressWindow; Faristol.StartupProgress {} }

    Connections {
        target: test.startup
        function onReady(window) { test.win = window }
        function onFailed(errors) { test.startupError = errors }
    }

    // Runs while Main builds; it runs only when the build gives the event loop a turn.
    Timer { id: ticker; interval: 5; repeat: true; onTriggered: ++test.ticks }

    function cleanup() {
        ticker.stop()
        if (win)
            win.destroy()
        win = null
        startupError = ""
        tryVerify(() => !startup.running, 20000)
    }

    function start() {
        ticks = 0
        ticker.start()
        verify(startup.start(progressWindow, faristol, test), "The startup begins")
    }

    function test_progressShowsUntilMainIsBuilt() {
        start()
        const progress = startup.progressWindow
        verify(progress, "The progress window exists")
        verify(progress.visible, "The progress window shows at once")
        compare(progress.objectName, "startupProgress")
        const status = findChild(progress.contentItem, "startupProgressText")
        compare(status.Accessible.role, Accessible.StatusBar)
        compare(status.Accessible.name, "Opening Faristol…")
        verify(!startup.start(progressWindow, faristol, test), "A second start waits for the first")
        verify(!win, "Main is not built at once")
        tryVerify(() => !!win || !!startupError, 30000, "Main is built")
        compare(startupError, "")
        verify(ticks > 1, "The event loop ran " + ticks + " times while Main built")
        verify(win.visible, "Main shows")
        verify(findChild(win.contentItem, "shelf"), "Main is complete")
        tryVerify(() => win.books.count > 0, 10000, "Main opens the library")
        tryVerify(() => !startup.progressWindow, 5000, "The progress window closes")
        verify(!startup.running)
    }

    function test_mainBuildsAgainAfterClosing() {
        start()
        tryVerify(() => !!win, 30000, "Main is built")
        win.destroy()
        win = null
        wait(0)
        start()
        verify(startup.progressWindow?.visible, "The progress window shows again")
        tryVerify(() => !!win, 30000, "Main is built again")
        verify(win.visible)
        tryVerify(() => !startup.progressWindow, 5000)
    }
}
