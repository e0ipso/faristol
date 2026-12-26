import QtQuick
import QtQuick.Controls as Controls
import QtTest
import com.canpicasoft.faristol.library
import org.kde.kirigami as K
import "../src" as Faristol
import "../src/NotebookArtwork.js" as NotebookArtwork
import "../src/Sample.js" as Sample

TestCase {
    id: test
    name: "NotebookNavigation"
    when: windowShown

    // connectedtest.cpp exposes the harness objects as context properties.
    // qmllint disable unqualified
    readonly property var fixture: harnessFixture
    // qmllint enable unqualified

    property var win
    Component { id: faristol; Faristol.Main {} }

    function openWindow(properties) {
        win = faristol.createObject(test, properties)
        verify(win)
        win.requestActivate()
        tryCompare(win, "active", true)
    }

    // Each window starts from the default size: a size stored by an earlier test would change the layout.
    function init() {
        fixture.clearSettings()
    }

    function cleanup() {
        if (win) {
            win.destroy()
            win = null
        }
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

    function visibleItem(matches, description, root = win.contentItem) {
        let item
        tryVerify(() => !!(item = findVisibleItem(root, matches)), 5000, description)
        verify(waitForPolish(win), description)
        return item
    }

    function sidebarEntry(id, view) {
        return visibleItem(item => item.row?.folder?.id === id || item.row?.note?.id === id, id, view)
    }

    function clickSidebarEntry(id, view) {
        view.positionViewAtIndex(win.sidebarIndex(id), ListView.Contain)
        mouseClick(sidebarEntry(id, view))
    }

    function plural(count, singular, several) {
        return count + " " + (count === 1 ? singular : several)
    }

    function test_coverCountsAreAccessible() {
        const notes = Sample.notes()
        openWindow({fixtureBooks: Sample.books, fixtureNotes: notes})
        const noteCount = id => notes.filter(note => note.parent_id === id).length
        const workNotes = plural(noteCount("work"), "note", "notes")
        const digitalNotes = plural(noteCount("digital"), "note", "notes")
        const covers = [
            {id: "work", parts: ["1 notebook", workNotes]},
            {id: "digital", parts: [digitalNotes]}
        ]
        for (const expected of covers) {
            const cover = visibleItem(item => item.modelData?.id === expected.id && item.artwork, expected.id + " cover")
            compare(cover.Accessible.description, expected.parts.join(", "), expected.id + " accessible counts")
            compare(findChild(cover, "coverCounts").text, expected.parts.join("   ·   "), expected.id + " visible counts")
        }
    }

    function expectHeading(item, text) {
        compare(item.text, text)
        compare(item.Accessible.role, Accessible.Heading, text + " is a heading")
        compare(item.Accessible.name, text)
    }

    function test_titlesAreHeadings() {
        openWindow({fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        expectHeading(visibleItem(item => item.objectName === "shelfTitle", "Shelf title"), "Notebooks")
        const notebooks = Sample.books.filter(book => !book.parent_id).length
        expectHeading(visibleItem(item => item.objectName === "notebooksHeading", "Notebooks label"),
                      notebooks + " notebooks")
        win.openBook(win.byId.get("bravo"))
        tryVerify(() => win.book?.id === "bravo")
        const sidebarHeading = visibleItem(item => item.objectName === "sidebarHeading", "Sidebar group heading")
        expectHeading(sidebarHeading, sidebarHeading.text)
        verify(sidebarHeading.text.length > 0)
    }

    function test_mixedBravo() {
        const notes = Sample.notes()
        // Keep the sample notes and give the Procedures sidebar enough rows to scroll. Their update
        // times sit between "gate" and "sso", so the default newest-first order (JOPL-0135) lists
        // them after "gate".
        const extra = Array.from({length: 24}, (_, index) => ({
            id: "procedure-" + index, parent_id: "proc", title: "Procedure " + index,
            body: "Additional procedure.", markup_language: 1, updated_time: notes[0].updated_time - 1000 * (index + 1)
        }))
        notes.splice(1, 0, ...extra)
        openSizedWindow({height: 510, fixtureBooks: Sample.books, fixtureNotes: notes})

        const work = shelfCover("work")
        win.reveal(findChild(win.contentItem, "shelfList"), work)
        verify(waitForPolish(win))
        mouseClick(work)
        tryVerify(() => win.book?.id === "work")
        const sidebar = visibleItem(item => item.objectName === "sidebarList", "Notebook sidebar")
        clickSidebarEntry("bravo", sidebar)
        tryVerify(() => win.book?.id === "bravo")
        compare(sidebarEntry("proc", sidebar).text, "Procedures")
        compare(sidebarEntry("tickets", sidebar).text, "Tickets")
        const handoff = sidebarEntry("handoff", sidebar)
        compare(handoff.text, "Project handoff")
        // The row icon shows the kind; assistive technology gets the same kind as text.
        verify(sidebarEntry("proc", sidebar).icon.name.includes("folder"))
        compare(sidebarEntry("proc", sidebar).Accessible.description, "Notebook")
        verify(handoff.icon.name.includes("document"))
        compare(handoff.Accessible.description, "Note")
        clickSidebarEntry("handoff", sidebar)
        tryVerify(() => win.current?.id === "handoff")
        compare(win.book.id, "bravo")
        verify(handoff.highlighted)
        verify(handoff.Accessible.selected, "The open note's row is selected for assistive technology")

        clickSidebarEntry("proc", sidebar)
        tryVerify(() => win.book?.id === "proc" && win.current?.id === "gate")
        verify(sidebarEntry("gate", sidebar).highlighted)
        verify(sidebarEntry("gate", sidebar).Accessible.selected)
        const scrollBar = sidebar.Controls.ScrollBar.vertical
        tryCompare(scrollBar, "visible", true)
        const trackHeight = scrollBar.height - scrollBar.topPadding - scrollBar.bottomPadding
        const thumbY = scrollBar.topPadding + trackHeight * scrollBar.visualSize / 2
        mouseDrag(scrollBar, scrollBar.width / 2, thumbY, 0, scrollBar.height - thumbY - 1)
        tryVerify(() => sidebar.atYEnd)
        verify(sidebar.contentY > sidebar.originY)
        sidebar.positionViewAtIndex(win.sidebarIndex("sso"), ListView.Contain)
        verify(waitForPolish(win))
        const scrolled = sidebar.contentY
        const sso = sidebarEntry("sso", sidebar)
        const cache = sidebarEntry("cache", sidebar)
        mouseClick(sso)
        tryVerify(() => win.current?.id === "sso")
        verify(sso.highlighted)
        verify(!cache.highlighted)
        verify(sso.Accessible.selected, "The open note's row is selected for assistive technology")
        verify(!cache.Accessible.selected, "Other rows are not selected for assistive technology")
        fuzzyCompare(sidebar.contentY, scrolled, 1)
        mouseClick(cache)
        tryVerify(() => win.current?.id === "cache")
        verify(!sso.highlighted)
        verify(cache.highlighted)
        verify(!sso.Accessible.selected)
        verify(cache.Accessible.selected)
        fuzzyCompare(sidebar.contentY, scrolled, 1)

        keyClick(Qt.Key_Up, Qt.AltModifier)
        tryVerify(() => win.book?.id === "bravo")
        compare(win.current, null)
        tryVerify(() => sidebar.atYBeginning)
        clickSidebarEntry("tickets", sidebar)
        tryVerify(() => win.book?.id === "tickets")
        compare(win.current, null)

        keyClick(Qt.Key_K, Qt.ControlModifier)
        const field = visibleItem(item => item.objectName === "searchField", "Search field")
        tryCompare(field, "activeFocus", true)
        for (const letter of "gate")
            keyClick(letter)
        keyClick(Qt.Key_Return)
        tryVerify(() => win.current?.id === "gate")
        keyClick(Qt.Key_Up, Qt.AltModifier)
        tryVerify(() => win.book?.id === "bravo")
        compare(win.query, "gate")
        for (const id of ["proc", "tickets"]) {
            visibleItem(item => item.modelData?.id === id && item.artwork,
                        "Visible cover for " + id + " with a retained search query")
        }
    }

    function focusedList() {
        for (let item = win.activeFocusItem; item; item = item.parent) {
            if (item instanceof ListView)
                return item
        }
        return null
    }

    function openAncestorMenu() {
        const overflow = visibleItem(item => item.text === "…" && item.clicked !== undefined,
                                     "Show notebook path")
        for (let step = 0; step < 20 && !overflow.activeFocus; ++step)
            keyClick(Qt.Key_Tab)
        verify(overflow.activeFocus, "The breadcrumb overflow button is in the tab order")
        keyClick(Qt.Key_Space)
        tryVerify(() => focusedList()?.visible === true)
        const list = focusedList()
        tryCompare(list, "currentIndex", list.count - 1)
        tryVerify(() => {
            const row = list.currentItem
            const centerY = row?.mapToItem(list, 0, row.height / 2).y
            return list.contentY > list.originY && centerY >= 0 && centerY < list.height
        }, 5000, "Opening the menu scrolls to the current notebook")
        return list
    }

    function expectAncestor(list, notebooks, index) {
        tryCompare(list, "currentIndex", index)
        tryVerify(() => list.currentItem?.modelData.id === notebooks[index].id)
        compare(list.currentItem.text, notebooks[index].title)
        verify(list.currentItem.highlighted)
        for (let row = 0; row < list.count; ++row) {
            const item = list.itemAtIndex(row)
            if (item)
                compare(item.Accessible.selected, row === index, "Accessible selection of menu row " + row)
        }
        verify(list.activeFocus)
    }

    function expectAncestorJump(list, notebooks, key, index) {
        keyClick(key)
        // Allow time for delegate layout and CI scheduling. Scrolling across
        // the full trail with the default highlight animation takes seconds.
        const revealTimeout = 500
        tryVerify(() => {
            const row = list.currentItem
            if (row?.index !== index)
                return false
            const top = row.mapToItem(list, 0, 0).y
            return top >= -1 && top + row.height <= list.height + 1
        }, revealTimeout, "Selected breadcrumb row " + index + " is fully in view within "
            + revealTimeout + " ms")
        expectAncestor(list, notebooks, index)
    }

    function test_deepBreadcrumbs() {
        const id = (prefix, index) => prefix + String(index).padStart(31, "0")
        const notebooks = Array.from({length: 120}, (_, index) => ({
            id: id("a", index), parent_id: index > 0 ? id("a", index - 1) : "",
            title: "Repeated notebook"
        }))
        const matchingNote = {
            id: id("b", 1), parent_id: notebooks[0].id, title: "Depth marker decoy",
            body: "Decoy for the search selection.", markup_language: 1, updated_time: 1711972800000,
            encryption_applied: 0, is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        }
        const deepestNote = Object.assign({}, matchingNote, {
            id: id("b", 2), parent_id: notebooks[119].id, title: "Depth marker leaf",
            body: "The deepest note's preview.", updated_time: 1690000000000
        })
        fixture.reset(matchingNote, {}, [], false)
        fixture.setSecondNote(deepestNote)
        fixture.setNotebookList(notebooks)
        openWindow({width: 1240, fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        service.connectLibrary("fixture", fixture.port)
        tryCompare(win, "serviceLibrary", true)
        tryCompare(win, "searchState", "complete")
        compare(win.books.count, 120)

        keyClick(Qt.Key_K, Qt.ControlModifier)
        const field = visibleItem(item => item.objectName === "searchField", "Search field")
        tryCompare(field, "activeFocus", true)
        for (const letter of "depth")
            keyClick(letter)
        tryCompare(win, "query", "depth")
        const results = visibleItem(item => item.objectName === "searchResultsScroll", "Search results")
        const preview = visibleItem(item => item.objectName === "searchPreviewScroll", "Search preview")
        verify(results.x < preview.mapToItem(results.parent, 0, 0).x)
        // Both titles match; the service lists its results in its own order, here the matching
        // note first (JOPL-0213).
        compare(win.selectedSearchResult.id, matchingNote.id)
        keyClick(Qt.Key_Down)
        const selected = visibleItem(item => item.objectName === "searchResultRow"
            && item.modelData.id === deepestNote.id, "Deepest note result", results)
        verify(selected.highlighted)
        compare(win.selectedSearchResult.id, deepestNote.id)
        tryVerify(() => win.searchPreviewNote?.id === deepestNote.id)
        compare(win.current, null)
        mouseClick(visibleItem(item => item.objectName === "openSearchSelection", "Open note"))
        tryVerify(() => win.current?.id === deepestNote.id)
        compare(win.book.id, notebooks[119].id)

        keyClick(Qt.Key_Up, Qt.AltModifier)
        tryVerify(() => win.book?.id === notebooks[118].id)
        compare(win.current, null)
        win.width = win.minimumWidth
        verify(waitForPolish(win))

        let list = openAncestorMenu()
        compare(list.count, 119)
        expectAncestor(list, notebooks, 118)
        expectAncestorJump(list, notebooks, Qt.Key_Home, 0)
        keyClick(Qt.Key_Down)
        expectAncestor(list, notebooks, 1)
        expectAncestorJump(list, notebooks, Qt.Key_End, 118)
        for (let index = 117; index >= 0; --index) {
            keyClick(Qt.Key_Up)
            expectAncestor(list, notebooks, index)
        }
        keyClick(Qt.Key_Escape)
        tryCompare(list, "visible", false)
        compare(win.book.id, notebooks[118].id)

        list = openAncestorMenu()
        keyClick(Qt.Key_Up)
        expectAncestor(list, notebooks, 117)
        keyClick(Qt.Key_Enter)
        tryCompare(list, "visible", false)
        tryVerify(() => win.book?.id === notebooks[117].id)

        list = openAncestorMenu()
        compare(list.count, 118)
        keyClick(Qt.Key_Home)
        expectAncestor(list, notebooks, 0)
        keyClick(Qt.Key_Return)
        tryCompare(list, "visible", false)
        tryVerify(() => win.book?.id === notebooks[0].id)
        compare(win.current, null)
    }

    // Returns the focused item. The shelf reuses its covers as it scrolls (JOPL-0214), so a cover
    // is found by its notebook, not by the item.
    function focusByTab(item, description) {
        const coverId = item.artwork && item.modelData ? item.modelData.id : ""
        const focused = () => coverId ? (win.activeFocusItem?.artwork && win.activeFocusItem.modelData?.id === coverId
                                         ? win.activeFocusItem : null)
                                      : item.activeFocus ? item : null
        for (let step = 0; step < 40 && !focused(); ++step)
            keyClick(Qt.Key_Tab)
        verify(focused(), description + " is in the tab order")
        verify(focused().visualFocus, description + " shows keyboard focus")
        return focused()
    }

    function shown(item) {
        for (let node = item; node; node = node.parent) {
            if (!node.visible)
                return false
        }
        return !!item
    }

    // A sidebar row or a cover of the shown notebook, a library cover, or the empty notebook's action.
    function inNotebookView(item) {
        if (item?.objectName === "writeFirstNote")
            return win.emptyNotebook
        if (item?.row)
            return win.sidebarIndex((item.row.note ?? item.row.folder)?.id) >= 0
        return !!item?.artwork && win.subbooks(win.book).some(book => book.id === item.modelData?.id)
    }

    function expectViewFocus(description) {
        tryVerify(() => inNotebookView(win.activeFocusItem) && shown(win.activeFocusItem), 5000,
                  description + ": focus is on an item of the new view, not " + win.activeFocusItem)
    }

    function cover(id) {
        return shelfCover(id, "Cover " + id)
    }

    function activateByTab(item, description) {
        focusByTab(item, description)
        keyClick(Qt.Key_Space)
    }

    function test_focusAfterNavigation_data() {
        return [
            {tag: "default width", properties: {}},
            {tag: "720 px with a 16 pt font", properties: {width: 720, height: 600, font: Qt.font({pointSize: 16})}}
        ]
    }

    function test_focusAfterNavigation(data) {
        openSizedWindow(Object.assign({fixtureBooks: Sample.books, fixtureNotes: Sample.notes()}, data.properties))

        activateByTab(cover("work"), "Work cover")
        tryVerify(() => win.book?.id === "work")
        expectViewFocus("Cover")
        const sidebar = visibleItem(item => item.objectName === "sidebarList", "Notebook sidebar")

        activateByTab(sidebarEntry("bravo", sidebar), "Bravo sidebar row")
        tryVerify(() => win.book?.id === "bravo")
        expectViewFocus("Sidebar row")

        activateByTab(cover("tickets"), "Tickets cover")
        tryVerify(() => win.book?.id === "tickets")
        expectViewFocus("Cover in a notebook")

        keyClick(Qt.Key_Up, Qt.AltModifier)
        tryVerify(() => win.book?.id === "bravo")
        expectViewFocus("Alt+Up")

        activateByTab(visibleItem(item => item.label === "🦐 Work" && item.clicked !== undefined, "Work breadcrumb"),
                      "Work breadcrumb")
        tryVerify(() => win.book?.id === "work")
        expectViewFocus("Breadcrumb")

        activateByTab(visibleItem(item => item.objectName === "libraryAction", "Library action"), "Library action")
        tryVerify(() => win.book === null)
        expectViewFocus("Library")
    }

    function expectSidebarFocus(list, id, description) {
        tryVerify(() => win.activeFocusItem?.row?.note?.id === id, 5000,
                  description + ": focus is on " + (win.activeFocusItem?.text ?? win.activeFocusItem))
        const row = win.activeFocusItem
        compare(list.currentIndex, win.sidebarIndex(id), description + ": the current row is the focused row")
        const ring = findVisibleItem(row, item => item.objectName === "sidebarFocus")
        verify(ring, description + ": the focused row shows a focus ring")
        verify(ring.border.width > 0, description)
        verify(Qt.colorEqual(ring.border.color, row.K.Theme.focusColor), description + ": the ring uses the focus color")
        // The style insets the row's background; the ring traces it with no gap.
        compare(Qt.rect(ring.x, ring.y, ring.width, ring.height),
                Qt.rect(row.background.x, row.background.y, row.background.width, row.background.height),
                description + ": the ring traces the row's background")
        // The KDE scroll bar is drawn over the list, so a row stops before it.
        const bar = findChild(list, "sidebarScrollBar")
        verify(bar, description + ": the list has a scroll bar")
        if (bar.visible)
            verify(row.mapToItem(bar, row.width, 0).x <= 0, description + ": the row stops before the scroll bar")
        return row
    }

    function test_sidebarListFocus_data() {
        return [
            {tag: "default width", properties: {}},
            {tag: "720 px with a 16 pt font", properties: {width: 720, height: 600, font: Qt.font({pointSize: 16})}}
        ]
    }

    function test_sidebarListFocus(data) {
        openSizedWindow(Object.assign({fixtureBooks: Sample.books, fixtureNotes: Sample.notes()}, data.properties))
        win.openBook(win.byId.get("proc"))
        tryVerify(() => win.current?.id === "gate")
        const list = sidebarList()
        // In a narrow window a pick closes the sidebar over the note, and F9 opens it on the
        // open note's row (JOPL-0203).
        const reopen = () => {
            if (!win.narrow)
                return
            tryCompare(list, "visible", false)
            tryVerify(() => findChild(win.contentItem, "readerScroll").activeFocus, 5000, "The reader takes the focus")
            keyClick(Qt.Key_F9)
            tryCompare(list, "visible", true)
        }
        reopen()
        verify(expectSidebarFocus(list, "gate", "Opened note").highlighted)

        // Another note opened elsewhere moves the current row with it.
        win.openNoteInNotebook(win.notes.rows().find(note => note.id === "cache"))
        tryVerify(() => win.current?.id === "cache")
        // Let the navigation's deferred focus move run before typing.
        wait(0)
        expectSidebarFocus(list, "cache", "Note opened outside the list")

        keyClick(Qt.Key_Up)
        expectSidebarFocus(list, "sso", "Up")
        compare(win.current.id, "cache")
        keyClick(Qt.Key_Return)
        tryVerify(() => win.current?.id === "sso")
        reopen()
        expectSidebarFocus(list, "sso", "Return")
        keyClick(Qt.Key_Down)
        keyClick(Qt.Key_Down)
        expectSidebarFocus(list, "login", "Down")
        keyClick(Qt.Key_Enter)
        tryVerify(() => win.current?.id === "login")
        reopen()
        expectSidebarFocus(list, "login", "Enter")
    }

    function test_sidebarListSkipsHeadings() {
        openWindow({fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        win.openBook(win.byId.get("bravo"))
        tryVerify(() => win.book?.id === "bravo")
        const list = visibleItem(item => item.objectName === "sidebarList", "Notebook sidebar")
        tryVerify(() => win.activeFocusItem?.row?.folder?.id === "proc")
        keyClick(Qt.Key_Down)
        tryVerify(() => win.activeFocusItem?.row?.folder?.id === "tickets")
        keyClick(Qt.Key_Down)
        // The Notes heading is not a stop.
        expectSidebarFocus(list, "handoff", "Down past a heading")
        keyClick(Qt.Key_Up)
        tryVerify(() => win.activeFocusItem?.row?.folder?.id === "tickets")
        keyClick(Qt.Key_Return)
        tryVerify(() => win.book?.id === "tickets")
    }

    function test_manualPickSupersedesFirstNote() {
        openWindow({fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        tryVerify(() => !!win.books.get("proc") && !!win.notes.get("gate") && !!win.notes.get("sso"))
        win.openBook(win.books.get("proc"))
        win.openNote(win.notes.get("sso"))

        tryVerify(() => !win.pending && win.current?.id === "sso")
        verify(waitForPolish(win))
        compare(win.current.id, "sso")
    }

    function fullyInside(item, view) {
        const top = item.mapToItem(view, 0, 0).y
        return top >= -1 && top + item.height <= view.height + 1
    }

    // A notebook with thousands of notes makes sidebar rows near the view only, and its notes keep
    // the default newest-first order (JOPL-0210).
    function test_largeNotebookMakesRowsNearTheView() {
        const notes = Array.from({length: 3000}, (_, index) => ({
            id: "bulk-" + index, parent_id: "bulk", title: "Bulk note " + index, body: "Body",
            updated_time: 1000 + index, markup_language: 1
        }))
        openSizedWindow({height: 510, fixtureBooks: [{id: "bulk", title: "Bulk"}], fixtureNotes: notes})
        win.openBook(win.byId.get("bulk"))
        tryVerify(() => !win.pending && win.current?.id === "bulk-2999")
        const list = visibleItem(item => item.objectName === "sidebarList", "Notebook sidebar")
        tryCompare(list, "count", 3001)
        compare(win.sidebarRows.entry(0).heading, "Notes")
        compare(win.sidebarRows.entry(1).note.id, "bulk-2999")
        compare(win.sidebarRows.entry(3000).note.id, "bulk-0")
        const delegates = () => list.contentItem.children.filter(item => item.entry !== undefined).length
        verify(delegates() > 0 && delegates() < 100, "The sidebar made " + delegates() + " rows for 3001")
        list.positionViewAtEnd()
        verify(waitForPolish(win))
        verify(delegates() < 100, "The sidebar made " + delegates() + " rows after scrolling")
        verify(findVisibleItem(list, item => item.row?.note?.id === "bulk-0"), "The last note shows at the end")
    }

    // JOPL-0214: the shelf makes the lines of covers near its view only.
    function test_largeShelfMakesCoversNearTheView() {
        const books = Array.from({length: 5000}, (_, index) => ({
            id: "shelf-" + index, title: "Shelf " + String(index).padStart(4, "0")
        }))
        openSizedWindow({height: 510, fixtureBooks: books, fixtureNotes: []})
        tryCompare(win.shelfRows, "count", 5000)
        const list = visibleItem(item => item.objectName === "shelfList", "Shelf list")
        const made = () => countItems(list, item => !!item.artwork && item.modelData !== undefined)
        verify(made() > 0 && made() < 100, "The shelf made " + made() + " covers for 5000 notebooks")
        // The covers keep the notebook order and their accessible names.
        compare(shelfCover("shelf-0").Accessible.name, "Shelf 0000")
        compare(shelfCover("shelf-1").Accessible.name, "Shelf 0001")
        verify(shelfCover("shelf-1").x > shelfCover("shelf-0").x, "The second notebook follows the first")
        list.positionViewAtEnd()
        tryVerify(() => !!findVisibleItem(list, item => item.modelData?.id === "shelf-4999" && !!item.artwork), 5000,
                  "The last cover shows at the end")
        verify(made() < 100, "The shelf made " + made() + " covers after scrolling")
    }

    // JOPL-0214: a new card size makes new lines of covers, and the focused cover keeps the focus.
    function test_focusedCoverStaysFocusedWhenTheLinesChange() {
        openWindow({fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        verify(waitForPolish(win))
        win.focusCover("work")
        tryVerify(() => win.activeFocusItem?.modelData?.id === "work" && !!win.activeFocusItem.artwork)
        win.setCardSizePreference("small")
        tryVerify(() => win.activeFocusItem?.modelData?.id === "work" && !!win.activeFocusItem.artwork, 5000,
                  "The Work cover has the focus, not " + win.activeFocusItem)
        win.setCardSizePreference("large")
        tryVerify(() => win.activeFocusItem?.modelData?.id === "work" && !!win.activeFocusItem.artwork, 5000,
                  "The Work cover has the focus, not " + win.activeFocusItem)
    }

    // An item file as Joplin's BaseItem.serialize writes it.
    function syncItem(title, props) {
        return [title, ""].concat(Object.keys(props).map(key => key + ": " + props[key])).join("\n")
    }

    // JOPL-0214: a notebook with a child notebook and 20,000 notes makes the note lines near the
    // view only. Tab goes from its cover to the notes in order, and Shift+Tab back. The folder is
    // a disposable sync folder in the harness's temporary directory.
    function test_largeShelfMakesNotesNearTheView() {
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"}))
        const nested = "a".repeat(32), child = "b".repeat(32)
        const book = {created_time: "2026-11-01T09:00:00.000Z", updated_time: "2026-11-01T09:00:00.000Z", encryption_applied: 0, deleted_time: 0, type_: 2}
        fixture.writeSyncFile(path, nested + ".md", syncItem("Nested", Object.assign({id: nested, parent_id: ""}, book)))
        fixture.writeSyncFile(path, child + ".md", syncItem("Child", Object.assign({id: child, parent_id: nested}, book)))
        const noteId = index => "e" + index.toString(16).padStart(31, "0")
        for (let index = 0; index < 20000; ++index) {
            fixture.writeSyncFile(path, noteId(index) + ".md", syncItem("Nested note " + index, {
                id: noteId(index), parent_id: nested, created_time: "2026-11-01T09:00:00.000Z",
                updated_time: new Date(Date.UTC(2026, 0, 1) + index * 1000).toISOString(),
                is_conflict: 0, markup_language: 1, encryption_applied: 0, deleted_time: 0, type_: 1
            }))
        }
        fixture.setSetting("Connection/syncFolder", path)
        openSizedWindow({height: 510})
        tryVerify(() => win.notes.count === 20000, 60000, "The folder library loaded")
        win.openBook(win.byId.get(nested))
        tryVerify(() => win.book?.id === nested && win.contents.count === 20000)
        const list = visibleItem(item => item.objectName === "shelfList", "Shelf list")
        verify(waitForPolish(win))
        const rows = () => countItems(list, item => item.shelfEntry === true && item.record !== undefined)
        verify(rows() > 0 && rows() < 100, "The shelf made " + rows() + " note rows for 20,000 notes")
        compare(findVisibleItem(list, item => item.objectName === "notesHeading").text, "Notes · 20000")
        // Tab goes from the cover to the first note, newest first, and Shift+Tab goes back.
        win.focusCover(child)
        tryVerify(() => win.activeFocusItem?.modelData?.id === child)
        keyClick(Qt.Key_Tab)
        tryVerify(() => win.activeFocusItem?.record?.id === noteId(19999), 5000, "Tab reaches the first note")
        compare(win.activeFocusItem.text, "Nested note 19999")
        keyClick(Qt.Key_Tab)
        tryVerify(() => win.activeFocusItem?.record?.id === noteId(19998), 5000, "Tab reaches the second note")
        keyClick(Qt.Key_Backtab)
        keyClick(Qt.Key_Backtab)
        tryVerify(() => win.activeFocusItem?.modelData?.id === child, 5000, "Shift+Tab returns to the cover")
        list.positionViewAtEnd()
        tryVerify(() => !!findVisibleItem(list, item => item.record?.id === noteId(0)), 5000, "The last note shows at the end")
        verify(rows() < 100, "The shelf made " + rows() + " note rows after scrolling")
    }

    // A library whose notebooks give the shelf and the sidebar different rows (issue #89).
    function switchingLibrary() {
        const books = [
            {id: "community", title: "Community"}, {id: "events", title: "Events", parent_id: "community"},
            {id: "mcp", title: "MCP", parent_id: "community"}, {id: "servers", title: "Servers", parent_id: "mcp"},
            {id: "clients", title: "Clients", parent_id: "mcp"}, {id: "many", title: "Many"}
        ]
        for (let index = 0; index < 9; ++index)
            books.push({id: "many-" + index, title: "Many " + index, parent_id: "many"})
        const notes = []
        for (const [parent, count] of [["community", 60], ["many", 3], ["events", 30], ["servers", 5]]) {
            for (let index = 0; index < count; ++index) {
                notes.push({id: parent + "-note-" + index, parent_id: parent, title: parent + " note " + index,
                            body: "Body", updated_time: 1000 + index, markup_language: 1})
            }
        }
        return {fixtureBooks: books, fixtureNotes: notes}
    }

    // The notebooks and the note of a shelf line or a sidebar row, or its heading.
    function rowIds(entry) {
        const rows = (entry.folders ?? [entry.folder]).concat(entry.note).filter(row => !!row)
        return rows.length ? rows.map(row => row.id).join(" ") : "heading " + entry.heading
    }

    // What the rows that `list` shows hold, and what the model has at their indexes.
    function shownRows(list, entryAt) {
        const items = list.contentItem.children.filter(item => item.entry !== undefined && item.visible && item.index >= 0)
        return {
            shown: items.map(item => item.index + ": " + rowIds(item.entry)),
            model: items.map(item => item.index + ": " + rowIds(entryAt(item.index)))
        }
    }

    // Issue #89: the shelf shows the lines of the open notebook. A change of notebook can take
    // the model from the list and give it back, and Qt then reused lines of an earlier notebook
    // without their new values.
    function test_shelfShowsTheOpenNotebookAfterSwitches() {
        openSizedWindow(Object.assign({height: 510}, switchingLibrary()))
        const list = findChild(win.contentItem, "shelfList")
        for (const id of ["many", "mcp", "community"]) {
            win.openBook(win.byId.get(id))
            tryVerify(() => win.book?.id === id)
            verify(waitForPolish(win))
            const rows = shownRows(list, index => win.viewLibrary.shelfLines.entry(index))
            verify(rows.shown.length > 0, "The shelf of " + id + " shows lines")
            compare(rows.shown, rows.model, "The shelf of " + id)
        }
    }

    // Issue #89: the sidebar has no model while it waits for the first frame of a notebook that
    // has only notes. Rows that waited for reuse from an earlier notebook then showed that
    // notebook in the next one.
    function test_sidebarShowsTheOpenNotebookAfterSwitches() {
        openSizedWindow(Object.assign({height: 510}, switchingLibrary()))
        const list = findChild(win.contentItem, "sidebarList")
        const settle = id => {
            tryVerify(() => win.book?.id === id && !win.notebookSidebarDeferred && !win.pending)
            verify(waitForPolish(win))
        }
        win.openBook(win.byId.get("events"))
        settle("events")
        // The rows at the start of the list now wait for reuse.
        list.positionViewAtEnd()
        verify(waitForPolish(win))
        win.openBook(win.byId.get("servers"))
        win.openBook(win.byId.get("community"))
        settle("community")
        const rows = shownRows(list, index => win.sidebarRows.entry(index))
        verify(rows.shown.length > 0, "The sidebar shows rows")
        compare(rows.shown, rows.model)
    }

    function countItems(root, predicate) {
        let count = 0
        const visit = item => {
            if (predicate(item))
                ++count
            for (const child of item?.children ?? [])
                visit(child)
        }
        visit(root)
        return count
    }

    function test_tabScrollsIntoView_data() {
        return [
            {tag: "default width", properties: {height: 510}},
            {tag: "720 px with a 16 pt font", properties: {width: 720, height: 510, font: Qt.font({pointSize: 16})}}
        ]
    }

    function test_tabScrollsIntoView(data) {
        const books = [{id: "root", title: "Root"}].concat(Array.from({length: 12}, (_, index) => ({
            id: "child-" + index, parent_id: "root", title: "Child " + index
        })))
        const notes = Array.from({length: 30}, (_, index) => ({
            id: "note-" + index, parent_id: "root", title: "Note " + index, body: "Body", updated_time: 1, markup_language: 1
        }))
        openSizedWindow(Object.assign({fixtureBooks: books, fixtureNotes: notes}, data.properties))
        win.openBook(win.byId.get("root"))
        tryVerify(() => win.book?.id === "root")
        const shelf = visibleItem(item => item.objectName === "shelf", "Shelf").contentItem
        const list = visibleItem(item => item.objectName === "sidebarList", "Notebook sidebar")
        const covers = new Set()
        // Opening the notebook focused its first row.
        tryVerify(() => win.activeFocusItem?.row?.folder?.id === "child-0")
        const rows = new Set(["child-0"])
        for (let step = 0; step < 120 && (covers.size < 12 || rows.size < 42); ++step) {
            keyClick(Qt.Key_Tab)
            const item = win.activeFocusItem
            if (item?.artwork && item.modelData) {
                covers.add(item.modelData.id)
                tryVerify(() => fullyInside(item, shelf), 1000, "Cover " + item.modelData.id + " is fully visible")
            } else if (item?.row) {
                rows.add((item.row.note ?? item.row.folder).id)
                tryVerify(() => fullyInside(item, list), 1000, "Row " + item.text + " is fully visible")
            }
        }
        compare(covers.size, 12, "Tab reached every cover")
        compare(rows.size, 42, "Tab reached every sidebar row")
        verify(shelf.contentY > shelf.originY, "The shelf scrolled")
        verify(list.contentY > list.originY, "The sidebar scrolled")
        // The KDE style draws the scroll bar over the list; rows, their forward cues and heading
        // rules stop before it.
        const bar = findChild(list, "sidebarScrollBar")
        tryVerify(() => bar.visible, 5000, "The long sidebar shows its scroll bar")
        for (const item of list.contentItem.children.filter(item => item.entry !== undefined && item.visible))
            verify(item.mapToItem(bar, item.width, 0).x <= 0, "Sidebar row " + item.index + " stops before the scroll bar")
    }

    function test_coverFocusRing_data() {
        return [
            {tag: "Return", key: Qt.Key_Return, properties: {}},
            {tag: "Space", key: Qt.Key_Space, properties: {}},
            {tag: "Return at 720 px with a 16 pt font", key: Qt.Key_Return,
             properties: {width: 720, height: 600, font: Qt.font({pointSize: 16})}}
        ]
    }

    function test_coverFocusRing(data) {
        openSizedWindow(Object.assign({fixtureBooks: Sample.books, fixtureNotes: Sample.notes()}, data.properties))
        const work = cover("work")
        const border = work.background.border
        // A hovered cover also has a ring. Move the pointer out of the window so that the ring
        // comes only from keyboard focus, wherever the pointer was when the window opened.
        mouseMove(win.contentItem, -1, -1)
        tryVerify(() => !work.hovered, 5000, "The pointer is not over the Work cover")
        compare(border.width, 0, "An unfocused cover has no ring")
        const focused = focusByTab(work, "Work cover")
        const ring = focused.background.border
        verify(ring.width > 0, "The focused cover has a ring")
        verify(Qt.colorEqual(ring.color, focused.K.Theme.focusColor), "The ring uses the focus color, not " + ring.color)
        keyClick(data.key)
        tryVerify(() => win.book?.id === "work", 5000, data.tag + " opens the notebook")
    }

    function test_focusAfterAncestorMenu() {
        const books = Array.from({length: 40}, (_, index) => ({
            id: "nested-" + index, parent_id: index ? "nested-" + (index - 1) : "",
            title: "Nested notebook " + index
        }))
        openSizedWindow({width: 720, height: 600, fixtureBooks: books, fixtureNotes: []})
        win.openBook(win.byId.get("nested-39"))
        tryVerify(() => win.book?.id === "nested-39")
        const list = openAncestorMenu()
        keyClick(Qt.Key_Home)
        compare(list.currentIndex, 0)
        keyClick(Qt.Key_Return)
        tryCompare(list, "visible", false)
        tryVerify(() => win.book?.id === "nested-0")
        expectViewFocus("Ancestor menu")
    }

    Component {
        id: breadcrumbWindow
        Window {
            property alias bar: crumbs
            width: 800
            height: 60
            visible: true
            Faristol.Breadcrumbs {
                id: crumbs
                width: parent.width
                trail: [{id: "alpha", label: "Alpha"}, {id: "bravo", label: "Bravo"},
                        {id: "charlie", label: "Charlie"}]
            }
        }
    }

    function openBreadcrumbs() {
        const window = createTemporaryObject(breadcrumbWindow, test)
        verify(window)
        verify(waitForPolish(window))
        return window.bar
    }

    function crumbButton(bar, label) {
        let crumb
        tryVerify(() => !!(crumb = findVisibleItem(bar, item => item.clicked !== undefined
                                                   && item.label === label)), 5000, "Crumb " + label)
        return crumb
    }

    function test_currentCrumbIsExposed() {
        const bar = openBreadcrumbs()
        const current = crumbButton(bar, "Charlie")
        verify(current.font.bold)
        compare(current.Accessible.name, "Charlie")
        compare(current.Accessible.description, qsTr("Current location"))
        for (const label of ["Alpha", "Bravo"]) {
            const crumb = crumbButton(bar, label)
            verify(!crumb.font.bold)
            compare(crumb.Accessible.name, label)
            compare(crumb.Accessible.description, "", label + " is not the current location")
        }
    }

    function collectItems(item, matches, found = []) {
        if (matches(item))
            found.push(item)
        for (const child of item.children)
            collectItems(child, matches, found)
        return found
    }

    function test_separatorsAreIgnored() {
        const bar = openBreadcrumbs()
        const separators = collectItems(bar, item => item.text === "›" && item.clicked === undefined)
            .filter(item => item.visible)
        compare(separators.length, 2)
        const bravo = crumbButton(bar, "Bravo")
        const charlie = crumbButton(bar, "Charlie")
        for (const [separator, next] of [[separators[0], bravo], [separators[1], charlie]]) {
            verify(separator.Accessible.ignored, "The separator is hidden from assistive technology")
            verify(separator.width > 0)
            compare(separator.mapToItem(bar, separator.width, 0).x, next.mapToItem(bar, 0, 0).x)
        }
    }

    function test_breadcrumbGroup() {
        const bar = openBreadcrumbs()
        compare(bar.Accessible.role, Accessible.Grouping)
        compare(bar.Accessible.name, qsTr("Notebook path"))
        verify(bar.Accessible.name.length > 0)
        // Qt Quick builds the accessibility tree from the item tree.
        const names = collectItems(bar, item => item.clicked !== undefined)
            .map(button => button.Accessible.name)
        for (const name of [qsTr("Show notebook path"), "Alpha", "Bravo", "Charlie"])
            verify(names.includes(name), name + " is inside the notebook path group")
    }

    function test_notebookTreeNavigation() {
        openWindow({fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        win.openBook(win.byId.get("bravo"))
        tryVerify(() => win.book?.id === "bravo" && win.onShelf)
        const tree = findChild(win.contentItem, "notebookTree")
        const list = findChild(tree, "notebookTreeList")
        // The sidebar lays out after the notebook opens; a click needs the tree's rows in place.
        tryVerify(() => tree.height > 0 && waitForPolish(win), 5000, "The tree is laid out")
        function rowFor(id) {
            const index = tree.visibleRows.findIndex(row => row.id === id)
            verify(index >= 0, id + " is visible in the tree")
            list.positionViewAtIndex(index, ListView.Contain)
            tryVerify(() => !!list.itemAtIndex(index))
            return list.itemAtIndex(index)
        }
        const branch = rowFor("bravo")
        verify(findChild(branch, "notebookTreeEntry").highlighted)
        compare(tree.visibleRows.find(row => row.id === "bravo").depth, 1)
        compare(tree.visibleRows.find(row => row.id === "proc").depth, 2)

        mouseClick(findChild(branch, "notebookTreeExpander"))
        tryVerify(() => !tree.visibleRows.some(row => row.id === "proc"))
        compare(win.book.id, "bravo", "Collapsing a tree branch leaves the notebook open")
        tryCompare(list, "activeFocus", true)
        keyClick(Qt.Key_Right)
        tryVerify(() => tree.visibleRows.some(row => row.id === "proc"))
        keyClick(Qt.Key_Right)
        compare(tree.visibleRows[list.currentIndex].id, "proc")
        keyClick(Qt.Key_Return)
        tryVerify(() => win.book?.id === "proc" && win.current && !win.pending)
        tryCompare(list, "activeFocus", true)
        verify(findChild(rowFor("proc"), "notebookTreeEntry").highlighted)

        mouseClick(findChild(rowFor("digital"), "notebookTreeEntry"))
        tryVerify(() => win.book?.id === "digital" && win.current && !win.pending)
        verify(findChild(rowFor("digital"), "notebookTreeEntry").highlighted)
    }

    // One row in the sidebar shows the full highlight: the open note, or the open notebook in the
    // tree while the tree has the focus. The other one is quiet: a tint and bold text. Both stay
    // selected for assistive technology.
    function test_sidebarShowsOneStrongSelection() {
        openWindow({fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        win.openBook(win.byId.get("proc"))
        tryVerify(() => win.book?.id === "proc" && win.current && !win.pending)
        const tree = findChild(win.contentItem, "notebookTree")
        const list = findChild(tree, "notebookTreeList")
        const index = tree.visibleRows.findIndex(row => row.id === "proc")
        list.positionViewAtIndex(index, ListView.Contain)
        tryVerify(() => !!list.itemAtIndex(index))
        const notebook = findChild(list.itemAtIndex(index), "notebookTreeEntry")
        const sidebar = findChild(win.contentItem, "sidebarList")
        const note = sidebarEntry(win.current.id, sidebar)
        verify(waitForPolish(win))

        verify(note.highlighted, "The open note has the full highlight")
        verify(!notebook.highlighted && notebook.quiet, "The open notebook is quiet")
        verify(notebook.Accessible.selected && note.Accessible.selected)
        verify(findChild(list.itemAtIndex(index), "notebookTreeQuietSelection").visible)

        list.forceActiveFocus(Qt.TabFocusReason)
        tryVerify(() => notebook.highlighted && !notebook.quiet, 5000, "The focused tree shows the full highlight")
        verify(!note.highlighted && note.quiet, "The open note is quiet while the tree has the focus")
        verify(note.font.bold)
        verify(notebook.Accessible.selected && note.Accessible.selected)
    }

    // Without a stored share, a small library's tree shows all its rows, and the notebook
    // contents below keep most of the sidebar.
    function test_notebookTreeDefaultFitsASmallLibrary() {
        openWindow({fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        win.openBook(win.byId.get("proc"))
        tryVerify(() => win.book?.id === "proc" && win.current && !win.pending)
        const tree = findChild(win.contentItem, "notebookTree")
        const pane = findChild(win.contentItem, "notebookTreePane")
        const sections = findChild(win.contentItem, "notebookSidebarSections")
        const list = findChild(win.contentItem, "sidebarList")
        tryVerify(() => tree.height > 0 && list.height > 0 && tree.contentHeight > 0)
        verify(waitForPolish(win))
        verify(tree.contentHeight <= tree.availableHeight + 1,
               "The tree shows every row: " + tree.contentHeight + " in " + tree.availableHeight)
        verify(pane.height <= sections.height * .55 + 1, "The tree leaves the notebook contents room")
        compare(fixture.settingsValues()["Layout/treeShare"], undefined, "The default is not stored")
    }

    function test_notebookTreeDividerResizesBothSections() {
        openWindow({fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        win.openBook(win.byId.get("proc"))
        tryVerify(() => win.book?.id === "proc" && win.current && !win.pending)
        const tree = findChild(win.contentItem, "notebookTree")
        const divider = findChild(win.contentItem, "notebookTreeDivider")
        const list = findChild(win.contentItem, "sidebarList")
        tryVerify(() => tree.height > 0 && list.height > 0 && divider.height > 0)
        const oldHeight = tree.height
        const oldListHeight = list.height
        const start = divider.mapToItem(win.contentItem, divider.width / 2, divider.height / 2)
        mouseDrag(win.contentItem, start.x, start.y, 0, 3 * win.u)
        tryVerify(() => tree.height > oldHeight + win.u && list.height < oldListHeight)

        const draggedHeight = tree.height
        divider.forceActiveFocus()
        keyClick(Qt.Key_Up)
        tryCompare(tree, "height", draggedHeight - win.u)
        keyClick(Qt.Key_F9)
        tryCompare(tree, "visible", false)
        mouseClick(findChild(win.contentItem, "sidebarAction"))
        tryCompare(tree, "visible", true)
        tryCompare(tree, "height", draggedHeight - win.u)

        // Faristol keeps the tree's share of the sidebar across restarts.
        const pane = findChild(win.contentItem, "notebookTreePane")
        const sections = findChild(win.contentItem, "notebookSidebarSections")
        const share = pane.height / sections.height
        tryVerify(() => Math.abs(Number(fixture.settingsValues()["Layout/treeShare"]) - share) < 0.01, 5000,
                  "The share is stored: " + fixture.settingsValues()["Layout/treeShare"] + " vs " + share)
        win.destroy()
        openWindow({fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        win.openBook(win.byId.get("proc"))
        tryVerify(() => win.book?.id === "proc" && win.current && !win.pending)
        const reopened = findChild(win.contentItem, "notebookTreePane")
        const reopenedSections = findChild(win.contentItem, "notebookSidebarSections")
        tryVerify(() => reopenedSections.height > 0 && Math.abs(reopened.height / reopenedSections.height - share) < 0.02,
                  5000, "The tree takes its stored share again")
        // The Scratchpad is a toolbar action, not part of the sidebar.
        verify(!findChild(win.contentItem, "sidebarScratchpad"))
        verify(findChild(win.contentItem, "toolbarScratchpad").visible)
    }

    function test_sidebarHierarchy() {
        // The narrow review width with a larger desktop font.
        openSizedWindow({width: 720, height: 600, font: Qt.font({pointSize: 16}),
                         fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        verify(win.font.pointSize >= 16)
        win.openBook(win.byId.get("bravo"))
        tryVerify(() => win.book?.id === "bravo")
        const title = visibleItem(item => item.objectName === "sidebarTitle", "Sidebar title")
        const sidebar = findChild(win.contentItem, "notebookSidebar")
        const gear = visibleItem(item => item.objectName === "configureNotebook", "Notebook actions", sidebar)
        compare(gear.icon.name, "overflow-menu", "The notebook's menu uses the overflow icon, not Configure's")
        compare(gear.Accessible.name, "Notebook actions")
        const list = visibleItem(item => item.objectName === "sidebarList", "Notebook sidebar", sidebar)
        const jacket = visibleItem(item => item.objectName === "sidebarJacket", "Sidebar banner", sidebar)
        // The banner is a strip, not a cover.
        verify(jacket.height > 0)
        verify(jacket.height <= sidebar.width * .25, "Banner height " + jacket.height)
        verify(title.mapToItem(sidebar, title.width, 0).x <= gear.mapToItem(sidebar, 0, 0).x)
        verify(gear.mapToItem(sidebar, gear.width, 0).x <= sidebar.width, "Settings button fits the sidebar")
        const mixedWidth = sidebar.width

        for (const id of ["proc", "tickets"]) {
            const row = sidebarEntry(id, list)
            const cue = findVisibleItem(row, item => item.objectName === "sidebarForward")
            verify(cue, "Child notebook " + id + " has a forward cue")
            compare(String(cue.source), "go-next")
            const cueTop = cue.mapToItem(row, 0, 0).y
            verify(cueTop >= 0 && cueTop + cue.height <= row.height, "Forward cue fits its row")
            verify(cue.mapToItem(sidebar, cue.width, 0).x <= sidebar.width, "Forward cue fits the sidebar")
        }
        const handoff = sidebarEntry("handoff", list)
        verify(!findVisibleItem(handoff, item => item.objectName === "sidebarForward"),
               "Notes have no forward cue")

        // Notebook, child and note actions stay keyboard reachable with visible focus.
        focusByTab(gear, "Notebook settings")
        const procedures = sidebarEntry("proc", list)
        focusByTab(procedures, "Child notebook")
        verify(procedures.mapToItem(sidebar, procedures.width, 0).x <= sidebar.width)
        focusByTab(handoff, "Note")
        keyClick(Qt.Key_Space)
        tryVerify(() => win.current?.id === "handoff")
        // At 720 px a thin rail sits beside the note and F9 opens the sidebar over it.
        verify(win.narrow)
        tryCompare(list, "visible", false)
        keyClick(Qt.Key_F9)
        tryCompare(list, "visible", true)
        verify(handoff.highlighted)

        // A leaf notebook keeps the mixed notebook's sidebar width.
        clickSidebarEntry("proc", list)
        tryVerify(() => win.book?.id === "proc" && win.current?.id === "gate")
        tryCompare(list, "visible", false)
        keyClick(Qt.Key_F9)
        tryCompare(list, "visible", true)
        verify(waitForPolish(win))
        compare(sidebar.width, mixedWidth)
        verify(sidebarEntry("gate", list).highlighted)
        // The overlay's title breaks only between words: a word wider than the line is elided
        // and keeps its full accessible name (JOPL-0206).
        compare(title.Accessible.name, "Procedures")
        titleMetrics.font = title.font
        const lineWidth = title.width - title.leftPadding - title.rightPadding
        verify(titleMetrics.advanceWidth("Procedures") > lineWidth, "The fixture title is wider than the line")
        verify(title.text.endsWith("…") && "Procedures".startsWith(title.text.slice(0, -1)),
               "The title is elided: " + title.text)
        compare(title.lineCount, 1)
        for (const word of title.text.split(/\s+/))
            verify(titleMetrics.advanceWidth(word) <= lineWidth, "\"" + word + "\" fits the line")
    }

    // Live accessibility tree (JOPL-0090): the tree that AT-SPI publishes, not only the item tree.
    function test_breadcrumbGroupInAccessibilityTree() {
        const bar = openBreadcrumbs()
        const group = fixture.accessibleChildren(bar.Window.window)
            .find(child => child.name === qsTr("Notebook path"))
        verify(group, "The notebook path group is in the window's accessibility tree")
        compare(group.role, Accessible.Grouping)
        const crumbs = fixture.accessibleChildren(bar)
        const names = crumbs.map(child => child.name)
        for (const label of ["Alpha", "Bravo", "Charlie"])
            verify(names.includes(label), label + " is an accessible child of the group: " + JSON.stringify(names))
        verify(crumbs.every(child => child.parentIsItem), "Every crumb reports the group as its parent")
        verify(!names.includes("›"), "Separators stay out of the accessibility tree: " + JSON.stringify(names))
    }

    // Main restores the stored or default window size on start and replaces a width or height
    // given at creation, so the size goes into the disposable settings before the window opens.
    // Main clamps a stored size to the screen, which can be narrower than the default width, so
    // a height given without a width is set on the open window and the default width stays.
    function openSizedWindow(properties) {
        const rest = Object.assign({}, properties)
        delete rest.width
        delete rest.height
        if (properties.width !== undefined) {
            fixture.setSetting("Window/width", properties.width)
            fixture.setSetting("Window/height", properties.height)
        }
        openWindow(rest)
        if (properties.width === undefined && properties.height !== undefined)
            win.height = properties.height
        if (properties.width !== undefined)
            compare(win.width, properties.width)
        if (properties.height !== undefined)
            compare(win.height, properties.height)
        verify(waitForPolish(win))
    }

    // The shelf makes the covers near its view only (JOPL-0214), so it scrolls to the cover first.
    function shelfCover(id, description = id + " cover") {
        const position = win.shelfRows.indexOf(id)
        if (position >= 0)
            win.shelfEntry(position)
        return visibleItem(item => item.modelData?.id === id && !!item.artwork, description)
    }

    function coverJacket(cover) {
        return findVisibleItem(cover.contentItem, item => item.motif !== undefined && item.paper !== undefined)
    }

    // The six top-level sample notebooks use covers 0 to 5 from the Library design (JOPL-0038).
    function test_sampleCoversFollowTheLibraryDesign() {
        openWindow({fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        const topLevel = Sample.books.filter(book => !book.parent_id)
        compare(topLevel.length, 6)
        const motifs = topLevel.map(book => {
            const cover = shelfCover(book.id)
            compare(cover.artwork, NotebookArtwork.forNotebook(book), book.id + " artwork")
            compare(coverJacket(cover).motif, cover.artwork.motif, book.id + " jacket motif")
            return cover.artwork.motif
        })
        compare(motifs, [0, 1, 2, 3, 4, 5])

        // A notebook without a cover keeps the ID-based motif.
        win.openBook(win.byId.get("work"))
        tryVerify(() => win.book?.id === "work")
        compare(shelfCover("bravo").artwork, NotebookArtwork.forNotebookId("bravo"))

        // The sidebar banner uses the same cover as the shelf card.
        win.openBook(win.byId.get("digital"))
        tryVerify(() => win.book?.id === "digital")
        compare(visibleItem(item => item.objectName === "sidebarJacket", "Sidebar banner").motif, 1)
    }

    function test_shelfLayout_data() {
        return [
            {tag: "default window", properties: {}, columns: 4},
            {tag: "720 px at 16 pt", properties: {width: 720, height: 600, font: Qt.font({pointSize: 16})}, columns: 1}
        ]
    }

    // Shelf columns, gutters, artwork height and caption position (JOPL-0037).
    function test_shelfLayout(data) {
        openSizedWindow(Object.assign({fixtureBooks: Sample.books, fixtureNotes: Sample.notes()}, data.properties))
        // The covers in shelf order, which follows the notebook sort order (JOPL-0135).
        const ids = win.subbooks(null).map(book => book.id)
        // The shelf reflows after the resize; wait for the layout to settle.
        tryCompare(shelfCover(ids[0]).parent, "cols", data.columns)
        verify(waitForPolish(win))
        const gutter = K.Units.gridUnit + K.Units.smallSpacing
        // The shelf makes the covers near its view only, so each cover is checked in view.
        const columns = new Set()
        for (const id of ids) {
            const cover = shelfCover(id)
            const grid = cover.parent
            columns.add(cover.x)
            compare(grid.columnSpacing, gutter)
            compare(grid.rowSpacing, gutter)
            verify(cover.width >= grid.minimumCardWidth, id + " is at least the readable card width")
            verify(cover.x + cover.width <= grid.width + 0.5, id + " fits the shelf")
            const jacket = coverJacket(cover)
            compare(jacket.height, Math.round(grid.cardHeight * .52), id + " artwork height")
            const caption = findVisibleItem(cover.contentItem, item => item.objectName === "coverCounts").parent.parent
            verify(caption.y >= jacket.y + jacket.height, id + " caption is below the artwork")
            compare(caption.y + caption.height, cover.contentItem.height - K.Units.largeSpacing,
                    id + " caption sits at the card's foot")
        }
        compare(columns.size, data.columns, "Covers sit in " + data.columns + " columns")
        // The gutters between neighbouring covers, which sit in one line or in two lines.
        const below = shelfCover(ids[data.columns])
        const first = shelfCover(ids[0])
        verify(waitForPolish(win))
        verify(below.visible && below.modelData.id === ids[data.columns], "The second line of covers is still made")
        if (data.columns > 1)
            compare(shelfCover(ids[1]).x - first.x - first.width, gutter)
        const shelf = first.mapToItem(null, 0, 0)
        compare(below.mapToItem(null, 0, 0).y - shelf.y - first.height, gutter)
    }

    function test_cardSizes_data() {
        const narrow = {width: 720, height: 600, font: Qt.font({pointSize: 16})}
        const rows = []
        for (const size of ["none", "small", "medium", "large"]) {
            rows.push({tag: size + " in the default window", size: size, properties: {}})
            rows.push({tag: size + " at 720 px and 16 pt", size: size, properties: narrow})
        }
        return rows
    }

    // Each notebook card size (JOPL-0134) sets the readable card width and keeps every card
    // and caption inside the shelf.
    function test_cardSizes(data) {
        fixture.setSetting("Shelf/cardSize", data.size)
        openSizedWindow(Object.assign({fixtureBooks: Sample.books, fixtureNotes: Sample.notes()}, data.properties))
        compare(win.cardSize, data.size)
        const ids = Sample.books.filter(book => !book.parent_id).map(book => book.id)
        let grid = shelfCover(ids[0]).parent
        const scale = {none: .8, small: .64, medium: .8, large: 1.04}[data.size]
        const readable = Math.max(15 * K.Units.gridUnit, 17 * win.textHeight)
        const minimum = Math.min(grid.width, scale * readable)
        const gutter = K.Units.gridUnit + K.Units.smallSpacing
        const columns = Math.max(1, Math.floor((grid.width + gutter) / (minimum + gutter)))
        tryCompare(grid, "cols", columns)
        verify(waitForPolish(win))
        grid = shelfCover(ids[0]).parent
        compare(grid.minimumCardWidth, minimum)
        const height = data.size === "none"
            ? 3 * win.textHeight + 3 * K.Units.smallSpacing + 2 * K.Units.mediumSpacing
            : scale * Math.min(13 * K.Units.gridUnit, win.height * .279)
        compare(grid.cardHeight, height)
        // The shelf makes the covers near its view only, so each cover is checked in view.
        const xs = new Set()
        for (const name of ids) {
            const cover = shelfCover(name)
            grid = cover.parent
            xs.add(cover.x)
            verify(cover.width >= grid.minimumCardWidth, name + " is at least the readable card width")
            fuzzyCompare(cover.width, (grid.width - (columns - 1) * gutter) / columns, 0.5,
                         name + " shares the available shelf width")
            verify(cover.x + cover.width <= grid.width + 0.5, name + " fits the shelf")
            const counts = findVisibleItem(cover.contentItem, item => item.objectName === "coverCounts")
            const caption = counts.parent.parent
            const jacket = coverJacket(cover)
            if (data.size === "none") {
                compare(jacket, null, name + " has no artwork")
                compare(String(cover.background.color), cover.artwork.paper, name + " retains its paper color")
                const title = findVisibleItem(caption, item => item.text === cover.Accessible.name)
                verify(title, name + " title is visible")
                compare(String(title.color), cover.artwork.ink, name + " retains its ink color")
                compare(counts.text, win.bookCounts(cover.modelData).join("   ·   "), name + " retains its counts")
                verify(caption.y >= 0, name + " caption starts inside the card")
            } else {
                const artworkBottom = jacket.mapToItem(cover.contentItem, 0, jacket.height).y
                verify(caption.y >= artworkBottom, name + " caption is below the artwork")
            }
            verify(caption.y + caption.height <= cover.contentItem.height + 0.5, name + " caption stays inside the card")
        }
        compare(xs.size, columns, "Covers sit in " + columns + " columns")
    }

    function test_wideShelfFillsEachFullRow() {
        fixture.setSetting("Shelf/cardSize", "small")
        const books = Array.from({length: 20}, (_, index) => ({id: "wide-" + index, title: "Notebook " + index}))
        openSizedWindow({fixtureBooks: books, fixtureNotes: []})
        win.width = 2600
        tryCompare(win, "width", 2600)
        const shelf = findChild(win.contentItem, "shelfList")
        tryVerify(() => shelf.cols > 5, 5000, "A wide shelf fits more than five small cards")
        verify(waitForPolish(win))

        const ids = win.subbooks(null).map(book => book.id)
        const first = shelfCover(ids[0])
        const row = first.parent
        const columns = shelf.cols
        const firstX = first.x
        const last = shelfCover(ids[columns - 1])
        compare(last.parent, row)
        fuzzyCompare(last.x + last.width, row.width, 0.5, "The row reaches the right shelf margin")
        compare(shelfCover(ids[columns]).x, firstX, "The next notebook starts the next row")
    }

    // A size change resizes the cards at once: larger sizes never add columns (JOPL-0134).
    function test_cardSizeChangeResizesTheShelf() {
        openSizedWindow({fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        // The shelf makes new lines of covers for a new column count, so each measure finds the cover.
        const measure = () => ({cols: shelfCover("work").parent.cols, width: shelfCover("work").width, height: shelfCover("work").height})
        win.setCardSizePreference("small")
        verify(waitForPolish(win))
        const small = measure()
        win.setCardSizePreference("medium")
        verify(waitForPolish(win))
        const medium = measure()
        win.setCardSizePreference("large")
        verify(waitForPolish(win))
        const large = measure()
        verify(small.cols >= medium.cols && medium.cols >= large.cols, JSON.stringify([small, medium, large]))
        verify(large.width > small.width, "Large cards are wider than small ones")
        verify(large.height > small.height, "Large cards are taller than small ones")
        compare(fixture.settingsValues()["Shelf/cardSize"], "large")
        win.setCardSizePreference("huge")
        compare(win.cardSize, "large", "An unknown size is ignored")
        win.setCardSizePreference("none")
        verify(waitForPolish(win))
        verify(measure().height < medium.height, "Removing the artwork shortens the card")
        compare(coverJacket(shelfCover("work")), null)
        win.setCardSizePreference("medium")
        verify(waitForPolish(win))
        compare(measure(), medium, "Restoring the size restores the card dimensions")
        verify(coverJacket(shelfCover("work")), "Restoring the size brings the artwork back")
    }

    // Rows with titles, creation and update times in three different orders (JOPL-0135).
    readonly property var orderedBooks: [
        {id: "b1", title: "Beta", created_time: 3000, updated_time: 1000},
        {id: "b2", title: "alpha", created_time: 1000, updated_time: 2000},
        {id: "b3", title: "Gamma", created_time: 2000, updated_time: 3000},
        {id: "b1a", title: "Inner Zeta", parent_id: "b1", created_time: 1000, updated_time: 2000},
        {id: "b1b", title: "Inner Eta", parent_id: "b1", created_time: 2000, updated_time: 1000}
    ]
    readonly property var orderedNotes: [
        {id: "n1", parent_id: "b1", title: "Delta", body: "", markup_language: 1, created_time: 2000, updated_time: 1000},
        {id: "n2", parent_id: "b1", title: "charlie", body: "", markup_language: 1, created_time: 1000, updated_time: 3000},
        {id: "n3", parent_id: "b1", title: "Echo", body: "", markup_language: 1, created_time: 3000, updated_time: 2000}
    ]

    function test_sortOrders_data() {
        return [
            {tag: "title-asc", shelf: ["b2", "b1", "b3"], inner: ["b1b", "b1a"], notes: ["n2", "n1", "n3"]},
            {tag: "title-desc", shelf: ["b3", "b1", "b2"], inner: ["b1a", "b1b"], notes: ["n3", "n1", "n2"]},
            {tag: "updated-desc", shelf: ["b3", "b2", "b1"], inner: ["b1a", "b1b"], notes: ["n2", "n3", "n1"]},
            {tag: "updated-asc", shelf: ["b1", "b2", "b3"], inner: ["b1b", "b1a"], notes: ["n1", "n3", "n2"]},
            {tag: "created-desc", shelf: ["b1", "b3", "b2"], inner: ["b1b", "b1a"], notes: ["n3", "n1", "n2"]},
            {tag: "created-asc", shelf: ["b2", "b3", "b1"], inner: ["b1a", "b1b"], notes: ["n2", "n1", "n3"]}
        ]
    }

    // Each stored sort order (JOPL-0135) orders the shelf, the sidebar notebooks and the notes.
    function test_sortOrders(data) {
        fixture.setSetting("Shelf/notebookOrder", data.tag)
        fixture.setSetting("Shelf/noteOrder", data.tag)
        openWindow({fixtureBooks: orderedBooks, fixtureNotes: orderedNotes})
        compare(win.notebookOrder, data.tag)
        compare(win.noteOrder, data.tag)
        compare(win.subbooks(null).map(book => book.id), data.shelf)
        const shelf = data.shelf.map(id => shelfCover(id))
        for (let i = 1; i < shelf.length; ++i)
            verify(shelf[i].y > shelf[i - 1].y || (shelf[i].y === shelf[i - 1].y && shelf[i].x > shelf[i - 1].x),
                   data.shelf[i] + " is after " + data.shelf[i - 1] + " on the shelf")
        win.showBook(win.byId.get("b1"))
        tryVerify(() => win.book?.id === "b1")
        const rows = []
        for (let row = 0; row < win.sidebarRows.count; ++row) {
            const entry = win.sidebarRows.entry(row)
            if (entry.folder || entry.note)
                rows.push((entry.folder ?? entry.note).id)
        }
        compare(rows, data.inner.concat(data.notes))
    }

    // A changed order applies at once, ties keep a stable order, and an unknown order is ignored.
    function test_sortOrderChangeAppliesAtOnce() {
        openWindow({fixtureBooks: orderedBooks, fixtureNotes: orderedNotes})
        compare(win.notebookOrder, "title-asc")
        compare(win.noteOrder, "updated-desc")
        compare(win.subbooks(null).map(book => book.id), ["b2", "b1", "b3"])
        win.setSortPreference("notebookOrder", "updated-desc")
        compare(win.subbooks(null).map(book => book.id), ["b3", "b2", "b1"])
        compare(win.books.rows().filter(book => !book.parent_id).map(book => book.id), ["b3", "b2", "b1"])
        win.setSortPreference("noteOrder", "created-asc")
        compare(win.children(win.byId.get("b1")).map(note => note.id), ["n2", "n1", "n3"])
        const stored = fixture.settingsValues()
        compare(stored["Shelf/notebookOrder"], "updated-desc")
        compare(stored["Shelf/noteOrder"], "created-asc")
        win.setSortPreference("noteOrder", "size-asc")
        compare(win.noteOrder, "created-asc")
        // Rows without the key's time follow the rows with one, then sort by title, and the source's
        // order breaks a remaining tie. Library's row views sort since JOPL-0210, so the rows go
        // through a library.
        win.destroy()
        openWindow({fixtureBooks: [{id: "same-1", title: "Same"}, {id: "same-2", title: "Same"}, {id: "x", title: "X"}],
                    fixtureNotes: [{id: "b", parent_id: "x", title: "b"}, {id: "a", parent_id: "x", title: "a"},
                                   {id: "c", parent_id: "x", title: "c", created_time: 5}]})
        tryVerify(() => win.books.count === 3 && win.notes.count === 3)
        win.setSortOrder("noteOrder", "created-desc")
        compare(win.children(win.byId.get("x")).map(row => row.title), ["c", "a", "b"])
        win.setSortOrder("notebookOrder", "title-desc")
        compare(win.subbooks(null).map(row => row.id), ["x", "same-1", "same-2"])
    }

    TextMetrics { id: promptMetrics }
    FontMetrics { id: titleMetrics }

    // The title has priority in a note row: the date takes the space the whole title leaves, in
    // its short form when the long one does not fit, and hides when neither fits. The row keeps
    // a hidden date as its tooltip and accessible description. Rows keep one height.
    function test_noteRowDateGivesWayToTitle() {
        const notes = Sample.notes()
        const brief = notes.find(note => note.id === "cache")
        const medium = notes.find(note => note.id === "login")
        const lengthy = notes.find(note => note.id === "sso")
        brief.title = "Cache"
        lengthy.title = "Password reset/change with Persona SSO for every regional support desk"
        openWindow({fixtureBooks: Sample.books, fixtureNotes: notes})
        win.openBook(win.byId.get("proc"))
        tryVerify(() => win.book?.id === "proc" && win.current && !win.pending)
        const sidebar = findChild(win.contentItem, "sidebarList")
        const dateOf = note => Qt.formatDate(new Date(note.updated_time), "d MMM yyyy")
        const rowOf = id => {
            sidebar.positionViewAtIndex(win.sidebarIndex(id), ListView.Contain)
            return sidebarEntry(id, sidebar)
        }

        const briefRow = rowOf("cache")
        compare(findChild(briefRow, "noteRowDate").text, "Updated " + dateOf(brief), "A brief title keeps the long date")
        verify(findChild(briefRow, "noteRowDate").visible)
        compare(briefRow.Accessible.description, "Note")

        const mediumRow = rowOf("login")
        const label = mediumRow.contentItem
        verify(label.dateSpace < Math.ceil(dateMetrics.advanceWidth("Updated " + dateOf(medium))),
               "The fixture title leaves too little room for the long date")
        compare(findChild(mediumRow, "noteRowDate").text, dateOf(medium), "A mid-length title gets the short date")
        verify(!findChild(mediumRow, "noteRowTitle").truncated, "The mid-length title shows whole")
        compare(mediumRow.Accessible.description, "Note")

        const longRow = rowOf("sso")
        const date = "Updated " + dateOf(lengthy)
        compare(longRow.contentItem.date, date)
        verify(!findChild(longRow, "noteRowDate").visible, "The date gives way to the lengthy title")
        compare(longRow.Accessible.description, "Note, " + date)
        compare(longRow.Controls.ToolTip.text, lengthy.title + " · " + date)
        compare(longRow.height, briefRow.height)
        compare(mediumRow.height, briefRow.height)
    }
    FontMetrics {id: dateMetrics; font: win ? win.smallFont : Qt.application.font}

    function test_toolbarKeepsOneRow_data() {
        return [
            {tag: "default window", properties: {}, compact: false},
            {tag: "720 px at 16 pt", properties: {width: 720, height: 600, font: Qt.font({pointSize: 16})}, compact: true}
        ]
    }

    // At a narrow width the note actions show their icons only, so the toolbar keeps one row.
    // Their text stays the accessible name and becomes the tooltip.
    function test_toolbarKeepsOneRow(data) {
        openSizedWindow(Object.assign({fixtureBooks: Sample.books, fixtureNotes: Sample.notes()}, data.properties))
        win.openBook(win.byId.get("proc"))
        tryVerify(() => win.book?.id === "proc" && win.current && !win.pending)
        win.searchOpened = true
        const library = visibleItem(item => item.objectName === "libraryAction", "Library action")
        const edit = visibleItem(item => item.objectName === "editNoteAction", "Edit note")
        const back = visibleItem(item => item.objectName === "backToSearchResults", "Back to results")
        const newNote = visibleItem(item => item.objectName === "newNoteAction", "New note")
        const toolbar = library.parent.parent
        compare(toolbar.compact, data.compact)
        verify(!toolbar.stacked, "The toolbar keeps one row")
        const libraryY = library.mapToItem(win.contentItem, 0, library.height / 2).y
        const editY = edit.mapToItem(win.contentItem, 0, edit.height / 2).y
        // A stacked toolbar puts the actions a whole row lower. Styles may center buttons of
        // different heights a pixel or two apart, as Fusion does on macOS.
        verify(Math.abs(libraryY - editY) < library.height / 2, "The actions share the navigation's row: " + libraryY + " vs " + editY)
        const display = data.compact ? Controls.AbstractButton.IconOnly : Controls.AbstractButton.TextBesideIcon
        for (const [action, text] of [[edit, "Edit note"], [back, "Back to results"], [newNote, "New note"]]) {
            compare(action.display, display, text + " display")
            compare(action.text, text)
            compare(action.Accessible.name, text)
            verify(action.Controls.ToolTip.text.startsWith(text), text + " tooltip: " + action.Controls.ToolTip.text)
        }
        back.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(back.Controls.ToolTip, "visible", data.compact, 5000, "An icon-only action names itself on focus")
    }

    function test_toolbarSpacing_data() {
        return [
            {tag: "default window", properties: {}},
            {tag: "720 px at 16 pt", properties: {width: 720, height: 600, font: Qt.font({pointSize: 16})}}
        ]
    }

    // Toolbar insets, item gaps and search field width (JOPL-0036).
    function test_toolbarSpacing(data) {
        openSizedWindow(Object.assign({fixtureBooks: Sample.books, fixtureNotes: Sample.notes()}, data.properties))
        const library = visibleItem(item => item.objectName === "libraryAction", "Library action")
        const navigation = library.parent
        const toolbar = navigation.parent
        compare(toolbar.x, K.Units.gridUnit)
        compare(win.contentItem.width - toolbar.x - toolbar.width, K.Units.gridUnit)
        compare(toolbar.y, K.Units.largeSpacing + K.Units.smallSpacing / 2)
        compare(navigation.spacing, K.Units.largeSpacing)
        compare(toolbar.columnSpacing, K.Units.largeSpacing)

        const field = visibleItem(item => item.objectName === "searchField", "Search field")
        verify(field.width <= win.width * .4 + .5, "Search width " + field.width + " is at most 40% of " + win.width)
        promptMetrics.font = field.font
        promptMetrics.text = field.placeholderText
        const prompt = Math.ceil(promptMetrics.advanceWidth) + field.leftPadding + field.rightPadding
        if (prompt <= win.width * .4)
            verify(field.width >= prompt, "Search width " + field.width + " shows the whole prompt (" + prompt + ")")
    }

    // A long note at the top of Procedures, so the reader and the editor can scroll.
    function longNoteLibrary() {
        const notes = Sample.notes()
        const paragraphs = Array.from({length: 120}, (_, index) =>
            "Paragraph " + index + " explains one step of the long procedure in enough words to wrap.")
        notes.unshift({id: "long", parent_id: "proc", title: "Long procedure", body: paragraphs.join("\n\n"),
                       markup_language: 1, updated_time: notes[0].updated_time + 1000})
        return {fixtureBooks: Sample.books, fixtureNotes: notes}
    }

    // JOPL-0212: a note long enough that the reader lays it out in parts. JOPL-0217: with `html`,
    // the same note as HTML.
    function partsNoteLibrary(html = false) {
        const notes = Sample.notes()
        const blocks = []
        for (let index = 0; index < 1500; ++index) {
            if (html) {
                blocks.push(index % 100 === 50 ? "<pre>echo step " + index + "</pre>"
                    : "<p>Paragraph " + index + " of the very long note, with <a href=\"https://example.com/" + index + "\">a link</a> to follow.</p>")
            } else {
                blocks.push(index % 100 === 50 ? "```sh\necho step " + index + "\n```"
                    : "Paragraph " + index + " of the very long note, with [a link](https://example.com/" + index + ") to follow.")
            }
        }
        notes.unshift({id: "long", parent_id: "proc", title: "Very long procedure", body: blocks.join(html ? "\n" : "\n\n"),
                       markup_language: html ? 2 : 1, updated_time: notes[0].updated_time + 1000})
        return {fixtureBooks: Sample.books, fixtureNotes: notes}
    }

    // The items under `root` that match, visible or not.
    function allItems(root, matches, found = []) {
        if (matches(root))
            found.push(root)
        for (const child of root.children)
            allItems(child, matches, found)
        return found
    }

    function shownBody(text) {
        return allItems(win.contentItem, item => item.objectName === "noteBody" && item.visible
                        && item.getText(0, item.length).includes(text)).length > 0
    }

    function partItems() {
        return allItems(win.contentItem, item => item.objectName === "noteSectionPart")
    }

    // JOPL-0212: the reader lays out a long note in parts, only near the view. Scrolling lays out the
    // parts that come into view, links in them take the focus, and the view keeps its place when
    // the note column changes width. JOPL-0217: only the parts near the view have items, and the
    // same holds for a long HTML note.
    function test_longNoteLaysOutPartsNearTheView_data() {
        return [{tag: "Markdown", html: false}, {tag: "HTML", html: true}]
    }
    function test_longNoteLaysOutPartsNearTheView(data) {
        openWindow(partsNoteLibrary(data.html))
        win.openBook(win.byId.get("proc"))
        tryVerify(() => win.current?.id === "long" && !win.pending)
        const view = visibleItem(item => item.objectName === "readerScroll", "Reader").contentItem
        tryVerify(() => partItems().length > 0, 5000, "The long note is in parts")
        tryVerify(() => shownBody("Paragraph 0 of"), 5000, "The first part is laid out")
        // The column holds every part, so the view can scroll far beyond the parts that have items.
        tryVerify(() => view.contentHeight > 20 * view.height, 5000, "The column is as tall as the whole note: " + view.contentHeight)
        const near = partItems().length
        verify(near < 20, "Only the parts near the view have items: " + near)
        verify(!shownBody("Paragraph 1499 of"), "The last part is not laid out yet")

        let height = -1
        tryVerify(() => {
            view.contentY = view.originY + view.contentHeight - view.height
            const settled = view.contentHeight === height
            height = view.contentHeight
            return settled && shownBody("Paragraph 1499 of")
        }, 10000, "Scrolling to the end lays out the last part")
        verify(!shownBody("Paragraph 0 of"), "Parts far from the view are not laid out")

        // A link in a laid-out part takes the focus from the keyboard.
        findChild(win.contentItem, "readerScroll").forceActiveFocus()
        for (let step = 0; step < 40 && win.activeFocusItem?.objectName !== "readerLink"; ++step)
            keyClick(Qt.Key_Tab)
        compare(win.activeFocusItem?.objectName, "readerLink")
        verify(/^https:\/\/example\.com\/\d+$/.test(win.activeFocusItem.href))

        // The reader keeps its place in the note when the sidebar hides (JOPL-0202).
        const focusedHref = win.activeFocusItem.href
        view.contentY = view.originY + (view.contentHeight - view.height) / 2
        verify(waitForRendering(win.contentItem))
        compare(win.activeFocusItem?.href, focusedHref, "The part with the focused link keeps its item")
        // The parts around the view finish laying out first, as when a person reads there.
        tryVerify(() => partItems().every(part => part.laidOut), 5000, "The parts around the view are laid out")
        // The part with the focused link stays laid out far below, so look only inside the view. A
        // section can be taller than the view, as an HTML part is, so take the paragraph at the
        // view's top. The line at the view's top can be cut by the view's top edge, so its paragraph
        // starts above the view; then take the next paragraph.
        const markerTop = body => {
            const text = body.getText(0, body.length)
            const markers = /Paragraph \d+ of/g
            markers.lastIndex = body.positionAt(0, Math.max(0, body.mapFromItem(view, 0, 0).y))
            for (let marker = markers.exec(text); marker; marker = markers.exec(text)) {
                const rectangle = body.positionToRectangle(marker.index)
                const top = body.mapToItem(view, rectangle.x, rectangle.y).y
                if (top >= 0)
                    return {marker: marker[0], top: top, lineHeight: rectangle.height}
            }
            return null
        }
        // Where the scroll stops depends on the part heights, which vary with timing. Move the view
        // so its top edge cuts the first line of a paragraph, so that case is always tested.
        const shownMarker = () => {
            for (const body of allItems(win.contentItem, item => item.objectName === "noteBody" && item.visible)) {
                const top = body.mapToItem(view, 0, 0).y
                const found = top < view.height && top + body.height > 0 ? markerTop(body) : null
                if (found && found.top < view.height)
                    return found
            }
            return null
        }
        let cut = null
        tryVerify(() => !!(cut = shownMarker()), 10000, "A paragraph starts in the view")
        view.contentY += cut.top + cut.lineHeight / 2
        verify(waitForRendering(win.contentItem))
        tryVerify(() => partItems().every(part => part.laidOut), 5000, "The parts around the view are laid out")
        let first = null
        tryVerify(() => !!(first = shownMarker()), 10000, "A paragraph shows in the view")
        verify(first.marker !== cut.marker, "The paragraph cut by the view's top is not taken")
        const marker = first.marker
        keyClick(Qt.Key_F9)
        tryCompare(sidebarList(), "visible", false)
        tryVerify(() => partItems().every(part => part.laidOut), 5000, "The parts lay out at the new width")
        tryVerify(() => shownBody(marker), 5000, "The section that was in view is still laid out")
        const again = allItems(win.contentItem, item => item.objectName === "noteBody" && item.visible
            && item.getText(0, item.length).includes(marker))[0]
        const text = again.getText(0, again.length)
        const rectangle = again.positionToRectangle(text.indexOf(marker))
        const top = again.mapToItem(view, rectangle.x, rectangle.y).y
        verify(top > -view.height && top < view.height, "The paragraph stays in view: " + top)
    }

    function windowContent(name) {
        for (let i = 0; i < win.contentData.length; ++i) {
            if (win.contentData[i].objectName === name)
                return win.contentData[i]
        }
        return null
    }

    function flickableOf(item) {
        for (let node = item; node; node = node.parent) {
            if (node instanceof Flickable)
                return node
        }
        return null
    }

    function scrollFraction(view) {
        return (view.contentY - view.originY) / (view.contentHeight - view.height)
    }

    // Scrolls to the middle of the note once it is laid out, draws the frame, and returns the
    // scroll position as a fraction.
    function scrollToMiddle(view) {
        let height = -1
        tryVerify(() => {
            const settled = view.contentHeight === height
            height = view.contentHeight
            return settled && height > 2 * view.height
        }, 5000, "The note is laid out and long enough to scroll")
        view.contentY = view.originY + (view.contentHeight - view.height) / 2
        verify(waitForRendering(win.contentItem))
        return scrollFraction(view)
    }

    function sidebarList() {
        return findChild(win.contentItem, "sidebarList")
    }

    function expectSidebar(shown, description) {
        const action = findChild(win.contentItem, "sidebarAction")
        tryCompare(sidebarList(), "visible", shown, 5000, description)
        compare(action.checked, shown, description + ": action state")
        // The state that the accessibility bridge publishes to AT-SPI.
        const published = fixture.accessibleState(action)
        verify(published.checkable, description + ": published as checkable")
        compare(published.checked, shown, description + ": published checked state")
        verify(waitForPolish(win))
    }

    // Without the sidebar, the note column keeps the reading measure in the middle of the page.
    function expectCentredColumn(column, description) {
        const page = findChild(win.contentItem, "readerPage")
        verify(column.width <= page.measure + 1, description + ": width " + column.width + " within " + page.measure)
        // The reader centres its column in the area beside its scroll bar.
        const area = column.objectName === "readerColumn" ? column.parent : page
        const left = column.mapToItem(area, 0, 0).x
        verify(left > 0, description + ": the column has free space to its left")
        fuzzyCompare(left, area.width - left - column.width, 1.5, description + ": centred")
    }

    function test_sidebarToggle_data() {
        return [{tag: "reader", editing: false}, {tag: "editor", editing: true}]
    }

    // F9 and the bottom-left toggle collapse and expand the sidebar in the reader and editor.
    function test_sidebarToggle(data) {
        openWindow(longNoteLibrary())
        const shortcut = windowContent("sidebarShortcut")
        compare(shortcut.nativeText, "F9")
        win.openBook(win.byId.get("proc"))
        tryVerify(() => win.current?.id === "long" && !win.pending)
        const sidebar = sidebarList()
        expectSidebar(true, "Shown by default")
        const panel = findChild(win.contentItem, "notebookSidebar")
        const action = findChild(win.contentItem, "sidebarAction")
        const expandedWidth = panel.width
        const expandedTogglePosition = action.mapToItem(win.contentItem, 0, 0)
        const statusBar = findChild(win.contentItem, "statusBar")
        const statusTop = statusBar.mapToItem(win.contentItem, 0, 0).y
        verify(Math.abs(statusTop - expandedTogglePosition.y - action.height) <= K.Units.largeSpacing)
        const longRow = sidebarEntry("long", sidebar)
        verify(longRow.highlighted)
        const sidebarY = sidebar.contentY

        let view
        let column
        let body
        if (data.editing) {
            win.edit(false)
            tryCompare(win, "editing", true)
            body = visibleItem(item => item.objectName === "draftBody", "Draft body")
            body.textArea.insert(0, "Draft text. ")
            body.textArea.cursorPosition = 40
            view = flickableOf(body.textArea)
            column = findChild(win.contentItem, "draftColumn")
        } else {
            view = visibleItem(item => item.objectName === "readerScroll", "Reader").contentItem
            column = findChild(win.contentItem, "readerColumn")
        }
        const fraction = scrollToMiddle(view)
        const draft = body?.text

        verify(win.focusSidebarRow(win.sidebarIndex("long")))
        verify(longRow.activeFocus)
        keyClick(Qt.Key_F9)
        expectSidebar(false, "F9 hides the sidebar")
        verify(action.visible, "The toggle stays visible")
        compare(action.text, "Expand sidebar")
        verify(panel.width > 0 && panel.width < expandedWidth / 2, "Collapsed to a thin rail")
        compare(action.mapToItem(win.contentItem, 0, 0), expandedTogglePosition)
        compare(windowContent("sidebarStatus").Accessible.name, "Sidebar hidden")
        compare(String(fixture.settingsValues()["Layout/showSidebar"]), "false")
        expectCentredColumn(column, data.tag + " without the sidebar")
        tryVerify(() => Math.abs(scrollFraction(view) - fraction) < .02, 5000,
                  "The " + data.tag + " keeps its scroll position: " + scrollFraction(view) + " vs " + fraction)
        if (data.editing) {
            verify(body.textArea.activeFocus, "The draft takes the focus from the hidden sidebar")
            compare(body.text, draft)
            compare(body.textArea.cursorPosition, 40)
            verify(win.editing)
        } else {
            verify(findChild(win.contentItem, "readerScroll").activeFocus, "The reader takes the focus from the hidden sidebar")
        }

        mouseClick(action)
        expectSidebar(true, "The action shows the sidebar")
        compare(windowContent("sidebarStatus").Accessible.name, "Sidebar shown")
        compare(String(fixture.settingsValues()["Layout/showSidebar"]), "true")
        verify(sidebarEntry("long", sidebar).highlighted, "The sidebar keeps its selection")
        // The column stays in the middle of the note pane beside the sidebar too, so F9 does not
        // move the text sideways.
        expectCentredColumn(column, data.tag + " beside the sidebar")
        fuzzyCompare(sidebar.contentY, sidebarY, 1)
        tryVerify(() => Math.abs(scrollFraction(view) - fraction) < .02, 5000, "The " + data.tag + " keeps its scroll position")
        if (data.editing) {
            compare(body.text, draft)
            compare(body.textArea.cursorPosition, 40)
        }

        // The action follows F9 after a click replaced its checked binding.
        keyClick(Qt.Key_F9)
        expectSidebar(false, "F9 after a click")
        keyClick(Qt.Key_F9)
        expectSidebar(true, "F9 again")
    }

    function test_sidebarResizeKeepsItsWidth() {
        openWindow(longNoteLibrary())
        verify(!win.narrow)
        win.openBook(win.byId.get("proc"))
        tryVerify(() => win.current?.id === "long" && !win.pending)
        const panel = findChild(win.contentItem, "notebookSidebar")
        const divider = findChild(win.contentItem, "sidebarDivider")
        const page = findChild(win.contentItem, "readerPage")
        expectSidebar(true, "Shown before dragging")
        const defaultWidth = panel.width
        const draggedWidth = defaultWidth + 3 * win.u
        const handle = divider.mapToItem(win.contentItem, divider.width / 2, divider.height / 2)
        mouseDrag(win.contentItem, handle.x, handle.y, draggedWidth - defaultWidth, 0)
        tryCompare(panel, "width", draggedWidth)
        compare(Number(fixture.settingsValues()["Layout/sidebarWidth"]), draggedWidth)
        tryCompare(page, "width", win.contentItem.width - draggedWidth)

        keyClick(Qt.Key_F9)
        expectSidebar(false, "Collapse the resized sidebar")
        verify(!divider.enabled, "The rail is not resizable")
        mouseClick(findChild(win.contentItem, "sidebarAction"))
        expectSidebar(true, "Open it at the saved width")
        compare(panel.width, draggedWidth)

        divider.forceActiveFocus()
        keyClick(Qt.Key_Left)
        const keyboardWidth = draggedWidth - win.u
        tryCompare(panel, "width", keyboardWidth)
        compare(Number(fixture.settingsValues()["Layout/sidebarWidth"]), keyboardWidth)
        win.destroy()
        win = null
        openWindow(longNoteLibrary())
        win.openBook(win.byId.get("proc"))
        tryVerify(() => win.current?.id === "long" && !win.pending)
        const restoredPanel = findChild(win.contentItem, "notebookSidebar")
        tryCompare(restoredPanel, "width", keyboardWidth)
        win.restoreDefaultPreferences()
        tryCompare(restoredPanel, "width", defaultWidth)

        findChild(win.contentItem, "readerScroll").forceActiveFocus()
        win.width = 720
        tryCompare(win, "narrow", true)
        expectSidebar(false, "At a narrow width, the sidebar starts collapsed")
        keyClick(Qt.Key_F9)
        expectSidebar(true, "Open the narrow sidebar over the note")
        const overlayDivider = findChild(win.contentItem, "sidebarDivider")
        const overlayHandle = overlayDivider.mapToItem(win.contentItem, overlayDivider.width / 2, overlayDivider.height / 2)
        const overlayWidth = restoredPanel.width + 2 * win.u
        mouseDrag(win.contentItem, overlayHandle.x, overlayHandle.y, 2 * win.u, 0)
        tryCompare(restoredPanel, "width", overlayWidth)
        const overlayPage = findChild(win.contentItem, "readerPage")
        compare(overlayPage.width, win.contentItem.width - restoredPanel.railWidth)
    }

    // The choice survives a restart; the shelf of a notebook with child notebooks keeps its sidebar.
    function test_sidebarChoicePersists() {
        fixture.setSetting("Layout/showSidebar", false)
        openWindow(longNoteLibrary())
        win.openBook(win.byId.get("work"))
        tryVerify(() => win.book?.id === "work" && win.onShelf)
        verify(waitForPolish(win))
        verify(sidebarList().visible, "The shelf keeps its sidebar")
        verify(!findChild(win.contentItem, "sidebarAction").visible, "The shelf has no sidebar action")
        verify(!windowContent("sidebarShortcut").enabled)
        win.openBook(win.byId.get("proc"))
        tryVerify(() => win.current?.id === "long" && !win.pending)
        expectSidebar(false, "A stored hidden sidebar stays hidden")
        expectCentredColumn(findChild(win.contentItem, "readerColumn"), "Reader after a restart")
        compare(windowContent("sidebarStatus").Accessible.name, "", "Opening the window announces nothing")

        keyClick(Qt.Key_F9)
        expectSidebar(true, "F9 shows it")
        win.destroy()
        win = null
        openWindow(longNoteLibrary())
        win.openBook(win.byId.get("proc"))
        tryVerify(() => win.current?.id === "long" && !win.pending)
        expectSidebar(true, "A stored shown sidebar")
    }

    function test_narrowNotebookView_data() {
        const narrow = {width: 720, height: 600, font: Qt.font({pointSize: 16})}
        return [{tag: "reader at 720 px, 16 pt", editing: false, properties: narrow},
                {tag: "editor at 720 px, 16 pt", editing: true, properties: narrow}]
    }

    // Below the breakpoint the rail stays visible and the sidebar opens over the note on demand.
    // Crossing the breakpoint keeps the note, the focus and the stored choice.
    function test_narrowNotebookView(data) {
        openSizedWindow(Object.assign(longNoteLibrary(), data.properties))
        verify(win.narrow, "720 px is below the breakpoint")
        win.openBook(win.byId.get("proc"))
        tryVerify(() => win.current?.id === "long" && !win.pending)
        const page = findChild(win.contentItem, "readerPage")
        expectSidebar(false, "Hidden by default in a narrow window")
        const railWidth = findChild(win.contentItem, "notebookSidebar").width
        verify(railWidth > 0 && findChild(win.contentItem, "sidebarAction").visible, "The rail keeps the toggle visible")
        compare(page.width, win.contentItem.width - railWidth, "The note fills the area beside the rail")
        compare(fixture.settingsValues()["Layout/showSidebar"], undefined)

        let view
        let body
        let column = findChild(win.contentItem, "readerColumn")
        if (data.editing) {
            win.edit(false)
            tryCompare(win, "editing", true)
            body = visibleItem(item => item.objectName === "draftBody", "Draft body")
            body.textArea.insert(0, "Draft text. ")
            body.textArea.cursorPosition = 40
            view = flickableOf(body.textArea)
            column = findChild(win.contentItem, "draftColumn")
            body.textArea.forceActiveFocus()
        } else {
            view = visibleItem(item => item.objectName === "readerScroll", "Reader").contentItem
            findChild(win.contentItem, "readerScroll").forceActiveFocus()
        }
        const draft = body?.text
        const focusedNote = win.activeFocusItem
        expectCentredColumn(column, data.tag)

        // F9 opens the sidebar over the note and focuses the open note's row.
        keyClick(Qt.Key_F9)
        expectSidebar(true, "F9 opens the sidebar")
        compare(page.width, win.contentItem.width - railWidth, "The sidebar opens over the note")
        compare(windowContent("sidebarStatus").Accessible.name, "Sidebar shown")
        tryVerify(() => sidebarEntry("long", sidebarList()).activeFocus, 5000, "The open note's row takes the focus")
        // Escape closes it and returns the focus; it does not cancel a draft.
        keyClick(Qt.Key_Escape)
        expectSidebar(false, "Escape closes the sidebar")
        compare(win.activeFocusItem, focusedNote, "The focus returns to the note")
        compare(win.editing, data.editing)
        compare(fixture.settingsValues()["Layout/showSidebar"], undefined, "Opening it over the note stores nothing")

        if (!data.editing) {
            // Picking a note opens it and closes the sidebar.
            mouseClick(findChild(win.contentItem, "sidebarAction"))
            expectSidebar(true, "The action opens the sidebar")
            mouseClick(sidebarEntry("gate", sidebarList()))
            tryVerify(() => win.current?.id === "gate" && !win.pending)
            expectSidebar(false, "A picked note closes the sidebar")
            tryVerify(() => findChild(win.contentItem, "readerScroll").activeFocus, 5000, "The reader takes the focus")
            // A press on the note beside the open sidebar closes it too.
            keyClick(Qt.Key_F9)
            expectSidebar(true, "F9 opens it again")
            const scrim = findChild(win.contentItem, "sidebarScrim")
            mouseClick(scrim, scrim.width / 2, scrim.height / 2)
            expectSidebar(false, "A press beside the sidebar closes it")
            win.openNote(win.byId.get("long") ?? win.notes.rows().find(note => note.id === "long"))
            tryVerify(() => win.current?.id === "long" && !win.pending)
            findChild(win.contentItem, "readerScroll").forceActiveFocus()
        }

        // Crossing the breakpoint keeps the draft, the caret, the scroll position and the focus.
        const fraction = scrollToMiddle(view)
        const focused = win.activeFocusItem
        const wide = Math.ceil(48 * K.Units.gridUnit) + 100
        win.width = wide
        tryCompare(win, "narrow", false)
        expectSidebar(true, "Above the breakpoint the stored choice (shown) applies")
        tryVerify(() => Math.abs(scrollFraction(view) - fraction) < .02, 5000,
                  "Wide: scroll " + scrollFraction(view) + " vs " + fraction)
        compare(win.activeFocusItem, focused, "Wide: the focus stays")
        compare(fixture.settingsValues()["Layout/showSidebar"], undefined, "Crossing stores nothing")
        if (data.editing) {
            compare(body.text, draft)
            compare(body.textArea.cursorPosition, 40)
        }

        // A hidden choice above the breakpoint survives a trip below it with the sidebar opened there.
        keyClick(Qt.Key_F9)
        expectSidebar(false, "F9 hides the sidebar above the breakpoint")
        compare(String(fixture.settingsValues()["Layout/showSidebar"]), "false")
        win.width = 720
        tryCompare(win, "narrow", true)
        expectSidebar(false, "Narrow again")
        tryVerify(() => Math.abs(scrollFraction(view) - fraction) < .02, 5000, "Narrow: scroll position kept")
        compare(win.activeFocusItem, focused, "Narrow: the focus stays")
        keyClick(Qt.Key_F9)
        expectSidebar(true, "Opened over the note")
        win.width = wide
        tryCompare(win, "narrow", false)
        expectSidebar(false, "Above the breakpoint the stored choice (hidden) applies")
        verify(findChild(win.contentItem, data.editing ? "draftBody" : "readerScroll").activeFocus
               || (data.editing && body.textArea.activeFocus), "The note takes the focus from the closed sidebar")
        compare(String(fixture.settingsValues()["Layout/showSidebar"]), "false")
        if (data.editing) {
            compare(body.text, draft)
            verify(win.editing)
        }
    }

    // Crossing the breakpoint updates the sidebar announcement when the sidebar shows or hides,
    // so the next F9 always changes the spoken text (Wave 8 review).
    function test_sidebarAnnouncementFollowsTheBreakpoint() {
        openWindow(longNoteLibrary())
        verify(!win.narrow)
        win.openBook(win.byId.get("proc"))
        tryVerify(() => win.current?.id === "long" && !win.pending)
        findChild(win.contentItem, "readerScroll").forceActiveFocus()
        const status = windowContent("sidebarStatus")
        keyClick(Qt.Key_F9)
        compare(status.Accessible.name, "Sidebar hidden")
        keyClick(Qt.Key_F9)
        compare(status.Accessible.name, "Sidebar shown")
        const wide = win.width
        win.width = 720
        tryCompare(win, "narrow", true)
        expectSidebar(false, "Hidden below the breakpoint")
        compare(status.Accessible.name, "Sidebar hidden", "The crossing that hides the sidebar is announced")
        keyClick(Qt.Key_F9)
        expectSidebar(true, "F9 opens the sidebar over the note")
        compare(status.Accessible.name, "Sidebar shown", "Opening it over the note changes the message")
        mouseClick(sidebarEntry("gate", sidebarList()))
        tryVerify(() => win.current?.id === "gate" && !win.pending)
        compare(status.Accessible.name, "Sidebar hidden")
        win.width = wide
        tryCompare(win, "narrow", false)
        expectSidebar(true, "The stored choice (shown) applies above the breakpoint")
        compare(status.Accessible.name, "Sidebar shown", "The crossing that shows the sidebar is announced")
        keyClick(Qt.Key_F9)
        compare(status.Accessible.name, "Sidebar hidden", "Hiding it again changes the message")
    }

    // A focused sidebar stays open over the note when the window becomes narrow.
    function test_focusedSidebarStaysOpenBelowTheBreakpoint() {
        openWindow(longNoteLibrary())
        verify(!win.narrow)
        win.openBook(win.byId.get("proc"))
        tryVerify(() => win.current?.id === "long" && !win.pending)
        expectSidebar(true, "Wide")
        verify(win.focusSidebarRow(win.sidebarIndex("gate")))
        const row = win.activeFocusItem
        win.width = 720
        tryCompare(win, "narrow", true)
        expectSidebar(true, "The focused sidebar opens over the note")
        compare(win.activeFocusItem, row)
        keyClick(Qt.Key_Escape)
        expectSidebar(false, "Escape closes it")
        verify(findChild(win.contentItem, "readerScroll").activeFocus)
    }

    // Search and the notebook view switch at the same window width.
    function test_searchAndNotebookShareTheBreakpoint() {
        openWindow(longNoteLibrary())
        const breakpoint = 48 * K.Units.gridUnit
        verify(breakpoint > win.minimumWidth, "The breakpoint " + breakpoint + " is above the minimum width")
        win.openBook(win.byId.get("proc"))
        tryVerify(() => win.current?.id === "long" && !win.pending)
        const page = findChild(win.contentItem, "readerPage")
        for (const width of [Math.ceil(breakpoint) - 1, Math.ceil(breakpoint)]) {
            win.width = width
            tryCompare(win.contentItem, "width", width)
            verify(waitForPolish(win))
            const narrow = width < breakpoint
            compare(win.narrow, narrow, width + " px")
            compare(win.sidebarOverlay, narrow, width + " px: the sidebar opens over the note")
            const sidebar = findChild(win.contentItem, "notebookSidebar")
            const reservedWidth = narrow ? sidebar.railWidth : sidebar.expandedWidth
            compare(page.width, win.contentItem.width - reservedWidth, width + " px: space reserved for the sidebar")
        }
        win.startSearch()
        findChild(win.contentItem, "searchField").text = "procedure"
        tryVerify(() => !!win.selectedSearchResult, 5000, "A search result is selected")
        const preview = findChild(win.contentItem, "searchPreviewScroll")
        for (const width of [Math.ceil(breakpoint) - 1, Math.ceil(breakpoint)]) {
            win.width = width
            tryCompare(win.contentItem, "width", width)
            verify(waitForPolish(win))
            tryCompare(preview, "visible", width >= breakpoint, 5000, width + " px: search preview beside the results")
        }
    }

    // Sample library edits stay in memory and new notes get Joplin-style IDs (JOPL-0099).
    function test_fixtureEditsStayInMemory() {
        openWindow({fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        compare(win.librarySource, LibrarySource.Fixture)
        win.openBook(win.byId.get("proc"))
        tryVerify(() => win.current?.id === "gate")
        verify(win.canEdit)
        const original = win.current.updated_time

        win.edit(false)
        visibleItem(item => item.objectName === "draftBody", "Draft body").text = "Edited in memory"
        win.save()
        tryVerify(() => !win.editing && !win.pending)
        compare(win.problem, "")
        compare(win.current.id, "gate")
        compare(win.current.body, "Edited in memory")
        verify(win.current.updated_time > original)

        win.edit(true)
        visibleItem(item => item.objectName === "draftTitle", "Draft title").text = "Created note"
        visibleItem(item => item.objectName === "draftBody", "Draft body").text = "Created body"
        win.save()
        tryVerify(() => !win.editing && !win.pending)
        compare(win.problem, "")
        verify(/^[0-9a-f]{32}$/.test(win.current.id), "Created note ID " + win.current.id)
        compare(win.current.parent_id, "proc")
        compare(win.current.title, "Created note")
        compare(win.notes.at(0).id, win.current.id)
        verify(!win.notes.rows().some(note => String(note.id).startsWith("local-")))
        // The search index finds the new note's body (JOPL-0209).
        win.startSearch()
        findChild(win.contentItem, "searchField").text = "Created body"
        tryCompare(win, "query", "Created body")
        tryVerify(() => win.searchResults.notes.length === 1)
        win.closeSearch()
        const keys = fixture.settingsKeys()
        verify(!keys.some(key => /sample|stored/i.test(key)), "No sample edits in settings: " + JSON.stringify(keys))

        // A new window opens the sample rows again: nothing was written outside memory.
        win.destroy()
        win = null
        openWindow({fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        win.openBook(win.byId.get("proc"))
        tryVerify(() => win.current?.id === "gate")
        verify(win.current.body.indexOf("Edited in memory") < 0)
        verify(!win.notes.rows().some(note => note.title === "Created note"))
    }
}
