pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as C
import QtQuick.Layouts
import org.kde.kirigami as K

// Finds text in the editor's current, unsaved body (JOPL-0048). The search reads the text the
// editor shows, so it never changes the document, its undo history or the saved Markdown. The
// current match is the editor's selection; the editor draws the other matches from `matches`.
// Enter and F3 go to the next match, Shift+Enter and Shift+F3 to the previous one, and Escape
// closes the bar and returns the focus to the editor.
RowLayout {
    id: bar
    // The editing surface to search. It shows the current match as its selection.
    required property C.TextArea area
    // Main clears icon names for a moment to reload them after a theme change.
    property bool hideIcons: false
    // Whether the bar is shown. Its parent can hide it, so `visible` does not tell.
    property bool opened: false
    property bool caseSensitive: false
    // Each match as {start, end} text positions in the editor, in document order.
    property var matches: []
    // The index in `matches` of the selected match, or -1.
    property int current: -1
    // For a long body that the editor shows in a window (JOPL-0216): an object with
    // outsideMatches(term, caseSensitive), which returns {before, after}, the matches outside the
    // window, and showMatch(term, caseSensitive, index, windowMatches), which moves the window to the
    // match `index` of all of them. Null otherwise.
    property var outside: null
    property int matchesBefore: 0
    property int matchesAfter: 0
    // All the matches of the body, and the index among them of the selected match, or -1.
    readonly property int total: bar.matchesBefore + bar.matches.length + bar.matchesAfter
    readonly property int currentOfAll: bar.current >= 0 ? bar.matchesBefore + bar.current : -1
    // Where the search starts when the term changes: the caret or selection when the bar opened.
    property int origin: 0
    readonly property alias field: findField
    // The match from start to end is selected and should be scrolled into view.
    signal reveal(int start, int end)
    readonly property string status: !findField.text ? ""
        : !bar.total ? qsTr("No matches")
        : bar.current >= 0 ? qsTr("%1 of %2").arg(bar.currentOfAll + 1).arg(bar.total)
        : bar.total === 1 ? qsTr("1 match") : qsTr("%1 matches").arg(bar.total)

    visible: bar.opened
    spacing: K.Units.smallSpacing
    Accessible.role: Accessible.ToolBar
    Accessible.name: qsTr("Find in note")

    // Shows the bar with the focus in its field. A selection on one line becomes the search term.
    function open() {
        const selected = bar.area.selectedText
        bar.origin = bar.area.selectionStart
        bar.opened = true
        if (bar.area.activeFocus && selected && !bar.multiline(selected))
            findField.text = selected
        findField.forceActiveFocus(Qt.ShortcutFocusReason)
        findField.selectAll()
        bar.refresh(false)
    }
    // Hides the bar and gives the focus back to the editor. The current match stays selected.
    function close() {
        if (!bar.opened)
            return
        const focused = bar.within(bar.Window.activeFocusItem)
        bar.opened = false
        bar.matches = []
        bar.matchesBefore = 0
        bar.matchesAfter = 0
        bar.current = -1
        if (focused)
            bar.area.forceActiveFocus()
    }
    function next() {
        bar.step(1)
    }
    function previous() {
        bar.step(-1)
    }

    // Whether text holds a line or paragraph break, including U+2028 and U+2029.
    function multiline(text: string): bool {
        return /[\n\r]/.test(text) || text.indexOf(String.fromCharCode(0x2028)) >= 0
            || text.indexOf(String.fromCharCode(0x2029)) >= 0
    }
    function within(item: Item): bool {
        for (let parent = item; parent; parent = parent.parent) {
            if (parent === bar)
                return true
        }
        return false
    }
    function iconFor(name: string): string {
        return bar.hideIcons ? "" : name
    }
    function withShortcut(label: string, shortcut: Shortcut): string {
        return shortcut?.nativeText ? qsTr("%1 (%2)").arg(label).arg(shortcut.nativeText) : label
    }

    // The text lowercased one UTF-16 unit at a time, so positions match the original text.
    function folded(text: string): string {
        const lower = text.toLowerCase()
        if (lower.length === text.length)
            return lower
        let result = ""
        for (let index = 0; index < text.length; ++index) {
            const character = text[index].toLowerCase()
            result += character.length === 1 ? character : text[index]
        }
        return result
    }
    // The non-overlapping occurrences of term in text.
    function search(text: string, term: string, caseSensitive: bool): var {
        const haystack = caseSensitive ? text : bar.folded(text)
        const needle = caseSensitive ? term : bar.folded(term)
        const found = []
        for (let index = haystack.indexOf(needle); index >= 0; index = haystack.indexOf(needle, index + needle.length))
            found.push({start: index, end: index + needle.length})
        return found
    }
    // Finds the term again. A new term or option selects the first match from the origin; an edit
    // of the note keeps the selection and only tells whether it is still a match.
    function refresh(fromOrigin: bool) {
        if (!bar.opened)
            return
        bar.matches = findField.text ? bar.search(bar.area.text, findField.text, bar.caseSensitive) : []
        const outside = bar.outside && findField.text ? bar.outside.outsideMatches(findField.text, bar.caseSensitive) : null
        bar.matchesBefore = outside ? outside.before : 0
        bar.matchesAfter = outside ? outside.after : 0
        if (!fromOrigin) {
            bar.current = bar.matches.findIndex(match => match.start === bar.area.selectionStart
                                                && match.end === bar.area.selectionEnd)
            return
        }
        const index = bar.matches.findIndex(match => match.start >= bar.origin)
        if (index >= 0)
            bar.show(index)
        else if (bar.total)
            bar.showOfAll(bar.matchesAfter ? bar.matchesBefore + bar.matches.length : 0)
        else {
            bar.current = -1
            bar.area.cursorPosition = Math.min(bar.origin, bar.area.length)
        }
    }
    function step(direction: int) {
        const count = bar.matches.length
        const total = bar.total
        if (!total)
            return
        let index = bar.currentOfAll
        if (index >= 0)
            index = (index + direction + total) % total
        else if (direction > 0) {
            const next = bar.matches.findIndex(match => match.start >= bar.area.selectionEnd)
            index = next >= 0 ? bar.matchesBefore + next : bar.matchesAfter ? bar.matchesBefore + count : 0
        } else {
            let previous = count - 1
            while (previous >= 0 && bar.matches[previous].end > bar.area.selectionStart)
                --previous
            index = previous >= 0 ? bar.matchesBefore + previous : bar.matchesBefore ? bar.matchesBefore - 1 : total - 1
        }
        bar.showOfAll(index)
    }
    // Selects the match `index` of all the body's matches, and moves the editor's window to it first
    // when it is outside.
    function showOfAll(index: int) {
        const inWindow = index - bar.matchesBefore
        if (inWindow >= 0 && inWindow < bar.matches.length) {
            bar.show(inWindow)
            return
        }
        if (!bar.outside || !bar.outside.showMatch(findField.text, bar.caseSensitive, index, bar.matches.length))
            return
        // The window's text changed, which found the matches again.
        bar.refresh(false)
        const moved = index - bar.matchesBefore
        if (moved >= 0 && moved < bar.matches.length)
            bar.show(moved)
    }
    function show(index: int) {
        const match = bar.matches[index]
        // Selecting can restyle the text, which refreshes the matches, so the index is set after.
        bar.area.select(match.start, match.end)
        bar.current = index
        bar.reveal(match.start, match.end)
    }

    Connections {
        target: bar.area
        function onTextChanged() {
            bar.refresh(false)
        }
    }
    onCaseSensitiveChanged: bar.refresh(true)

    Shortcut {
        id: nextShortcut
        sequences: [StandardKey.FindNext]
        enabled: bar.opened
        onActivated: bar.next()
    }
    Shortcut {
        id: previousShortcut
        sequences: [StandardKey.FindPrevious]
        enabled: bar.opened
        onActivated: bar.previous()
    }

    component BarButton: C.ToolButton {
        id: button
        property Shortcut shortcut: null
        property string iconName
        display: C.AbstractButton.IconOnly
        focusPolicy: Qt.StrongFocus
        icon.name: bar.iconFor(button.iconName)
        C.ToolTip.text: bar.withShortcut(button.text, button.shortcut)
        C.ToolTip.visible: button.hovered || button.visualFocus
        C.ToolTip.delay: K.Units.toolTipDelay
    }

    K.SearchField {
        id: findField
        objectName: "findField"
        Layout.fillWidth: true
        Layout.minimumWidth: K.Units.gridUnit * 4
        autoAccept: false
        // The editor's Shortcut opens the bar; the field must not take Ctrl+F for itself.
        focusSequences: []
        placeholderText: qsTr("Find in note…")
        Accessible.name: qsTr("Find in note")
        Accessible.description: bar.status
        onTextChanged: bar.refresh(true)
        // Escape closes the bar here, before the window's Escape shortcut can cancel the draft.
        Keys.onShortcutOverride: event => event.accepted = event.key === Qt.Key_Escape
        Keys.onEscapePressed: bar.close()
        Keys.onReturnPressed: event => bar.step(event.modifiers & Qt.ShiftModifier ? -1 : 1)
        Keys.onEnterPressed: event => bar.step(event.modifiers & Qt.ShiftModifier ? -1 : 1)
    }
    C.Label {
        id: statusLabel
        objectName: "findStatus"
        visible: !!text
        text: bar.status
        textFormat: Text.PlainText
        color: findField.text && !bar.total ? K.Theme.negativeTextColor : K.Theme.textColor
        Accessible.role: Accessible.StatusBar
        Accessible.name: text
    }
    Announcer {
        target: statusLabel
    }
    BarButton {
        objectName: "findPrevious"
        text: qsTr("Previous match")
        iconName: "go-up-search"
        shortcut: previousShortcut
        enabled: bar.total > 0
        onClicked: bar.previous()
    }
    BarButton {
        objectName: "findNext"
        text: qsTr("Next match")
        iconName: "go-down-search"
        shortcut: nextShortcut
        enabled: bar.total > 0
        onClicked: bar.next()
    }
    BarButton {
        objectName: "findCase"
        text: qsTr("Match case")
        iconName: "format-text-uppercase"
        checkable: true
        checked: bar.caseSensitive
        Accessible.checkable: true
        Accessible.checked: checked
        onToggled: bar.caseSensitive = checked
    }
    BarButton {
        objectName: "findClose"
        text: qsTr("Close find")
        iconName: "dialog-close"
        Keys.onShortcutOverride: event => event.accepted = event.key === Qt.Key_Escape
        Keys.onEscapePressed: bar.close()
        onClicked: bar.close()
    }
}
