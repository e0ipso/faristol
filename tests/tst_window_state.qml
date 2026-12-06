import QtQuick
import QtTest
import "../src" as Faristol

// connectedtest.cpp points QSettings at a disposable directory, so these tests never touch real preferences.
TestCase {
    id: test
    name: "WindowState"
    when: windowShown

    // qmllint disable unqualified
    readonly property var fixture: harnessFixture
    // qmllint enable unqualified

    property var win

    Component { id: faristol; Faristol.Main {} }

    function init() {
        fixture.clearSettings()
    }

    function cleanup() {
        if (win)
            win.destroy()
        win = null
        wait(0)
    }

    function open() {
        win = faristol.createObject(test)
        verify(win)
    }

    function restart() {
        win.destroy()
        win = null
        wait(0)
        open()
    }

    function stored(key) {
        return fixture.settingsValues()["Window/" + key]
    }

    function expectedLength(length, minimum, available) {
        return Math.max(minimum, Math.min(length, available))
    }

    function test_storedSizeIsRestored() {
        fixture.setSetting("Window/width", 760)
        fixture.setSetting("Window/height", 540)
        open()
        compare(win.width, expectedLength(760, win.minimumWidth, win.Screen.desktopAvailableWidth))
        compare(win.height, expectedLength(540, win.minimumHeight, win.Screen.desktopAvailableHeight))
        compare(win.visibility, Window.Windowed)
    }

    // QSettings reads an INI file back as strings after a real restart.
    function test_storedStateAsText() {
        fixture.setSetting("Window/width", "760")
        fixture.setSetting("Window/height", "540")
        fixture.setSetting("Window/maximized", "true")
        open()
        tryCompare(win, "visibility", Window.Maximized)
        win.visibility = Window.Windowed
        tryCompare(win, "width", expectedLength(760, win.minimumWidth, win.Screen.desktopAvailableWidth))
        tryCompare(win, "height", expectedLength(540, win.minimumHeight, win.Screen.desktopAvailableHeight))
    }

    function test_resizeSurvivesRestart() {
        open()
        win.width = 750
        win.height = 530
        tryVerify(() => Number(stored("width")) === 750 && Number(stored("height")) === 530, 5000)
        compare(String(stored("maximized")), "false")
        restart()
        compare(win.width, expectedLength(750, win.minimumWidth, win.Screen.desktopAvailableWidth))
        compare(win.height, expectedLength(530, win.minimumHeight, win.Screen.desktopAvailableHeight))
        compare(win.visibility, Window.Windowed)
    }

    function test_maximizeSurvivesRestart() {
        open()
        win.width = 750
        win.height = 530
        tryVerify(() => Number(stored("width")) === 750, 5000)
        win.visibility = Window.Maximized
        tryVerify(() => String(stored("maximized")) === "true", 5000)
        // The maximized size never replaces the windowed size.
        compare(Number(stored("width")), 750)
        compare(Number(stored("height")), 530)
        restart()
        tryCompare(win, "visibility", Window.Maximized)
        win.visibility = Window.Windowed
        tryCompare(win, "width", expectedLength(750, win.minimumWidth, win.Screen.desktopAvailableWidth))
        tryCompare(win, "height", expectedLength(530, win.minimumHeight, win.Screen.desktopAvailableHeight))
    }

    function test_closingImmediatelyKeepsTheLastSize() {
        open()
        win.width = 745
        win.height = 525
        restart()
        compare(win.width, expectedLength(745, win.minimumWidth, win.Screen.desktopAvailableWidth))
        compare(win.height, expectedLength(525, win.minimumHeight, win.Screen.desktopAvailableHeight))
    }

    function test_invalidStoredSizeUsesDefault_data() {
        return [
            {tag: "missing", width: undefined, height: undefined},
            {tag: "width missing", width: undefined, height: 540},
            {tag: "height missing", width: 760, height: undefined},
            {tag: "zero", width: 0, height: 0},
            {tag: "negative", width: -760, height: 540},
            {tag: "text", width: "wide", height: "tall"},
            {tag: "empty text", width: "", height: ""},
            {tag: "boolean", width: true, height: 540},
            {tag: "infinite", width: "Infinity", height: 540}
        ]
    }

    function test_invalidStoredSizeUsesDefault(data) {
        if (data.width !== undefined)
            fixture.setSetting("Window/width", data.width)
        if (data.height !== undefined)
            fixture.setSetting("Window/height", data.height)
        fixture.setSetting("Window/maximized", "joplin")
        open()
        compare(win.width, 1240)
        compare(win.height, 812)
        compare(win.visibility, Window.Windowed)
    }

    function test_storedSizeIsClamped_data() {
        return [
            {tag: "below minimum", width: 100, height: 100},
            {tag: "beyond the screen", width: 100000, height: 100000}
        ]
    }

    function test_storedSizeIsClamped(data) {
        fixture.setSetting("Window/width", data.width)
        fixture.setSetting("Window/height", data.height)
        open()
        const availableWidth = win.Screen.desktopAvailableWidth
        const availableHeight = win.Screen.desktopAvailableHeight
        verify(availableWidth > 0 && availableHeight > 0)
        compare(win.width, expectedLength(data.width, win.minimumWidth, availableWidth))
        compare(win.height, expectedLength(data.height, win.minimumHeight, availableHeight))
        verify(win.width >= win.minimumWidth && win.height >= win.minimumHeight)
        if (availableWidth >= win.minimumWidth)
            verify(win.width <= availableWidth)
        if (availableHeight >= win.minimumHeight)
            verify(win.height <= availableHeight)
    }
}
