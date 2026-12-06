import QtQuick
import QtTest
import "../../src" as Faristol

// The large library benchmark (JOPL-0207). It opens Faristol's window on the sync folder that
// generate_library.py wrote, measures loading, search, scrolling and a 5 MB note, prints each
// result against its budget in docs/research/large-library-budgets.md, and fails when one
// budget fails. run-large-library.sh makes the folder in a temporary directory and runs this.
TestCase {
    id: test
    name: "LargeLibrary"
    when: windowShown

    // largelibrarybench.cpp exposes the harness objects as context properties.
    // qmllint disable unqualified
    readonly property var lib: library
    readonly property var bench: harnessBench
    readonly property var startup: harnessStartup
    // qmllint enable unqualified

    property var win
    Component { id: faristol; Faristol.Main {} }
    Component { id: progressWindow; Faristol.StartupProgress {} }

    // The app opens Main through WindowStartup (JOPL-0229): a progress window shows at once and
    // Main builds in slices. A start ends with Main, or with the reason it failed.
    property string startupError
    Connections {
        target: test.startup
        function onReady(window) { test.win = window }
        function onFailed(errors) { test.startupError = errors }
    }

    // The budgets, in ms and KiB.
    readonly property int progressBudget: 200
    readonly property int shelfBudget: 1000
    readonly property int stallBudget: 50
    readonly property int searchStallBudget: 100
    // Building Main stalls the progress window once (JOPL-0229): the owner accepted up to 200 ms
    // during load instead of splitting Main into separately built parts.
    readonly property int loadStallBudget: 200
    readonly property int memoryBudget: 400 * 1024
    readonly property int searchBudget: 200
    // The longest wait for one step (FARISTOL_BENCH_STEP_LIMIT seconds); a step that takes longer
    // is reported as not reached.
    readonly property int stepLimit: bench.stepLimit * 1000

    // {metric, value, unit, budget, pass}; a null budget is reported without a limit.
    // A step that is not reached fails, with or without a budget.
    property var results: []

    // Each result is printed when it is measured too, so a run that the system stops, for
    // example when it runs out of memory, still reports the steps it finished.
    function record(metric, value, unit, budget) {
        const pass = value !== null && (budget === null || value <= budget)
        const result = {metric: metric, value: value, unit: unit, budget: budget, pass: pass}
        results = results.concat([result])
        bench.print(reportLine(result))
    }

    function reportLine(result) {
        const value = result.value === null ? "not reached" : Math.round(result.value) + " " + result.unit
        const budget = result.budget === null ? "no budget" : "budget <= " + result.budget + " " + result.unit
        const verdict = !result.pass ? "FAIL" : result.budget === null ? "INFO" : "PASS"
        return verdict + "  " + result.metric.padEnd(60) + value.padStart(14) + "   " + budget
    }

    function printReport() {
        bench.print("")
        bench.print("Large library benchmark (JOPL-0207)")
        for (const result of results)
            bench.print(reportLine(result))
    }

    // The longest time in which the GUI thread ran no timer, between beginStalls and endStalls.
    property real lastTick: 0
    property real longestStall: 0
    Timer { id: ticker; interval: 5; repeat: true; onTriggered: test.tick() }

    function tick() {
        const now = Date.now()
        longestStall = Math.max(longestStall, now - lastTick)
        lastTick = now
    }

    function beginStalls() {
        lastTick = Date.now()
        longestStall = 0
        ticker.restart()
    }

    function endStalls() {
        tick()
        ticker.stop()
        return longestStall
    }

    // Milestones: a condition, and the time of the first frame drawn while it held.
    property var watched: ({})
    property var reached: ({})
    property int frames: 0

    Connections {
        target: test.win ?? null
        ignoreUnknownSignals: true
        function onFrameSwapped() { test.frame() }
    }
    Connections {
        target: test.startup.progressWindow
        ignoreUnknownSignals: true
        function onFrameSwapped() { test.frame() }
    }

    function frame() {
        ++frames
        const now = Date.now()
        for (const name of Object.keys(watched)) {
            if (!(name in reached) && watched[name]())
                reached = Object.assign({}, reached, {[name]: now})
        }
    }

    function watch(name, condition) {
        watched = Object.assign({}, watched, {[name]: condition})
    }

    // The time of the first frame with the milestone reached, or null after `limit` ms.
    function waitFor(name, limit = stepLimit) {
        const deadline = Date.now() + limit
        let nudged = false
        while (!(name in reached) && Date.now() < deadline) {
            // A state change that draws nothing new still gets one frame.
            if (!nudged && watched[name]()) {
                (win ?? startup.progressWindow)?.requestUpdate()
                nudged = true
            }
            wait(1)
        }
        return reached[name] ?? null
    }

    function since(start, time) {
        return time === null ? null : time - start
    }

    // Scrolls a Flickable down in steps of one frame and returns the longest GUI stall.
    function scroll(flickable, metric) {
        const range = Math.max(0, flickable.contentHeight - flickable.height)
        const firstFrame = frames
        beginStalls()
        for (let step = 0; step < 300 && flickable.contentY < range; ++step) {
            flickable.contentY = Math.min(range, flickable.contentY + 120)
            wait(16)
        }
        const stall = endStalls()
        record(metric + " (" + Math.round(flickable.contentY) + " px, " + (frames - firstFrame) + " frames)",
               stall, "ms", stallBudget)
    }

    // The number of items under `root` that `predicate` accepts, shown or not: a list creates a
    // delegate for each of them, so this counts the delegates it holds (JOPL-0210).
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

    property real readyAt: 0
    Connections {
        target: test.lib
        // Every row has arrived; a sync folder sends its rows in parts (JOPL-0211).
        function onLibraryListed() { test.readyAt = Date.now() }
    }

    property int bodyEdits: 0
    Connections {
        id: bodyWatch
        target: null
        ignoreUnknownSignals: true
        function onTextChanged() { ++test.bodyEdits }
    }

    function cleanup() {
        if (win)
            win.destroy()
        win = null
    }

    function test_largeLibrary() {
        const manifest = bench.manifest
        verify(manifest.syncFolder, "Set FARISTOL_BENCH_LIBRARY to the directory that generate_library.py wrote")
        bench.print("Library: " + manifest.notes + " notes, " + manifest.notebooks + " notebooks, "
                    + Math.round(manifest.markdownBytes / 1e6) + " MB of Markdown, " + manifest.resources
                    + " resources (scale " + manifest.scale + ", seed " + manifest.seed + ")")
        try {
            measure(manifest)
        } finally {
            printReport()
        }
        const failed = results.filter(result => !result.pass)
        verify(failed.length === 0, failed.length + " of " + results.length + " results failed: "
               + failed.map(result => result.metric).join("; "))
    }

    function measure(manifest) {
        // The app starts with its QML compiled ahead of time. This harness compiles Main.qml
        // from src, so one window opens and closes first and the measured start is warm.
        bench.clearSettings()
        const warmUp = faristol.createObject(test)
        verify(warmUp)
        const warmProgress = progressWindow.createObject(test)
        verify(warmProgress)
        wait(100)
        warmUp.destroy()
        warmProgress.destroy()
        wait(100)
        bench.setSetting("Connection/syncFolder", manifest.syncFolder)
        // The first start reads every file (a cold start); the metadata cache does not exist yet.
        if (!measureLoad(""))
            return
        // A second start opens from the metadata cache that the first one wrote (JOPL-0211).
        win.destroy()
        wait(100)
        if (!measureLoad(" (warm start)"))
            return
        measureSearch(manifest.queries)
        measureResourceDelete(manifest.unlinkedResource)
        if (!measureNotebook(manifest.largestNotebook.id))
            return
        measureLargeNote(manifest.largestNote.id)
    }

    function measureLoad(phase) {
        const resident = bench.resetPeakMemory()
        readyAt = 0
        // Each start reaches its own milestones.
        watched = {}
        reached = {}
        win = null
        startupError = ""
        beginStalls()
        const started = Date.now()
        verify(startup.start(progressWindow, faristol, test), "The startup begins")
        let status = null
        const loading = () => {
            status = status ?? findChild(win.contentItem, "libraryLoading")
            return !!status?.visible
        }
        watch("progress", () => !!startup.progressWindow?.visible || (!!win && (win.books.count > 0 || loading())))
        watch("shelf", () => !!win && win.books.count > 0 && win.onShelf)
        record("Progress or shelf shown after start" + phase, since(started, waitFor("progress")), "ms", progressBudget)
        const shelf = waitFor("shelf")
        verify(!startupError, startupError)
        verify(win, "Main is built")
        bench.print("Window: " + win.width + " x " + win.height + (win.narrow ? " (narrow)" : ""))
        record("First shelf paint after start" + phase, since(started, shelf), "ms", shelfBudget)
        if (shelf === null) {
            record("Every row listed after start" + phase, readyAt ? readyAt - started : null, "ms", null)
            record("Longest GUI stall during load" + phase, endStalls(), "ms", loadStallBudget)
            return false
        }
        const deadline = Date.now() + stepLimit
        // The shelf shows the first rows while the rest still arrive (JOPL-0211).
        while (!readyAt && Date.now() < deadline)
            wait(5)
        record("Every row listed after start" + phase, readyAt ? readyAt - started : null, "ms", null)
        // The index is warm when the source has sent every body and the search index holds them
        // (JOPL-0209).
        const indexed = () => win.searchState === "complete"
        while (!indexed() && Date.now() < deadline)
            wait(5)
        record("Search index ready after start" + phase, indexed() ? Date.now() - started : null, "ms", null)
        record("Longest GUI stall during load" + phase, endStalls(), "ms", loadStallBudget)
        // The shelf makes covers near its view only (JOPL-0214).
        record("Shelf cover delegates for " + win.shelfRows.count + " notebooks",
               countItems(findChild(win.contentItem, "shelf"), item => !!item.artwork && item.modelData !== undefined),
               "items", null)
        record("Peak resident memory growth during load" + phase, (bench.peakMemory() - resident) / 1024, "MB", null)
        // Steady memory: the library open and idle.
        wait(2000)
        gc()
        wait(1000)
        record("Steady resident memory" + phase, bench.residentMemory() / 1024, "MB", memoryBudget / 1024)
        return true
    }

    function measureSearch(queries) {
        win.requestActivate()
        tryCompare(win, "active", true)
        const field = findChild(win.contentItem, "searchField")
        verify(field)
        const list = findChild(win.contentItem, "searchResultsList")
        verify(list)
        let longest = 0
        for (const query of queries) {
            field.text = ""
            wait(100)
            const name = "search " + query
            const settled = name + " settled"
            const firstRow = () => win.query === query && win.searchActive && win.searchResults.notes.length > 0
                && list.itemAtIndex(0)?.status === Loader.Ready
            watch(name, firstRow)
            watch(settled, () => firstRow() && !win.searchPreviewLoading && list.contentItem.children.every(row =>
                row.objectName !== "searchResultDelegate" || row.y >= list.contentY + list.height
                || row.y + row.height <= list.contentY || row.status === Loader.Ready))
            beginStalls()
            const started = Date.now()
            field.text = query
            const shown = waitFor(name)
            verify(waitFor(settled) !== null, "The visible results and preview settled for " + query)
            longest = Math.max(longest, endStalls())
            record("First search page for \"" + query + "\" (" + win.searchResults.notes.length + " notes)",
                   since(started, shown), "ms", searchBudget)
        }
        record("Longest GUI stall during search", longest, "ms", searchStallBudget)
        const results = findChild(win.contentItem, "searchResultsScroll")
        scroll(results.contentItem, "Longest GUI stall scrolling search results")
        record("Search result delegates after scrolling", countItems(results, item => item.objectName === "searchResultRow"),
               "items", null)
        win.closeSearch()
        wait(100)
    }

    // A delete of a resource that no note links, as after a cancelled import: the sync folder
    // checks every note file for a link before it deletes (JOPL-0218).
    function measureResourceDelete(id) {
        verify(id, "The manifest names a resource that no note links")
        let answer = null
        const settle = (resource, deleted) => {
            if (resource === id)
                answer = deleted
        }
        lib.resourceDeleted.connect(settle)
        beginStalls()
        const started = Date.now()
        lib.deletePendingResource(id, "")
        const deadline = started + stepLimit
        while (answer === null && Date.now() < deadline)
            wait(5)
        const stall = endStalls()
        lib.resourceDeleted.disconnect(settle)
        record("Delete an unlinked resource", answer === true ? Date.now() - started : null, "ms", null)
        record("Longest GUI stall deleting an unlinked resource", stall, "ms", stallBudget)
    }

    function measureNotebook(id) {
        const book = win.books.get(id)
        verify(book, "The largest notebook is on the shelf")
        watch("notebook", () => win.book?.id === id && !win.pending && !!win.current)
        beginStalls()
        const started = Date.now()
        win.openBook(book)
        const shown = waitFor("notebook")
        const stall = endStalls()
        record("Open the largest notebook (" + win.contents.count + " notes)", since(started, shown), "ms", null)
        record("Longest GUI stall switching notebooks", stall, "ms", stallBudget)
        if (shown === null)
            return false
        const sidebar = findChild(win.contentItem, "sidebarList")
        scroll(sidebar, "Longest GUI stall scrolling the largest notebook")
        record("Sidebar row delegates after scrolling", countItems(sidebar, item => !!item?.row), "items", null)
        return true
    }

    function measureLargeNote(id) {
        const note = win.notes.get(id)
        verify(note, "The 5 MB note is in the library")
        // The reader lays out a long note in parts (JOPL-0212): open counts until it shows some.
        const part = () => findChild(win.contentItem, "noteSectionPart")
        watch("open", () => win.current?.id === id && !win.pending && !!part())
        beginStalls()
        let started = Date.now()
        win.openNote(note)
        const opened = waitFor("open")
        record("Open the 5 MB note", since(started, opened), "ms", null)
        record("Longest GUI stall opening the 5 MB note", endStalls(), "ms", stallBudget)
        if (opened === null)
            return
        const reader = findChild(win.contentItem, "readerScroll").contentItem
        scroll(reader, "Longest GUI stall scrolling the 5 MB note in the reader")

        const body = findChild(win.contentItem, "draftBody")
        // The editor loads a long note in runs between frames (JOPL-0212); editing starts when it ends.
        watch("edit", () => win.editing && !!body?.visible && body.activeFocus && !body.loading)
        beginStalls()
        started = Date.now()
        win.edit(false)
        const editing = waitFor("edit")
        record("Edit the 5 MB note", since(started, editing), "ms", null)
        record("Longest GUI stall starting to edit the 5 MB note", endStalls(), "ms", stallBudget)
        if (editing === null)
            return
        scroll(win.flickableOf(body.textArea), "Longest GUI stall scrolling the 5 MB note in the editor")

        bodyWatch.target = body
        bodyEdits = 0
        watch("typed", () => bodyEdits > 0)
        beginStalls()
        started = Date.now()
        keyClick(Qt.Key_A)
        record("Type one character in the 5 MB note", since(started, waitFor("typed", 60000)), "ms", null)
        record("Longest GUI stall typing in the 5 MB note", endStalls(), "ms", stallBudget)
        bodyWatch.target = null
        win.discardDraft()
    }
}
