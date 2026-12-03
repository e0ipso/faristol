import QtQuick
import QtQuick.Controls as Controls
import QtTest
import "../src" as Folio
import "../src/AnnouncementQueue.js" as AnnouncementQueue

// Screen-reader announcements for progress, loading and error text (JOPL-0142). Orca speaks
// these only through Accessible.announce, so each message must be announced once when it
// appears or changes, assertively for errors.
TestCase {
    id: test
    name: "Announcements"
    when: windowShown

    // connectedtest.cpp exposes the harness objects as context properties.
    // qmllint disable unqualified
    readonly property var service: harnessService
    readonly property var fixture: harnessFixture
    // qmllint enable unqualified

    property var win
    readonly property string firstNoteId: "11111111111111111111111111111111"
    readonly property string secondNoteId: "44444444444444444444444444444444"
    readonly property string folderId: "22222222222222222222222222222222"

    Component { id: folio; Folio.Main {} }

    // A status or alert text with its own Announcer, as Main shows them.
    Component {
        id: statusText
        Item {
            id: status
            property string text
            property bool alert: false
            visible: false
            Accessible.role: alert ? Accessible.AlertMessage : Accessible.StatusBar
            Accessible.name: text
            Folio.Announcer { target: status }
        }
    }

    function init() {
        fixture.clearSettings()
    }

    function cleanup() {
        fixture.recordAnnouncements(false)
        if (win) {
            win.destroy()
            win = null
        }
        fixture.releaseNoteDetails(false)
    }

    function connectedNote(id, title, body) {
        return {id: id, parent_id: folderId, title: title, body: body,
                updated_time: 1711972800000, markup_language: 1, encryption_applied: 0,
                is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""}
    }

    function openWindow() {
        win = folio.createObject(test)
        verify(win)
        win.requestActivate()
        tryCompare(win, "active", true)
    }

    function connectFixture() {
        service.connectLibrary("fixture", fixture.port)
        tryCompare(win, "serviceLibrary", true)
    }

    function control(name) {
        const item = findChild(win.contentItem, name)
        verify(item, "Missing control: " + name)
        return item
    }

    function findVisibleItem(item, matches) {
        if (!item.visible)
            return null
        if (matches(item))
            return item
        for (const child of item.children) {
            const match = findVisibleItem(child, matches)
            if (match)
                return match
        }
        return null
    }

    function clickVisibleText(text, root = win.contentItem) {
        let item
        tryVerify(() => !!(item = findVisibleItem(root, child => child.text === text)), 5000, text)
        verify(waitForPolish(win), text)
        mouseClick(item)
    }

    // The announcements that speak one message, as "polite" or "assertive" entries. Messages that
    // appear together share one announcement (JOPL-0200).
    function spoken(message) {
        return fixture.announcements().filter(entry => entry.message.indexOf(message) >= 0)
            .map(entry => entry.assertive ? "assertive" : "polite")
    }

    // Lets deferred announcements run, then checks that `message` was spoken exactly as listed.
    function compareSpoken(message, expected) {
        wait(0)
        tryVerify(() => spoken(message).length >= expected.length, 2000, message)
        wait(50)
        compare(spoken(message), expected, message)
    }

    // Orca 49 and later drop an announcement that Orca handles less than 0.1 s after the previous
    // one from the same application (JOPL-0200). Messages that appear in one turn are spoken as one
    // announcement, assertive when one of them is an alert.
    function test_messagesShownTogetherAreSpokenAsOne() {
        const preview = createTemporaryObject(statusText, test.Window.contentItem, {text: "Loading note preview…"})
        const contents = createTemporaryObject(statusText, test.Window.contentItem, {text: "Loading note contents…"})
        const failure = createTemporaryObject(statusText, test.Window.contentItem, {text: "Some note contents could not be loaded.", alert: true})
        fixture.recordAnnouncements(true)
        preview.visible = true
        contents.visible = true
        failure.visible = true
        compareSpoken("Loading note preview…", ["assertive"])
        compareSpoken("Loading note contents…", ["assertive"])
        compareSpoken("Some note contents could not be loaded.", ["assertive"])
        compare(fixture.announcements().map(entry => entry.message),
                ["Loading note preview… Loading note contents… Some note contents could not be loaded."])
    }

    // A message that appears soon after another is spoken at least AnnouncementQueue.gap later.
    function test_messagesShownInTurnAreSpokenApart() {
        const preview = createTemporaryObject(statusText, test.Window.contentItem, {text: "Loading note preview…"})
        const contents = createTemporaryObject(statusText, test.Window.contentItem, {text: "Loading note contents…"})
        fixture.recordAnnouncements(true)
        preview.visible = true
        tryVerify(() => spoken("Loading note preview…").length === 1, 2000)
        contents.visible = true
        compareSpoken("Loading note contents…", ["polite"])
        compareSpoken("Loading note preview…", ["polite"])
        const times = fixture.announcements().map(entry => entry.time)
        compare(times.length, 2)
        verify(times[1] - times[0] >= AnnouncementQueue.gap, "Gap: " + (times[1] - times[0]) + " ms")
    }

    // A message that waits for its turn and is hidden before it comes is not spoken.
    function test_messageHiddenBeforeItsTurnIsNotSpoken() {
        const preview = createTemporaryObject(statusText, test.Window.contentItem, {text: "Loading note preview…"})
        const contents = createTemporaryObject(statusText, test.Window.contentItem, {text: "Loading note contents…"})
        fixture.recordAnnouncements(true)
        preview.visible = true
        tryVerify(() => spoken("Loading note preview…").length === 1, 2000)
        contents.visible = true
        wait(0)
        contents.visible = false
        wait(AnnouncementQueue.gap + 50)
        compare(spoken("Loading note contents…"), [])
        // Shown again, it is spoken once.
        contents.visible = true
        compareSpoken("Loading note contents…", ["polite"])
    }

    function test_progressIsSpokenOncePerAppearance() {
        openWindow()
        fixture.recordAnnouncements(true)
        win.pending = true
        compareSpoken("Working…", ["polite"])
        // A binding that re-evaluates to the same state speaks nothing new.
        win.pending = true
        compareSpoken("Working…", ["polite"])
        // Hiding speaks nothing; showing it again speaks it again.
        win.pending = false
        compareSpoken("Working…", ["polite"])
        win.pending = true
        compareSpoken("Working…", ["polite", "polite"])
        win.pending = false
    }

    function test_connectionErrorIsSpokenOnce() {
        openWindow()
        clickVisibleText("Connect Joplin")
        let popup = null
        for (let i = 0; i < win.contentData.length; ++i) {
            if (win.contentData[i] instanceof Controls.Dialog && win.contentData[i].title === "Connect to local Joplin")
                popup = win.contentData[i]
        }
        verify(popup)
        tryCompare(popup, "opened", true)
        fixture.recordAnnouncements(true)
        popup.problem = "Folio could not reach Joplin."
        compareSpoken("Folio could not reach Joplin.", ["assertive"])
        popup.problem = "Joplin rejected the token."
        compareSpoken("Joplin rejected the token.", ["assertive"])
        compareSpoken("Folio could not reach Joplin.", ["assertive"])
        popup.close()
    }

    function test_noteOpenErrorIsSpokenOnce() {
        fixture.reset(connectedNote(firstNoteId, "Known title", "Body"), {}, [], true)
        openWindow()
        connectFixture()
        fixture.recordAnnouncements(true)
        clickVisibleText("Fixture notebook")
        tryCompare(win, "noteOpenFailed", true)
        const error = control("noteOpenError")
        verify(error.visible)
        verify(!!error.text)
        compareSpoken(error.text, ["assertive"])
        compare(spoken("Opening note…").length <= 1, true, "Opening note… is spoken at most once")
        // The banner does not repeat the note-open error.
        compare(spoken(error.text).length, 1)
    }

    function test_searchLoadAndFailureAreSpokenOnce() {
        fixture.reset(connectedNote(firstNoteId, "Premiere handbook", "Publish after reviews are signed off."), {}, [], false)
        fixture.setSecondNote(connectedNote(secondNoteId, "Publishing checklist", "Check credits."))
        fixture.paginate()
        fixture.holdNoteDetails(secondNoteId)
        openWindow()
        connectFixture()
        tryCompare(fixture, "heldDetailCount", 1)
        fixture.recordAnnouncements(true)

        keyClick(Qt.Key_K, Qt.ControlModifier)
        const field = control("searchField")
        tryCompare(field, "activeFocus", true)
        field.text = "pre"
        field.text = "premiere"
        tryCompare(win, "query", "premiere")
        const message = control("searchLoadMessage")
        verify(message.visible)
        compareSpoken("Loading note contents…", ["polite"])

        fixture.releaseNoteDetails(true)
        tryCompare(message, "text", "Some note contents could not be loaded.")
        compareSpoken("Some note contents could not be loaded.", ["assertive"])
        compareSpoken("Loading note contents…", ["polite"])
    }

    // JOPL-0200 in the window: a search whose selected result and note contents both still load
    // shows both messages in one turn. Orca 49.7 dropped the second of two separate announcements,
    // so Folio speaks them as one.
    function test_searchPreviewAndContentsLoadingAreSpokenAsOne() {
        fixture.reset(connectedNote(firstNoteId, "Premiere handbook", "Publish after reviews are signed off."), {}, [], false)
        fixture.setSecondNote(connectedNote(secondNoteId, "Publishing checklist", "Check credits."))
        fixture.paginate()
        fixture.holdNoteDetails(secondNoteId)
        openWindow()
        connectFixture()
        tryCompare(fixture, "heldDetailCount", 1)
        fixture.recordAnnouncements(true)

        keyClick(Qt.Key_K, Qt.ControlModifier)
        const field = control("searchField")
        tryCompare(field, "activeFocus", true)
        field.text = "publishing"
        tryCompare(win, "query", "publishing")
        compare(win.selectedSearchResult.id, secondNoteId)
        verify(control("searchLoadMessage").visible)
        verify(control("searchPreviewLoading").visible)
        compareSpoken("Loading note contents…", ["polite"])
        compare(fixture.announcements().map(entry => entry.message),
                ["Loading note preview… Loading note contents…"])
    }

    function test_previewLoadingAndErrorAreSpoken() {
        fixture.reset(connectedNote(firstNoteId, "Draft one", "The original draft."), {}, [], false)
        fixture.setSecondNote(connectedNote(secondNoteId, "Draft two", "The revised draft."))
        fixture.paginate()
        openWindow()
        connectFixture()
        tryCompare(win, "searchState", "complete")
        fixture.holdNoteDetails(secondNoteId)
        fixture.recordAnnouncements(true)

        keyClick(Qt.Key_K, Qt.ControlModifier)
        const field = control("searchField")
        tryCompare(field, "activeFocus", true)
        field.text = "draft"
        tryCompare(win, "query", "draft")
        compare(win.selectedSearchResult.id, secondNoteId)
        tryCompare(fixture, "heldDetailCount", 1)
        verify(control("searchPreviewLoading").visible)
        compareSpoken("Loading note preview…", ["polite"])

        fixture.releaseNoteDetails(true)
        const error = control("searchPreviewError")
        tryCompare(error, "visible", true)
        compareSpoken(error.text, ["assertive"])
    }
}
