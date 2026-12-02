import QtQuick
import QtTest
import "../src" as Folio
import "../src/Sample.js" as Sample

// Importing a Markdown file (JOPL-0138) or a Word document (JOPL-0139) through the wizard. The files
// to import are written in a disposable folder that the harness creates in a temporary directory.
// Word tests run a stub pandoc from tests/data/word/bin, or an empty search path without pandoc.
TestCase {
    id: test
    name: "Import"
    when: windowShown

    // connectedtest.cpp exposes the harness objects as context properties.
    // qmllint disable unqualified
    readonly property var service: harnessService
    readonly property var fixture: harnessFixture
    // qmllint enable unqualified

    property var win
    Component { id: folio; Folio.Main {} }

    readonly property string serviceNote: "11111111111111111111111111111111"
    readonly property string serviceFolder: "22222222222222222222222222222222"
    readonly property string travel: "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
    readonly property string archive: "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
    readonly property string missingResource: "6123456789abcdef0123456789abcdef"
    readonly property string body: "Intro line\n\n# Trip *plan*\n\nPack the **charger**.\n\n- one\n- two\n"

    function init() {
        fixture.clearSettings()
    }

    function cleanup() {
        if (win)
            win.destroy()
        win = null
        fixture.clearSettings()
        fixture.restorePath()
    }

    function control(name) {
        const item = findChild(win.contentItem, name)
        verify(item, name)
        return item
    }

    function windowObject(name) {
        for (let i = 0; i < win.contentData.length; ++i) {
            if (win.contentData[i].objectName === name)
                return win.contentData[i]
        }
        return null
    }

    function wizardControl(name) {
        const item = findChild(win.importWizard.contentItem, name)
        verify(item, name)
        return item
    }

    function clickWizard(name) {
        const button = wizardControl(name)
        verify(waitForPolish(win))
        mouseClick(button)
    }

    function fileUrl(path) {
        return "file://" + path.split("/").map(encodeURIComponent).join("/")
    }

    // Writes a file to import and returns its file URL.
    function importFile(name, text) {
        const folder = fixture.makeSyncFolder("")
        fixture.writeSyncFile(folder, name, text)
        return fileUrl(folder + "/" + name)
    }

    function openSample() {
        win = folio.createObject(test, {fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        verify(win)
        tryVerify(() => win.books.length > 0)
        compare(win.librarySource, "fixture")
    }

    function openWizardWithKeyboard() {
        verify(waitForPolish(win))
        verify(win.canImport)
        keyClick(Qt.Key_I, Qt.ControlModifier)
        tryCompare(win.importWizard, "opened", true)
        compare(win.importWizard.step, 0)
    }

    function chooseNotebook(id) {
        const list = wizardControl("importNotebookList")
        const index = win.importWizard.notebooks.findIndex(notebook => notebook.id === id)
        verify(index >= 0, id)
        list.currentIndex = index
        compare(win.importWizard.notebookId, id)
    }

    // Runs the wizard to the review step with `url` and the notebook `notebookId`.
    function reviewImport(url, notebookId) {
        win.importWizard.chooseFile(url)
        verify(win.importWizard.fileReady, win.importWizard.file?.reason ?? "")
        verify(wizardControl("importDetectedType").visible)
        win.importWizard.next()
        compare(win.importWizard.step, 1)
        chooseNotebook(notebookId)
        win.importWizard.next()
        compare(win.importWizard.step, 2)
    }

    // The close (X) button that the KDE desktop style adds to the wizard's title bar.
    function headerCloseButton() {
        const find = item => {
            if (!item)
                return null
            if (item.icon && String(item.icon.name).startsWith("window-close"))
                return item
            for (let i = 0; i < item.children.length; ++i) {
                const found = find(item.children[i])
                if (found)
                    return found
            }
            return null
        }
        const button = find(win.importWizard.header)
        verify(button, "The wizard's title bar has a close button")
        return button
    }

    // Chooses a Word document and waits until the conversion ends.
    function convertWord(url) {
        win.importWizard.chooseFile(url)
        verify(win.importWizard.wordFile.converting)
        verify(wizardControl("importConverting").visible)
        verify(!wizardControl("importNext").enabled)
        tryCompare(win.importWizard.wordFile, "converting", false)
    }

    function test_importsAWordDocument() {
        fixture.usePandoc(true)
        openSample()
        const before = win.notes.length
        openWizardWithKeyboard()
        verify(win.importWizard.wordFile.available)
        verify(!wizardControl("importPandocHint").visible)
        convertWord(fileUrl(fixture.wordFolder + "/report.docx"))
        verify(win.importWizard.fileReady, win.importWizard.file?.reason ?? "")
        compare(win.importWizard.file.type, "word")
        compare(wizardControl("importDetectedType").text, "Folio converted the Word document to Markdown. Choose Next to import it.")
        win.importWizard.next()
        chooseNotebook(win.importWizard.notebookId)
        win.importWizard.next()
        compare(win.importWizard.step, 2)
        compare(wizardControl("importTitle").text, "Quarterly report")
        const warning = wizardControl("importImageWarning")
        verify(warning.visible)
        compare(warning.text, "Folio skipped 1 image(s) in this Word document. The note gets the text only.")
        win.importWizard.next()

        tryCompare(win.importWizard, "visible", false)
        tryCompare(win, "pending", false)
        compare(win.notes.length, before + 1)
        // pandoc's headings, lists, table and link stay; the link to the image it did not extract goes.
        compare(win.current.body, "# Quarterly report\n\nRead the [full plan](https://example.com/plan) before the meeting.\n\n"
            + "## Goals\n\n- Ship the importer\n- Fix the sync\n\n1.  Draft\n2.  Review\n\n"
            + "| Team  | Score |\n|-------|-------|\n| North | 12    |\n| South | 9     |\n\n")
        compare(win.current.title, "Quarterly report")
    }

    function test_withoutPandocExplainsHowToInstallIt() {
        fixture.usePandoc(false)
        openSample()
        const before = JSON.stringify(win.notes)
        openWizardWithKeyboard()
        verify(!win.importWizard.wordFile.available)
        const hint = wizardControl("importPandocHint")
        verify(hint.visible)
        verify(hint.text.includes("install pandoc"), hint.text)
        win.importWizard.chooseFile(fileUrl(fixture.wordFolder + "/report.docx"))
        verify(!win.importWizard.wordFile.converting)
        verify(!win.importWizard.fileReady)
        compare(wizardControl("importFileProblem").text, "Folio needs pandoc to import Word documents. Install pandoc, then choose the file again.")
        verify(!wizardControl("importNext").enabled)
        win.importWizard.next()
        compare(win.importWizard.step, 0)
        clickWizard("importCancel")
        tryCompare(win.importWizard, "visible", false)
        compare(JSON.stringify(win.notes), before)
        compare(win.current, null)
    }

    function test_reportsConversionErrorsAndTimeouts() {
        fixture.usePandoc(true)
        openSample()
        const before = JSON.stringify(win.notes)
        openWizardWithKeyboard()
        convertWord(importFile("broken.docx", "not a zip file"))
        verify(!win.importWizard.fileReady)
        compare(wizardControl("importFileProblem").text, "pandoc could not convert this file: Couldn't parse docx file: Did not find end of central directory signature")

        win.importWizard.wordFile.timeout = 300
        convertWord(importFile("slow.docx", "never ends"))
        verify(!win.importWizard.fileReady)
        compare(wizardControl("importFileProblem").text, "pandoc did not finish converting this file in 1 second(s), so Folio stopped it.")
        verify(!wizardControl("importNext").enabled)
        clickWizard("importCancel")
        tryCompare(win.importWizard, "visible", false)
        compare(JSON.stringify(win.notes), before)
    }

    function test_closingTheWizardStopsTheConversion() {
        fixture.usePandoc(true)
        openSample()
        const before = JSON.stringify(win.notes)
        openWizardWithKeyboard()
        win.importWizard.chooseFile(importFile("slow.docx", "never ends"))
        verify(win.importWizard.wordFile.converting)
        keyClick(Qt.Key_Escape)
        tryCompare(win.importWizard, "visible", false)
        verify(!win.importWizard.wordFile.converting)
        compare(win.importWizard.file, null)
        compare(JSON.stringify(win.notes), before)
    }

    function test_toolbarActionAndShortcut() {
        openSample()
        const action = control("importAction")
        verify(action.visible)
        verify(action.enabled)
        const shortcut = windowObject("importShortcut")
        compare(shortcut.sequence, "Ctrl+I")
        compare(action.shortcut, shortcut)
        verify(waitForPolish(win))
        mouseClick(action)
        tryCompare(win.importWizard, "opened", true)
        win.importWizard.close()
        tryCompare(win.importWizard, "visible", false)
        openWizardWithKeyboard()
    }

    function test_importsIntoAnyNotebookOfTheSampleLibrary() {
        openSample()
        // The open notebook is not the target: the wizard may choose any notebook in the tree.
        const nested = Sample.books.find(book => book.parent_id && Sample.books.some(parent => parent.id === book.parent_id))
        verify(nested, "The sample library has a nested notebook")
        const other = Sample.books.find(book => book.id !== nested.id)
        win.openBook(win.byId.get(other.id))
        tryCompare(win, "pending", false)
        const before = win.notes.length

        openWizardWithKeyboard()
        compare(win.importWizard.notebookId, other.id, "The open notebook is chosen first")
        compare(win.importWizard.notebooks.length, Sample.books.length)
        const row = win.importWizard.notebooks.find(notebook => notebook.id === nested.id)
        verify(row.depth > 0, "Nested notebooks are indented under their parent")

        reviewImport(importFile("Trip notes.md", body), nested.id)
        const title = wizardControl("importTitle")
        compare(title.text, "Trip plan", "The title comes from the first heading")
        verify(!wizardControl("importResourceWarning").visible)
        tryVerify(() => !!findChild(win.importWizard.contentItem, "importPreviewBody"))
        const preview = findChild(win.importWizard.contentItem, "importPreviewBody")
        verify(preview.getText(0, preview.length).includes("Pack the charger."))
        title.text = "Edited trip plan"
        win.importWizard.next()

        tryCompare(win.importWizard, "visible", false)
        tryCompare(win, "pending", false)
        compare(win.notes.length, before + 1)
        const created = win.notes.find(note => note.title === "Edited trip plan")
        verify(created)
        compare(created.parent_id, nested.id)
        compare(win.current.id, created.id)
        compare(win.current.body, body, "The note keeps the file's Markdown")
        compare(win.book.id, nested.id)
        compare(win.confirmation, "Imported “Edited trip plan”")
    }

    function test_titleFallsBackToTheFileName() {
        openSample()
        openWizardWithKeyboard()
        win.importWizard.chooseFile(importFile("Packing list.markdown", "No heading here.\n\n```\n# not a heading\n```\n"))
        verify(win.importWizard.fileReady)
        compare(wizardControl("importTitle").text, "Packing list")
    }

    function test_cancelAtEveryStepCreatesNothing_data() {
        return [{tag: "file", step: 0}, {tag: "notebook", step: 1}, {tag: "review", step: 2}]
    }

    function test_cancelAtEveryStepCreatesNothing(data) {
        openSample()
        const before = JSON.stringify(win.notes)
        openWizardWithKeyboard()
        const url = importFile("Cancelled.md", body)
        win.importWizard.chooseFile(url)
        while (win.importWizard.step < data.step)
            win.importWizard.next()
        compare(win.importWizard.step, data.step)
        if (data.step % 2)
            keyClick(Qt.Key_Escape)
        else
            clickWizard("importCancel")
        tryCompare(win.importWizard, "visible", false)
        verify(!win.importing)
        compare(JSON.stringify(win.notes), before)
        compare(win.current, null, "No note opened")
    }

    function test_refusesFilesThatAreNotMarkdown() {
        openSample()
        openWizardWithKeyboard()
        win.importWizard.chooseFile(importFile("report.html", "<p>Hello</p>"))
        verify(!win.importWizard.fileReady)
        verify(!wizardControl("importNext").enabled)
        const problem = wizardControl("importFileProblem")
        verify(problem.visible)
        verify(problem.text.startsWith("Folio imports Markdown files only."), problem.text)

        win.importWizard.chooseFile(importFile("binary.md", "text\u0000more"))
        verify(!win.importWizard.fileReady)
        compare(wizardControl("importFileProblem").text, "This file is not UTF-8 text, so Folio cannot import it as Markdown.")
        win.importWizard.next()
        compare(win.importWizard.step, 0)

        win.importWizard.chooseFile("https://example.test/remote.md")
        compare(wizardControl("importFileProblem").text, "Choose a file on this computer.")
    }

    function test_warnsAboutResourceLinksItDoesNotImport() {
        openSample()
        openWizardWithKeyboard()
        const text = "# Photo\n\n![view](:/" + missingResource + ")\n\n[again](:/" + missingResource + ")\n"
        reviewImport(importFile("Photo.md", text), win.importWizard.notebookId)
        compare(win.importWizard.resourceLinks, [missingResource])
        const warning = wizardControl("importResourceWarning")
        verify(warning.visible)
        verify(warning.text.includes("1 Joplin attachment"), warning.text)
    }

    function test_importsThroughTheService() {
        fixture.reset({
            id: serviceNote, parent_id: serviceFolder, title: "Known title", body: "Existing",
            updated_time: 1711972800000, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        }, {}, [], false)
        win = folio.createObject(test)
        verify(win)
        service.connectLibrary("fixture", fixture.port)
        tryCompare(win, "serviceLibrary", true)
        openWizardWithKeyboard()
        reviewImport(importFile("Service.md", body), serviceFolder)
        win.importWizard.next()
        tryCompare(win.importWizard, "visible", false)
        tryCompare(win, "pending", false)
        compare(fixture.createdNoteCount, 1)
        compare(win.current.title, "Trip plan")
        compare(win.current.body, body)
        compare(win.current.parent_id, serviceFolder)
    }

    // JOPL-0167: the title bar's close button calls reject(), which ignores closePolicy. While the
    // save is pending it must not close the wizard; after the save it closes the wizard again.
    function test_titleBarCloseWaitsForTheSave() {
        fixture.reset({
            id: serviceNote, parent_id: serviceFolder, title: "Known title", body: "Existing",
            updated_time: 1711972800000, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        }, {}, [], false)
        win = folio.createObject(test)
        verify(win)
        service.connectLibrary("fixture", fixture.port)
        tryCompare(win, "serviceLibrary", true)
        openWizardWithKeyboard()
        reviewImport(importFile("Pending.md", body), serviceFolder)
        const close = headerCloseButton()
        win.importWizard.next()
        // The service answers through the event loop, so the save is still pending here.
        verify(win.importing, "The save is pending")
        verify(win.importWizard.busy)
        close.clicked()
        verify(win.importWizard.visible, "The close button does not close the wizard during the save")
        verify(win.importWizard.opened)

        tryCompare(win.importWizard, "visible", false)
        tryCompare(win, "pending", false)
        compare(fixture.createdNoteCount, 1)
        compare(win.current.title, "Trip plan", "The import completes normally")
        compare(win.confirmation, "Imported “Trip plan”")

        openWizardWithKeyboard()
        verify(!win.importWizard.busy)
        const again = headerCloseButton()
        verify(waitForPolish(win))
        mouseClick(again)
        tryCompare(win.importWizard, "visible", false)
        compare(fixture.createdNoteCount, 1, "Closing the wizard creates nothing")
    }

    function itemFile(title, props) {
        return [title, ""].concat(Object.keys(props).map(key => key + ": " + props[key])).join("\n")
    }

    function test_importsIntoAWritableSyncFolder() {
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"}))
        const notebook = (id, title, parent) => itemFile(title, {
            id: id, created_time: "2026-11-01T09:00:00.000Z", updated_time: "2026-11-01T09:00:00.000Z",
            user_created_time: "", user_updated_time: "", encryption_cipher_text: "", encryption_applied: 0,
            parent_id: parent, is_shared: 0, share_id: "", master_key_id: "", icon: "", deleted_time: 0, type_: 2
        })
        fixture.writeSyncFile(path, travel + ".md", notebook(travel, "Travel", ""))
        fixture.writeSyncFile(path, archive + ".md", notebook(archive, "Archive", travel))
        fixture.setSetting("Connection/syncFolder", path)
        win = folio.createObject(test)
        verify(win)
        tryVerify(() => win.books.length === 2)
        compare(win.librarySource, "folder")
        openWizardWithKeyboard()
        reviewImport(importFile("Folder.md", body), archive)
        win.importWizard.next()
        tryCompare(win.importWizard, "visible", false)
        tryCompare(win, "pending", false)
        compare(win.current.parent_id, archive)
        const text = fixture.readSyncFile(path, win.current.id + ".md")
        verify(text.startsWith("Trip plan\n\n" + body), text)
    }

    function test_failedImportKeepsTheWizardOpen() {
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"}))
        fixture.writeSyncFile(path, travel + ".md", itemFile("Travel", {
            id: travel, created_time: "2026-11-01T09:00:00.000Z", updated_time: "2026-11-01T09:00:00.000Z",
            encryption_applied: 0, parent_id: "", deleted_time: 0, type_: 2
        }))
        fixture.setSetting("Connection/syncFolder", path)
        win = folio.createObject(test)
        tryVerify(() => win.books.length === 1)
        openWizardWithKeyboard()
        reviewImport(importFile("Fails.md", body), travel)
        const before = fixture.syncFolderSnapshot(path)
        fixture.setSyncFolderWritable(path, false)
        win.importWizard.next()
        tryCompare(win, "pending", false)
        fixture.setSyncFolderWritable(path, true)
        verify(win.importWizard.visible, "The wizard stays open with the reason")
        verify(wizardControl("importProblem").visible)
        verify(!!win.importWizard.problem)
        compare(fixture.syncFolderSnapshot(path), before)
        clickWizard("importCancel")
        tryCompare(win.importWizard, "visible", false)
        compare(win.notes.length, 0)
    }
}
