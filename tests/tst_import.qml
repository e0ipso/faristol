import QtQuick
import QtTest
import com.canpicasoft.faristol.library
import org.kde.kirigami as K
import "../src" as Faristol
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
    readonly property var faristolLibrary: library
    // qmllint enable unqualified

    property var win
    Component { id: faristol; Faristol.Main {} }
    SignalSpy { id: deletions; target: test.faristolLibrary; signalName: "resourceDeleted" }
    SignalSpy { id: created; target: test.faristolLibrary; signalName: "resourceCreated" }
    SignalSpy { id: saves; target: test.faristolLibrary; signalName: "saved" }
    // A sync folder that becomes read-only as soon as the import's image is stored, so the note
    // save fails at its rename after Faristol chose the note's ID.
    property string lockAfterImage: ""
    Connections {
        target: test.faristolLibrary
        function onResourceCreated() {
            if (test.lockAfterImage)
                test.fixture.setSyncFolderWritable(test.lockAfterImage, false)
        }
    }

    readonly property string serviceNote: "11111111111111111111111111111111"
    readonly property string serviceFolder: "22222222222222222222222222222222"
    readonly property string travel: "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
    readonly property string archive: "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
    readonly property string missingResource: "6123456789abcdef0123456789abcdef"
    readonly property string body: "Intro line\n\n# Trip *plan*\n\nPack the **charger**.\n\n- one\n- two\n"

    function init() {
        fixture.clearSettings()
        deletions.clear()
        created.clear()
        saves.clear()
    }

    function cleanup() {
        if (lockAfterImage)
            fixture.setSyncFolderWritable(lockAfterImage, true)
        lockAfterImage = ""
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

    // The wizard's controls: the step in contentItem, or the buttons in the footer (JOPL-0169).
    function wizardControl(name) {
        const item = findChild(win.importWizard.contentItem, name) ?? findChild(win.importWizard.footer, name)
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
        win = faristol.createObject(test, {fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        verify(win)
        tryVerify(() => win.books.count > 0)
        compare(win.librarySource, LibrarySource.Fixture)
    }

    function openServiceLibrary() {
        fixture.reset({
            id: serviceNote, parent_id: serviceFolder, title: "Known title", body: "Existing",
            updated_time: 1711972800000, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        }, {}, [], false)
        win = faristol.createObject(test)
        verify(win)
        service.connectLibrary("fixture", fixture.port)
        tryCompare(win, "serviceLibrary", true)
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
        const index = win.importWizard.notebookRows.findIndex(notebook => notebook.id === id)
        verify(index >= 0, id)
        win.importWizard.notebookId = id
        compare(list.currentIndex, index)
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

    // The text that report.md gives, with its image linked as `target`.
    function reportBody(target) {
        return "# Quarterly report\n\nRead the [full plan](https://example.com/plan) before the meeting.\n\n"
            + "## Goals\n\n- Ship the importer\n- Fix the sync\n\n1.  Draft\n2.  Review\n\n"
            + "| Team  | Score |\n|-------|-------|\n| North | 12    |\n| South | 9     |\n\n"
            + "<img src=\"" + target + "\" style=\"width:0.0209in;height:0.0209in\" alt=\"Red dot\" />\n"
    }

    // The arguments of the resourceDeleted signal number `index`: [id, deleted].
    function deletion(index) {
        const args = deletions.signalArguments[index]
        return [args[0], args[1]]
    }

    // The resource ID that `body` links as the image source, or "".
    function linkedImage(body) {
        return (/<img src=":\/([0-9a-f]{32})"/.exec(body) ?? ["", ""])[1]
    }

    // JOPL-0139, JOPL-0179: the document's image becomes a resource that the new note links.
    function test_importsAWordDocument() {
        fixture.usePandoc(true)
        openSample()
        const before = win.notes.count
        openWizardWithKeyboard()
        verify(win.importWizard.wordFile.available)
        verify(!wizardControl("importPandocHint").visible)
        convertWord(fileUrl(fixture.wordFolder + "/report.docx"))
        verify(win.importWizard.fileReady, win.importWizard.file?.reason ?? "")
        compare(win.importWizard.file.type, "word")
        compare(wizardControl("importDetectedType").text, "Faristol converted the Word document to Markdown. Choose Next to import it.")
        const media = win.importWizard.wordFile.mediaFolder
        verify(fixture.pathExists(media + "/media/image1.png"), "pandoc extracted the image into the temporary folder")
        compare(win.importWizard.images.length, 1)
        compare(win.importWizard.images[0].link, "media/image1.png")
        compare(win.importWizard.file.text, reportBody("media/image1.png"))
        win.importWizard.next()
        chooseNotebook(win.importWizard.notebookId)
        win.importWizard.next()
        compare(win.importWizard.step, 2)
        compare(wizardControl("importTitle").text, "Quarterly report")
        verify(!wizardControl("importImageWarning").visible)
        verify(win.importWizard.previewNote.body.includes("src=\"file://" + media + "/media/image1.png\""), "The preview shows the extracted image")
        win.importWizard.next()

        tryCompare(win.importWizard, "visible", false)
        tryCompare(win, "pending", false)
        compare(win.notes.count, before + 1)
        // pandoc's headings, lists, table and link stay, and the image links the new resource.
        const id = linkedImage(win.current.body)
        verify(id, win.current.body)
        compare(win.current.body, reportBody(":/" + id))
        compare(win.current.title, "Quarterly report")
        compare(win.confirmation, "Imported “Quarterly report”")
        tryVerify(() => faristolLibrary.resource(id).state === "ready")
        compare(faristolLibrary.resource(id).kind, "image")
        compare(faristolLibrary.resource(id).mime, "image/png")
        compare(win.importWizard.wordFile.mediaFolder, "")
        verify(!fixture.pathExists(media), "The temporary folder is gone after the import")
    }

    // JOPL-0179: through the Joplin service, the image is stored with POST /resources.
    function test_importsWordImagesThroughTheService() {
        fixture.usePandoc(true)
        openServiceLibrary()
        openWizardWithKeyboard()
        convertWord(fileUrl(fixture.wordFolder + "/report.docx"))
        const media = win.importWizard.wordFile.mediaFolder
        win.importWizard.next()
        chooseNotebook(serviceFolder)
        win.importWizard.next()
        win.importWizard.next()
        tryCompare(win.importWizard, "visible", false)
        tryCompare(win, "pending", false)
        compare(fixture.createdNoteCount, 1)
        const id = linkedImage(win.current.body)
        compare(fixture.createdResourceIds(), [id])
        const stored = fixture.createdResource(id)
        compare(stored.sha256, fixture.wordImageHash())
        compare(stored.mime, "image/png")
        compare(stored.title, "image1.png")
        compare(win.current.body, reportBody(":/" + id))
        verify(!fixture.pathExists(media))
    }

    // JOPL-0179: an image the library cannot store loses its link, and the note still imports.
    function test_skipsImagesTheLibraryRefuses() {
        fixture.usePandoc(true)
        openServiceLibrary()
        fixture.setResourceReply(500)
        openWizardWithKeyboard()
        convertWord(fileUrl(fixture.wordFolder + "/report.docx"))
        const media = win.importWizard.wordFile.mediaFolder
        win.importWizard.next()
        chooseNotebook(serviceFolder)
        win.importWizard.next()
        win.importWizard.next()
        tryCompare(win.importWizard, "visible", false)
        tryCompare(win, "pending", false)
        compare(fixture.createdNoteCount, 1)
        compare(fixture.createdResourceIds(), [])
        verify(!win.current.body.includes("<img"), win.current.body)
        compare(win.current.body, reportBody("").replace(/<img[^\n]*\n$/, ""))
        compare(win.confirmation, "Imported “Quarterly report” without 1 image(s)")
        verify(!fixture.pathExists(media))
    }

    // JOPL-0179: links to files that are not images in the temporary folder are skipped with a
    // warning: a link out of the folder, a folder and a missing file.
    function test_warnsAboutImagesItCannotAttach() {
        fixture.usePandoc(true)
        openSample()
        openWizardWithKeyboard()
        convertWord(importFile("unusable.docx", "stub answers by name"))
        verify(win.importWizard.fileReady, win.importWizard.file?.reason ?? "")
        compare(win.importWizard.file.skippedImages, 3)
        compare(win.importWizard.file.text, "# Unusable images\n\n![kept](media/image1.png)\n\n![spaced](media/two%20words.png)\n\nThe end.\n")
        compare(win.importWizard.images.map(image => image.link), ["media/image1.png", "media/two%20words.png"])
        win.importWizard.next()
        win.importWizard.next()
        const warning = wizardControl("importImageWarning")
        verify(warning.visible)
        compare(warning.text, "Faristol skipped 3 image(s) in this Word document because they are not image files that it can attach.")
        win.importWizard.next()
        tryCompare(win.importWizard, "visible", false)
        tryCompare(win, "pending", false)
        verify(/^# Unusable images\n\n!\[kept\]\(:\/[0-9a-f]{32}\)\n\n!\[spaced\]\(:\/[0-9a-f]{32}\)\n\nThe end\.\n$/.test(win.current.body), win.current.body)
    }

    // JOPL-0179: cancelling the wizard after the conversion stores no image and removes the folder.
    function test_cancelledWordImportLeavesNothing_data() {
        return [{tag: "file", step: 0}, {tag: "notebook", step: 1}, {tag: "review", step: 2}]
    }

    function test_cancelledWordImportLeavesNothing(data) {
        fixture.usePandoc(true)
        openServiceLibrary()
        openWizardWithKeyboard()
        convertWord(fileUrl(fixture.wordFolder + "/report.docx"))
        const media = win.importWizard.wordFile.mediaFolder
        verify(fixture.pathExists(media))
        while (win.importWizard.step < data.step)
            win.importWizard.next()
        clickWizard("importCancel")
        tryCompare(win.importWizard, "visible", false)
        compare(fixture.createdNoteCount, 0)
        compare(fixture.createdResourceIds(), [])
        compare(win.importWizard.wordFile.mediaFolder, "")
        verify(!fixture.pathExists(media), "Cancel removes the temporary folder")
    }

    // JOPL-0179: a retry after a failed save links the image stored the first time, not a copy.
    function test_retryAfterAFailedSaveReusesTheImage() {
        fixture.usePandoc(true)
        openServiceLibrary()
        openWizardWithKeyboard()
        convertWord(fileUrl(fixture.wordFolder + "/report.docx"))
        const media = win.importWizard.wordFile.mediaFolder
        win.importWizard.next()
        chooseNotebook(serviceFolder)
        win.importWizard.next()
        fixture.setWriteReply("malformed", false)
        win.importWizard.next()
        tryCompare(win, "pending", false)
        verify(win.importWizard.visible)
        verify(!!win.importWizard.problem)
        compare(fixture.createdNoteCount, 0)
        compare(fixture.createdResourceIds().length, 1)
        verify(fixture.pathExists(media), "The images stay for a retry")

        fixture.setWriteReply("", true)
        win.importWizard.next()
        tryCompare(win.importWizard, "visible", false)
        tryCompare(win, "pending", false)
        compare(fixture.createdNoteCount, 1)
        compare(fixture.createdResourceIds(), [linkedImage(win.current.body)])
        verify(!fixture.pathExists(media))
        // JOPL-0194: the imported note links the image, so closing the wizard keeps it.
        wait(200)
        compare(deletions.count, 0)
        verify(!fixture.requests.some(request => request.method === "DELETE"))
    }

    // JOPL-0194: closing the wizard after a failed save deletes the image that the import stored.
    function test_closingAfterAFailedSaveDeletesTheImages() {
        fixture.usePandoc(true)
        openServiceLibrary()
        openWizardWithKeyboard()
        convertWord(fileUrl(fixture.wordFolder + "/report.docx"))
        win.importWizard.next()
        chooseNotebook(serviceFolder)
        win.importWizard.next()
        fixture.setWriteReply("malformed", false)
        win.importWizard.next()
        tryCompare(win, "pending", false)
        verify(!!win.importWizard.problem)
        compare(fixture.createdResourceIds().length, 1)

        const id = fixture.createdResourceIds()[0]

        clickWizard("importCancel")
        tryCompare(win.importWizard, "visible", false)
        tryCompare(deletions, "count", 1)
        compare(deletion(0), [id, true])
        compare(fixture.createdResourceIds(), [])
        compare(fixture.createdNoteCount, 0)
        // Faristol checked the unconfirmed note and the resource's notes before the delete.
        const paths = fixture.requests.map(request => request.method + " " + request.path)
        verify(paths.some(path => /^GET \/notes\/[0-9a-f]{32}$/.test(path)), paths.join(", "))
        compare(paths.slice(-2), ["GET /resources/" + id + "/notes", "DELETE /resources/" + id])
    }

    // JOPL-0194: a note that Joplin stored without confirming it may link the image, so it stays.
    function test_closingKeepsImagesAnUnconfirmedNoteMayLink() {
        fixture.usePandoc(true)
        openServiceLibrary()
        openWizardWithKeyboard()
        convertWord(fileUrl(fixture.wordFolder + "/report.docx"))
        win.importWizard.next()
        chooseNotebook(serviceFolder)
        win.importWizard.next()
        fixture.setWriteReply("malformed", false)
        win.importWizard.next()
        tryCompare(win, "pending", false)
        verify(!!win.importWizard.problem)
        const id = fixture.createdResourceIds()[0]
        const post = fixture.requests.find(request => request.method === "POST" && request.path === "/notes")
        verify(post)
        // Joplin now answers that the note exists, as when it stored the note after the failure.
        fixture.setDetailReply(post.body.id, 200, JSON.stringify({id: post.body.id}))

        clickWizard("importCancel")
        tryCompare(win.importWizard, "visible", false)
        tryCompare(deletions, "count", 1)
        compare(deletion(0), [id, false])
        compare(fixture.createdResourceIds(), [id])
        verify(!fixture.requests.some(request => request.method === "DELETE"))
    }

    // Imports report.docx into the service library, and the note save fails after the image is
    // stored. Returns the ID of the stored image.
    function failServiceImport() {
        fixture.usePandoc(true)
        openServiceLibrary()
        openWizardWithKeyboard()
        convertWord(fileUrl(fixture.wordFolder + "/report.docx"))
        win.importWizard.next()
        chooseNotebook(serviceFolder)
        win.importWizard.next()
        fixture.setWriteReply("malformed", false)
        win.importWizard.next()
        tryCompare(win, "pending", false)
        verify(!!win.importWizard.problem)
        compare(fixture.createdResourceIds().length, 1)
        return fixture.createdResourceIds()[0]
    }

    // The entries that Faristol must still delete from the library `key`: a resource ID, and after a
    // colon the unconfirmed note of its import, if any (JOPL-0196, JOPL-0201).
    function pendingEntries(key) {
        return String(fixture.settingsValues()["PendingDeletes/" + key] ?? "").split(" ").filter(entry => entry)
    }

    // The resource IDs that Faristol must still delete from the library `key` (JOPL-0196).
    function pendingDeletes(key) {
        return pendingEntries(key).map(entry => entry.split(":")[0])
    }

    // Starts Faristol again with the same settings, as after a quit.
    function restartFaristol() {
        win.destroy()
        win = null
        // destroy() deletes the window later; it must not answer the next load as well.
        wait(0)
        deletions.clear()
        win = faristol.createObject(test)
        verify(win)
    }

    // JOPL-0196: quitting Faristol with the wizard open after a failed save deletes the stored image
    // before the window closes.
    function test_quittingAfterAFailedSaveDeletesTheImages() {
        const id = failServiceImport()
        verify(win.importWizard.visible)

        win.close()
        tryCompare(deletions, "count", 1)
        compare(deletion(0), [id, true])
        compare(fixture.createdResourceIds(), [])
        tryCompare(win, "visible", false)
        compare(pendingDeletes("service-" + fixture.port), [])
    }

    // JOPL-0196: a delete that fails stays in Faristol's settings as a resource ID, and the next load
    // of the same library tries it again. A note that links the resource by then keeps it.
    function test_failedDeleteIsRetriedOnTheNextLoad_data() {
        return [{tag: "unlinked", linked: false}, {tag: "linked", linked: true}]
    }

    function test_failedDeleteIsRetriedOnTheNextLoad(data) {
        const id = failServiceImport()
        const key = "service-" + fixture.port
        fixture.setDeleteReply(500)
        clickWizard("importCancel")
        tryCompare(win.importWizard, "visible", false)
        tryCompare(deletions, "count", 1)
        compare(deletion(0), [id, false])
        compare(fixture.createdResourceIds(), [id])
        compare(pendingDeletes(key), [id])

        // Faristol starts again and loads the same library.
        win.destroy()
        win = null
        // destroy() deletes the window later; it must not answer the next load as well.
        wait(0)
        fixture.setDeleteReply(200)
        if (data.linked)
            fixture.editStoredNote({body: "![Red dot](:/" + id + ")"})
        deletions.clear()
        win = faristol.createObject(test)
        verify(win)
        service.connectLibrary("fixture", fixture.port)
        tryCompare(win, "serviceLibrary", true)
        tryCompare(deletions, "count", 1)
        compare(deletion(0), [id, !data.linked])
        compare(fixture.createdResourceIds(), data.linked ? [id] : [])
        // The first delete was refused; a linked resource gets no second one.
        compare(fixture.requests.filter(request => request.method === "DELETE").length, data.linked ? 1 : 2)
        // One retry ends the entry, so a linked resource is not tried again.
        tryVerify(() => pendingDeletes(key).length === 0)
    }

    // JOPL-0201: the retry of a pending delete checks the unconfirmed note of its import again,
    // because Joplin may not have indexed that note's links yet. While the note exists the image
    // stays; once Joplin answers 404 for it, the retry deletes the unlinked image.
    function test_retryChecksTheUnconfirmedNoteOfTheImport_data() {
        return [{tag: "note exists", exists: true}, {tag: "note missing", exists: false}]
    }

    function test_retryChecksTheUnconfirmedNoteOfTheImport(data) {
        const id = failServiceImport()
        const key = "service-" + fixture.port
        const post = fixture.requests.find(request => request.method === "POST" && request.path === "/notes")
        verify(post)
        const note = post.body.id
        // Joplin stored the note after the failure, but has not indexed its links.
        fixture.setDetailReply(note, 200, JSON.stringify({id: note}))
        clickWizard("importCancel")
        tryCompare(win.importWizard, "visible", false)
        tryCompare(deletions, "count", 1)
        compare(deletion(0), [id, false])
        compare(pendingEntries(key), [id + ":" + note])

        if (!data.exists)
            fixture.clearDetailReplies()
        const before = fixture.requests.length
        restartFaristol()
        service.connectLibrary("fixture", fixture.port)
        tryCompare(win, "serviceLibrary", true)
        tryCompare(deletions, "count", 1)
        compare(deletion(0), [id, !data.exists])
        compare(fixture.createdResourceIds(), data.exists ? [id] : [])
        const paths = fixture.requests.slice(before).map(request => request.method + " " + request.path)
        const checked = paths.indexOf("GET /notes/" + note)
        verify(checked >= 0, paths.join(", "))
        if (data.exists)
            verify(!paths.some(path => path.startsWith("DELETE ")), paths.join(", "))
        else
            compare(paths.slice(checked + 1).filter(path => path.includes(id)), ["GET /resources/" + id + "/notes", "DELETE /resources/" + id])
        tryVerify(() => pendingDeletes(key).length === 0)
    }

    // JOPL-0194: through a sync folder, closing after a failed save removes the resource item and
    // its file. A retry before closing links the same resource, and closing keeps it.
    function test_syncFolderImportImagesAfterAFailedSave_data() {
        return [{tag: "close", retry: false}, {tag: "retry", retry: true}]
    }

    function test_syncFolderImportImagesAfterAFailedSave(data) {
        fixture.usePandoc(true)
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"}))
        const notebook = itemFile("Travel", {
            id: travel, created_time: "2026-11-01T09:00:00.000Z", updated_time: "2026-11-01T09:00:00.000Z",
            encryption_applied: 0, parent_id: "", deleted_time: 0, type_: 2
        })
        fixture.writeSyncFile(path, travel + ".md", notebook)
        fixture.setSetting("Connection/syncFolder", path)
        win = faristol.createObject(test)
        tryVerify(() => win.books.count === 1)
        const before = fixture.syncFolderSnapshot(path)
        openWizardWithKeyboard()
        convertWord(fileUrl(fixture.wordFolder + "/report.docx"))
        win.importWizard.next()
        chooseNotebook(travel)
        win.importWizard.next()
        // The notebook file becomes unreadable, so the save preflight fails after the image is stored.
        fixture.writeSyncFile(path, travel + ".md", "Not a Joplin item")
        win.importWizard.next()
        tryCompare(win, "pending", false)
        verify(!!win.importWizard.problem)
        compare(created.count, 1)
        const id = created.signalArguments[0][1].id
        verify(fixture.pathExists(path + "/" + id + ".md"))
        verify(fixture.pathExists(path + "/.resource/" + id))

        fixture.writeSyncFile(path, travel + ".md", notebook)
        if (data.retry) {
            win.importWizard.next()
            tryCompare(win.importWizard, "visible", false)
            tryCompare(win, "pending", false)
            compare(created.count, 1)
            compare(linkedImage(win.current.body), id)
            wait(200)
            compare(deletions.count, 0)
            verify(fixture.pathExists(path + "/" + id + ".md"))
            verify(fixture.pathExists(path + "/.resource/" + id))
            // The saved note links the resource, so the library refuses to delete it.
            faristolLibrary.deleteUnlinkedResource(id)
            tryCompare(deletions, "count", 1)
            compare(deletion(0), [id, false])
            verify(fixture.pathExists(path + "/" + id + ".md"))
            verify(fixture.pathExists(path + "/.resource/" + id))
            return
        }
        clickWizard("importCancel")
        tryCompare(win.importWizard, "visible", false)
        tryCompare(deletions, "count", 1)
        compare(deletion(0), [id, true])
        verify(!fixture.pathExists(path + "/" + id + ".md"))
        verify(!fixture.pathExists(path + "/.resource/" + id))
        // No other file is left: only the folders that Faristol writes through.
        const added = Object.keys(fixture.syncFolderSnapshot(path)).filter(name => !(name in before))
        verify(added.every(name => name === ".resource" || name === "temp"), added.join(", "))
    }

    // JOPL-0194: the note save fails after Faristol chose the note's ID, so the note is unconfirmed.
    // When its file is in the folder, as after a write that Faristol could not confirm, the note may
    // link the image, so closing keeps the image. Without the file, closing deletes the image.
    function test_syncFolderKeepsImagesAnUnconfirmedNoteMayLink_data() {
        return [{tag: "note file exists", landed: true}, {tag: "no note file", landed: false}]
    }

    function test_syncFolderKeepsImagesAnUnconfirmedNoteMayLink(data) {
        fixture.usePandoc(true)
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"}))
        fixture.writeSyncFile(path, travel + ".md", itemFile("Travel", {
            id: travel, created_time: "2026-11-01T09:00:00.000Z", updated_time: "2026-11-01T09:00:00.000Z",
            encryption_applied: 0, parent_id: "", deleted_time: 0, type_: 2
        }))
        fixture.makeSyncDirectory(path, "temp")
        fixture.setSetting("Connection/syncFolder", path)
        win = faristol.createObject(test)
        tryVerify(() => win.books.count === 1)
        openWizardWithKeyboard()
        convertWord(fileUrl(fixture.wordFolder + "/report.docx"))
        win.importWizard.next()
        chooseNotebook(travel)
        win.importWizard.next()
        fixture.watchSyncCreations(path, "temp")
        lockAfterImage = path
        win.importWizard.next()
        tryCompare(win, "pending", false)
        fixture.setSyncFolderWritable(path, true)
        lockAfterImage = ""
        verify(!!win.importWizard.problem)
        verify(win.importWizard.problem.indexOf("Your draft stays available") >= 0, win.importWizard.problem)
        compare(created.count, 1)
        const id = created.signalArguments[0][1].id
        verify(fixture.pathExists(path + "/" + id + ".md"))
        verify(fixture.pathExists(path + "/.resource/" + id))
        // The temporary file of the failed note write names the note's ID.
        const notes = fixture.syncCreations().map(name => /^([0-9a-f]{32})\.md\.faristol-tmp-/.exec(name)).filter(match => match && match[1] !== id)
        compare(notes.length, 1)
        const note = notes[0][1]
        verify(!fixture.pathExists(path + "/" + note + ".md"))
        if (data.landed) {
            // The library never read this file, so only the unconfirmed note check can refuse.
            fixture.writeSyncFile(path, note + ".md", itemFile("Quarterly report", {
                id: note, parent_id: travel, created_time: "2026-11-02T09:00:00.000Z", updated_time: "2026-11-02T09:00:00.000Z",
                encryption_applied: 0, deleted_time: 0, type_: 1
            }))
        }

        clickWizard("importCancel")
        tryCompare(win.importWizard, "visible", false)
        tryCompare(deletions, "count", 1)
        compare(deletion(0), [id, !data.landed])
        compare(fixture.pathExists(path + "/" + id + ".md"), data.landed)
        compare(fixture.pathExists(path + "/.resource/" + id), data.landed)
    }

    // JOPL-0201: through a sync folder, the retry of a pending delete checks the import's
    // unconfirmed note again. A note file that the library has not read keeps the image; without
    // that file the retry deletes the image.
    function test_syncFolderRetryChecksTheUnconfirmedNote_data() {
        return [{tag: "note file exists", landed: true}, {tag: "no note file", landed: false}]
    }

    function test_syncFolderRetryChecksTheUnconfirmedNote(data) {
        fixture.usePandoc(true)
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"}))
        fixture.writeSyncFile(path, travel + ".md", itemFile("Travel", {
            id: travel, created_time: "2026-11-01T09:00:00.000Z", updated_time: "2026-11-01T09:00:00.000Z",
            encryption_applied: 0, parent_id: "", deleted_time: 0, type_: 2
        }))
        fixture.makeSyncDirectory(path, "temp")
        fixture.setSetting("Connection/syncFolder", path)
        const key = "folder-" + encodeURIComponent(path)
        win = faristol.createObject(test)
        tryVerify(() => win.books.count === 1)
        openWizardWithKeyboard()
        convertWord(fileUrl(fixture.wordFolder + "/report.docx"))
        win.importWizard.next()
        chooseNotebook(travel)
        win.importWizard.next()
        fixture.watchSyncCreations(path, "temp")
        lockAfterImage = path
        win.importWizard.next()
        tryCompare(win, "pending", false)
        verify(!!win.importWizard.problem)
        compare(created.count, 1)
        const id = created.signalArguments[0][1].id
        const notes = fixture.syncCreations().map(name => /^([0-9a-f]{32})\.md\.faristol-tmp-/.exec(name)).filter(match => match && match[1] !== id)
        compare(notes.length, 1)
        const note = notes[0][1]
        if (data.landed) {
            // The note file lands, and the delete on close is refused.
            fixture.setSyncFolderWritable(path, true)
            fixture.writeSyncFile(path, note + ".md", itemFile("Quarterly report", {
                id: note, parent_id: travel, created_time: "2026-11-02T09:00:00.000Z", updated_time: "2026-11-02T09:00:00.000Z",
                encryption_applied: 0, deleted_time: 0, type_: 1
            }))
        }
        // Otherwise the folder is still read-only, so the delete on close fails.
        clickWizard("importCancel")
        tryCompare(win.importWizard, "visible", false)
        tryCompare(deletions, "count", 1)
        compare(deletion(0), [id, false])
        compare(pendingEntries(key), [id + ":" + note])

        fixture.setSyncFolderWritable(path, true)
        lockAfterImage = ""
        // The next load reads the note file, which does not link the image.
        restartFaristol()
        tryVerify(() => win.books.count === 1)
        tryCompare(deletions, "count", 1)
        compare(deletion(0), [id, !data.landed])
        compare(fixture.pathExists(path + "/" + id + ".md"), data.landed)
        compare(fixture.pathExists(path + "/.resource/" + id), data.landed)
        tryVerify(() => pendingDeletes(key).length === 0)
    }

    // JOPL-0196: a sync folder that is read-only when the wizard closes keeps the image. The next
    // load of that folder deletes it, and the pending entry is keyed by the folder's path.
    function test_syncFolderRetriesAFailedDeleteOnTheNextLoad() {
        fixture.usePandoc(true)
        const path = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"}))
        const notebook = itemFile("Travel", {
            id: travel, created_time: "2026-11-01T09:00:00.000Z", updated_time: "2026-11-01T09:00:00.000Z",
            encryption_applied: 0, parent_id: "", deleted_time: 0, type_: 2
        })
        fixture.writeSyncFile(path, travel + ".md", notebook)
        fixture.setSetting("Connection/syncFolder", path)
        const key = "folder-" + encodeURIComponent(path)
        win = faristol.createObject(test)
        tryVerify(() => win.books.count === 1)
        openWizardWithKeyboard()
        convertWord(fileUrl(fixture.wordFolder + "/report.docx"))
        win.importWizard.next()
        chooseNotebook(travel)
        win.importWizard.next()
        fixture.writeSyncFile(path, travel + ".md", "Not a Joplin item")
        win.importWizard.next()
        tryCompare(win, "pending", false)
        verify(!!win.importWizard.problem)
        compare(created.count, 1)
        const id = created.signalArguments[0][1].id
        fixture.writeSyncFile(path, travel + ".md", notebook)

        lockAfterImage = path
        fixture.setSyncFolderWritable(path, false)
        clickWizard("importCancel")
        tryCompare(win.importWizard, "visible", false)
        tryCompare(deletions, "count", 1)
        compare(deletion(0), [id, false])
        verify(fixture.pathExists(path + "/" + id + ".md"))
        compare(pendingDeletes(key), [id])

        fixture.setSyncFolderWritable(path, true)
        lockAfterImage = ""
        win.destroy()
        win = null
        // destroy() deletes the window later; it must not answer the next load as well.
        wait(0)
        deletions.clear()
        win = faristol.createObject(test)
        tryVerify(() => win.books.count === 1)
        tryCompare(deletions, "count", 1)
        compare(deletion(0), [id, true])
        verify(!fixture.pathExists(path + "/" + id + ".md"))
        verify(!fixture.pathExists(path + "/.resource/" + id))
        tryVerify(() => pendingDeletes(key).length === 0)
    }

    // JOPL-0194: the sample library deletes a stored image that no note links, and keeps a linked
    // one and any resource that Faristol did not store.
    function test_sampleLibraryDeletesOnlyUnlinkedStoredImages() {
        openSample()
        faristolLibrary.attachFile(fixture.attachmentFileUrl("whiteboard.png"), 901, "")
        faristolLibrary.attachFile(fixture.attachmentFileUrl("whiteboard.png"), 902, "")
        tryCompare(created, "count", 2)
        const unlinked = created.signalArguments[0][1].id
        const linked = created.signalArguments[1][1].id
        faristolLibrary.saveNote(win.books.at(0).id, {}, {title: "Linked", body: "![board](:/" + linked + ")"})
        tryCompare(saves, "count", 1)

        faristolLibrary.deleteUnlinkedResource(unlinked)
        faristolLibrary.deleteUnlinkedResource(linked)
        faristolLibrary.deleteUnlinkedResource(missingResource)
        compare(deletions.count, 0, "No answer before control returns to the event loop")
        tryCompare(deletions, "count", 3)
        compare([deletion(0), deletion(1), deletion(2)], [[unlinked, true], [linked, false], [missingResource, false]])
        faristolLibrary.deleteUnlinkedResource(unlinked)
        tryCompare(deletions, "count", 4)
        compare(deletion(3), [unlinked, false])
        tryVerify(() => faristolLibrary.resource(linked).state === "ready")
    }

    // JOPL-0179: a document chosen after a Word document drops the first one's images.
    function test_choosingAnotherFileRemovesTheImages() {
        fixture.usePandoc(true)
        openSample()
        openWizardWithKeyboard()
        convertWord(fileUrl(fixture.wordFolder + "/report.docx"))
        const media = win.importWizard.wordFile.mediaFolder
        verify(fixture.pathExists(media))
        win.importWizard.chooseFile(importFile("Plain.md", body))
        verify(win.importWizard.fileReady)
        compare(win.importWizard.images, [])
        verify(!fixture.pathExists(media))
    }

    function test_withoutPandocExplainsHowToInstallIt() {
        fixture.usePandoc(false)
        openSample()
        const before = JSON.stringify(win.notes.rows())
        openWizardWithKeyboard()
        verify(!win.importWizard.wordFile.available)
        const hint = wizardControl("importPandocHint")
        verify(hint.visible)
        verify(hint.text.includes("install pandoc"), hint.text)
        win.importWizard.chooseFile(fileUrl(fixture.wordFolder + "/report.docx"))
        verify(!win.importWizard.wordFile.converting)
        verify(!win.importWizard.fileReady)
        verify(hint.visible, "A Word document without pandoc keeps the hint")
        compare(wizardControl("importFileProblem").text, "Faristol needs pandoc to import Word documents. Install pandoc, then choose the file again.")
        verify(!wizardControl("importNext").enabled)
        win.importWizard.next()
        compare(win.importWizard.step, 0)
        clickWizard("importCancel")
        tryCompare(win.importWizard, "visible", false)
        compare(JSON.stringify(win.notes.rows()), before)
        compare(win.current, null)
    }

    // A chosen Markdown file needs no pandoc, so the install hint goes away.
    function test_markdownFileHidesThePandocHint() {
        fixture.usePandoc(false)
        openSample()
        openWizardWithKeyboard()
        const hint = wizardControl("importPandocHint")
        verify(hint.visible)
        win.importWizard.chooseFile(importFile("Plain.md", "# Plain\n\nText."))
        tryVerify(() => win.importWizard.fileReady)
        verify(!hint.visible, "No pandoc hint for a Markdown file")
        clickWizard("importCancel")
        tryCompare(win.importWizard, "visible", false)
    }

    function test_reportsConversionErrorsAndTimeouts() {
        fixture.usePandoc(true)
        openSample()
        const before = JSON.stringify(win.notes.rows())
        openWizardWithKeyboard()
        win.importWizard.chooseFile(importFile("broken.docx", "not a zip file"))
        let media = win.importWizard.wordFile.mediaFolder
        verify(media)
        tryCompare(win.importWizard.wordFile, "converting", false)
        verify(!win.importWizard.fileReady)
        verify(!fixture.pathExists(media), "A failed conversion removes the temporary folder")
        compare(wizardControl("importFileProblem").text, "pandoc could not convert this file: Couldn't parse docx file: Did not find end of central directory signature")

        win.importWizard.wordFile.timeout = 300
        win.importWizard.chooseFile(importFile("slow.docx", "never ends"))
        media = win.importWizard.wordFile.mediaFolder
        tryVerify(() => fixture.pathExists(media + "/media/image1.png"))
        tryCompare(win.importWizard.wordFile, "converting", false)
        verify(!win.importWizard.fileReady)
        verify(!fixture.pathExists(media), "A timeout removes the temporary folder")
        compare(wizardControl("importFileProblem").text, "pandoc did not finish converting this file in 1 second(s), so Faristol stopped it.")
        verify(!wizardControl("importNext").enabled)
        clickWizard("importCancel")
        tryCompare(win.importWizard, "visible", false)
        compare(JSON.stringify(win.notes.rows()), before)
    }

    function test_closingTheWizardStopsTheConversion() {
        fixture.usePandoc(true)
        openSample()
        const before = JSON.stringify(win.notes.rows())
        openWizardWithKeyboard()
        win.importWizard.chooseFile(importFile("slow.docx", "never ends"))
        verify(win.importWizard.wordFile.converting)
        const media = win.importWizard.wordFile.mediaFolder
        tryVerify(() => fixture.pathExists(media + "/media/image1.png"))
        keyClick(Qt.Key_Escape)
        tryCompare(win.importWizard, "visible", false)
        verify(!win.importWizard.wordFile.converting)
        verify(!fixture.pathExists(media), "Closing the wizard removes the temporary folder")
        compare(win.importWizard.file, null)
        compare(JSON.stringify(win.notes.rows()), before)
    }

    // The application menu (open) and one of its items; a menu item reads as visible only while
    // its menu is open.
    function openAppMenu() {
        const button = findChild(win.contentItem, "appMenuButton")
        verify(button && button.visible, "The application menu button shows")
        const menu = findChild(button, "appMenu")
        verify(waitForPolish(win))
        mouseClick(button)
        tryCompare(menu, "opened", true)
        return menu
    }
    function appMenuItem(menu, name) {
        const found = Array.from({length: menu.count}, (_, index) => menu.itemAt(index)).find(entry => entry?.objectName === name)
        verify(found, "Missing menu item: " + name)
        return found
    }

    // Import… is in the application menu, with its shortcut in the label.
    function test_toolbarActionAndShortcut() {
        openSample()
        const menu = openAppMenu()
        const action = appMenuItem(menu, "importAction")
        verify(action.visible)
        verify(action.enabled)
        const shortcut = windowObject("importShortcut")
        compare(shortcut.sequence, "Ctrl+I")
        compare(action.text, "Import… (" + shortcut.nativeText + ")")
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
        const before = win.notes.count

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
        compare(win.notes.count, before + 1)
        const created = win.notes.rows().find(note => note.title === "Edited trip plan")
        verify(created)
        compare(created.parent_id, nested.id)
        compare(win.current.id, created.id)
        compare(win.current.body, body, "The note keeps the file's Markdown")
        compare(win.book.id, nested.id)
        compare(win.confirmation, "Imported “Edited trip plan”")
    }

    // The rows of the notebook step's list, by notebook ID.
    function notebookRow(id) {
        const list = wizardControl("importNotebookList")
        for (const row of list.contentItem.children) {
            if (row.objectName === "importNotebook" && row.modelData.id === id)
                return row
        }
        return null
    }

    function shownNotebooks() {
        return win.importWizard.notebookRows.map(row => row.id)
    }

    // Opens the wizard at the notebook step with a Markdown file chosen.
    function openNotebookStep() {
        openSample()
        openWizardWithKeyboard()
        win.importWizard.chooseFile(importFile("Tree.md", body))
        win.importWizard.next()
        compare(win.importWizard.step, 1)
        verify(waitForPolish(win))
    }

    // JOPL-0171: the notebook step is a framed tree with folder icons. Notebooks with children
    // expand and collapse with the mouse and with Right and Left.
    function test_notebookTree() {
        openNotebookStep()
        const wizard = win.importWizard
        const list = wizardControl("importNotebookList")
        compare(list.Accessible.role, Accessible.List)
        compare(list.Accessible.name, "Choose the notebook for the new note.")
        compare(wizard.notebookRows.length, Sample.books.length, "Every notebook shows at first")
        const work = wizard.notebookRows.find(row => row.id === "work")
        verify(work.hasChildren)
        verify(work.expanded)
        compare(wizard.notebookRows.find(row => row.id === "bravo").depth, 1)
        compare(wizard.notebookRows.find(row => row.id === "proc").depth, 2)
        const workRow = notebookRow("work")
        verify(workRow)
        compare(workRow.Accessible.role, Accessible.ListItem)
        compare(workRow.Accessible.description, "Expanded")
        compare(findChild(workRow, "importNotebookExpander").source, "go-down-symbolic")
        verify(findChild(workRow, "importNotebookExpander").opacity > 0)
        compare(findChild(notebookRow("proc"), "importNotebookExpander").opacity, 0, "A notebook without children has no expander")

        tryVerify(() => list.activeFocus)
        chooseNotebook("proc")
        keyClick(Qt.Key_Left)
        compare(wizard.notebookId, "bravo", "Left goes to the parent")
        keyClick(Qt.Key_Left)
        compare(wizard.notebookId, "bravo")
        verify(!shownNotebooks().includes("proc"), "Left collapses the notebook")
        verify(!shownNotebooks().includes("tickets"))
        verify(!wizard.notebookRows.find(row => row.id === "bravo").expanded)
        keyClick(Qt.Key_Right)
        verify(shownNotebooks().includes("proc"), "Right expands the notebook")
        keyClick(Qt.Key_Right)
        const firstChild = shownNotebooks()[shownNotebooks().indexOf("bravo") + 1]
        compare(wizard.notebookId, firstChild, "Right goes to the first child")
        compare(list.currentIndex, shownNotebooks().indexOf(firstChild))
        verify(notebookRow(firstChild).highlighted)
        compare(notebookRow(firstChild).Accessible.selected, true)

        // Collapsing a parent of the chosen notebook chooses the parent.
        wizard.setNotebookExpanded("work", false)
        compare(wizard.notebookId, "work")
        verify(!shownNotebooks().includes("bravo"))
        verify(waitForPolish(win))
        mouseClick(findChild(notebookRow("work"), "importNotebookExpander"))
        verify(shownNotebooks().includes("bravo"), "Clicking the expander expands the notebook")

        list.forceActiveFocus()
        keyClick(Qt.Key_Down)
        compare(wizard.notebookId, "bravo", "Down chooses the next row")
        compare(list.currentIndex, shownNotebooks().indexOf("bravo"))
        keyClick(Qt.Key_Up)
        compare(wizard.notebookId, "work", "Up chooses the row before")
        keyClick(Qt.Key_Home)
        compare(wizard.notebookId, shownNotebooks()[0])
        keyClick(Qt.Key_End)
        compare(wizard.notebookId, shownNotebooks()[shownNotebooks().length - 1])
        chooseNotebook("work")
        keyClick(Qt.Key_Return)
        compare(wizard.step, 2, "Return goes on from the tree")
        compare(wizard.notebookId, "work")
    }

    // JOPL-0171: the filter narrows the tree to the matches and their parents, and an empty list
    // or a filter without matches shows a placeholder.
    function test_notebookFilterAndEmptyList() {
        openNotebookStep()
        const wizard = win.importWizard
        const filter = wizardControl("importNotebookFilter")
        const placeholder = wizardControl("importNotebookPlaceholder")
        verify(!placeholder.visible)
        filter.forceActiveFocus()
        for (const key of "proc")
            keyClick(key)
        compare(filter.text, "proc")
        compare(shownNotebooks(), ["work", "bravo", "proc"], "A match keeps its parent notebooks")
        verify(!placeholder.visible)
        chooseNotebook("proc")
        keyClick(Qt.Key_Return)
        compare(wizard.step, 2, "Return in the filter goes on")
        compare(wizard.notebookId, "proc")
        wizard.back()

        filter.text = "nothing like this"
        compare(shownNotebooks(), [])
        verify(placeholder.visible)
        compare(placeholder.text, "No notebook matches the filter")
        filter.text = ""
        compare(wizard.notebookRows.length, Sample.books.length)
        verify(!placeholder.visible)

        wizard.notebooks = []
        verify(placeholder.visible)
        compare(placeholder.text, "No notebooks")
        verify(!wizardControl("importNext").enabled, "Next stays disabled without a notebook")
    }

    // JOPL-0172: the review step puts the title and the destination in labelled form rows, shows a
    // nested destination's full path, and frames the preview under a visible heading.
    function test_reviewForm() {
        openSample()
        openWizardWithKeyboard()
        reviewImport(importFile("Review.md", body), "proc")
        const title = wizardControl("importTitle")
        compare(title.K.FormData.label, "Title:")
        compare(title.Accessible.name, "Title")
        const destination = wizardControl("importDestination")
        compare(destination.parent.K.FormData.label, "Destination:")
        compare(destination.text, win.path(win.byId.get("proc")))
        compare(destination.text, "🦐 Work  ›  Bravo  ›  Procedures", "A nested notebook shows its full path")
        compare(destination.Accessible.name, "Destination: " + destination.text)
        const heading = wizardControl("importPreviewHeading")
        verify(heading.visible)
        compare(heading.text, "Preview")
        const preview = wizardControl("importPreview")
        compare(preview.Accessible.name, "Preview")
        verify(preview.K.StyleHints.showFramedBackground)
        // The KDE desktop style draws the frame that the hint asks for. Fusion (macOS) has none.
        if (fixture.controlsStyle === "org.kde.desktop")
            verify(preview.background && preview.background.visible, "The preview has a frame")
        verify(waitForPolish(win))
        verify(heading.mapToItem(preview, 0, heading.height).y <= 0, "The heading is above the frame")
        tryVerify(() => !!findChild(win.importWizard.contentItem, "importPreviewBody"))
        verify(findChild(preview, "importPreviewBody"), "The preview renders inside the frame")
        win.importWizard.back()
        chooseNotebook("digital")
        win.importWizard.next()
        compare(destination.text, "Digital Setup")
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
        const before = JSON.stringify(win.notes.rows())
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
        compare(JSON.stringify(win.notes.rows()), before)
        compare(win.current, null, "No note opened")
    }

    // JOPL-0170: before a file is chosen the step shows a placeholder whose button opens the file
    // dialog. A chosen file shows its icon, name, path and size with a Positive message.
    function test_fileStepPlaceholderAndSummary() {
        openSample()
        openWizardWithKeyboard()
        const wizard = win.importWizard
        const dialog = findChild(wizard, "importFileDialog")
        verify(dialog)
        const placeholder = wizardControl("importFilePlaceholder")
        const choose = wizardControl("importChooseFile")
        const summary = wizardControl("importFileSummary")
        verify(placeholder.visible)
        compare(placeholder.text, "No file chosen")
        verify(choose.visible)
        tryVerify(() => choose.activeFocus, 5000, "The placeholder's button has the focus")
        verify(!summary.visible)
        verify(!wizardControl("importDetectedType").visible)

        const text = "# Summary\n\nÀ body.\n"
        const url = importFile("Summary notes.md", text)
        wizard.chooseFile(url)
        verify(wizard.fileReady)
        verify(!placeholder.visible)
        verify(summary.visible)
        compare(wizardControl("importFileName").text, "Summary notes.md")
        compare(wizardControl("importFilePath").text, decodeURIComponent(url.slice("file://".length)))
        compare(wizard.file.size, 20, "The size counts bytes, not characters")
        compare(wizardControl("importFileSize").text, Qt.locale().formattedDataSize(20))
        compare(wizardControl("importFileIcon").source, "text-markdown")
        const detected = wizardControl("importDetectedType")
        verify(detected.visible)
        compare(detected.type, K.MessageType.Positive)
        const change = wizardControl("importChangeFile")
        compare(change.Accessible.name, "Choose Another File…")
        tryVerify(() => change.activeFocus, 5000, "Focus moves to the chosen file's button")
        // Each button opens the file dialog. The offscreen dialog takes the window's focus, so
        // this is the last part of the test.
        verify(waitForPolish(win))
        mouseClick(change)
        tryCompare(dialog, "visible", true)
        dialog.reject()
        tryCompare(dialog, "visible", false)
        wizard.chooseFile("https://example.test/remote.md")
        wizard.file = null
        verify(placeholder.visible)
        verify(waitForPolish(win))
        mouseClick(choose)
        tryCompare(dialog, "visible", true)
        dialog.reject()
        tryCompare(dialog, "visible", false)
    }

    // JOPL-0170: a file Faristol cannot import shows an error whose action opens the file dialog.
    function test_fileProblemOffersAnotherFile() {
        openSample()
        openWizardWithKeyboard()
        const wizard = win.importWizard
        const dialog = findChild(wizard, "importFileDialog")
        wizard.chooseFile(importFile("page.html", "<p>Hello</p>"))
        verify(!wizard.fileReady)
        const problem = wizardControl("importFileProblem")
        verify(problem.visible)
        compare(problem.type, K.MessageType.Error)
        compare(problem.Accessible.role, Accessible.AlertMessage)
        verify(!wizardControl("importFilePlaceholder").visible)
        verify(!wizardControl("importFileSummary").visible)
        compare(problem.actions.length, 1)
        const action = problem.actions[0]
        compare(action.text, "Choose Another File…")
        verify(action.enabled)
        // Focus moves to the action, so Return opens the file dialog.
        tryVerify(() => {
            for (let item = win.activeFocusItem; item; item = item.parent) {
                if (item === problem)
                    return true
            }
            return false
        }, 5000, "The error's action has the focus")
        keyClick(Qt.Key_Space)
        tryCompare(dialog, "visible", true)
        dialog.reject()
        tryCompare(dialog, "visible", false)
        compare(wizard.step, 0)
    }

    function test_refusesFilesThatAreNotMarkdown() {
        openSample()
        openWizardWithKeyboard()
        win.importWizard.chooseFile(importFile("report.html", "<p>Hello</p>"))
        verify(!win.importWizard.fileReady)
        verify(!wizardControl("importNext").enabled)
        const problem = wizardControl("importFileProblem")
        verify(problem.visible)
        verify(problem.text.startsWith("Faristol imports Markdown files only."), problem.text)

        win.importWizard.chooseFile(importFile("binary.md", "text\u0000more"))
        verify(!win.importWizard.fileReady)
        compare(wizardControl("importFileProblem").text, "This file is not UTF-8 text, so Faristol cannot import it as Markdown.")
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
        win = faristol.createObject(test)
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
        if (fixture.controlsStyle !== "org.kde.desktop")
            skip("Only the KDE desktop style puts a close button in a dialog's title bar")
        fixture.reset({
            id: serviceNote, parent_id: serviceFolder, title: "Known title", body: "Existing",
            updated_time: 1711972800000, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        }, {}, [], false)
        win = faristol.createObject(test)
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
        win = faristol.createObject(test)
        verify(win)
        tryVerify(() => win.books.count === 2)
        compare(win.librarySource, LibrarySource.Folder)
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
        win = faristol.createObject(test)
        tryVerify(() => win.books.count === 1)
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
        compare(win.notes.count, 0)
    }

    // JOPL-0169: the KDE assistant frame. Each step has a heading and a step indicator, Back keeps
    // its place, and Next or Import is the default button that Enter activates.
    function test_assistantFrame() {
        openSample()
        openWizardWithKeyboard()
        const wizard = win.importWizard
        const heading = wizardControl("importStep")
        const indicator = wizardControl("importStepIndicator")
        const back = wizardControl("importBack")
        const next = wizardControl("importNext")
        const cancel = wizardControl("importCancel")
        verify(waitForPolish(win))
        const backPlace = back.mapToItem(wizard.footer, 0, 0)
        const titles = ["Choose the file", "Choose the notebook", "Review the note"]

        wizard.chooseFile(importFile("Frame.md", body))
        verify(wizard.fileReady)
        for (let step = 0; step < 3; ++step) {
            compare(wizard.step, step)
            compare(heading.text, titles[step])
            compare(heading.Accessible.name, "Step " + (step + 1) + " of 3: " + titles[step])
            compare(indicator.count, 3)
            compare(indicator.currentIndex, step)
            compare(indicator.Accessible.name, "Step " + (step + 1) + " of 3")
            verify(back.visible, "Back shows on every step")
            compare(back.enabled, step > 0, "Back is disabled on the first step only")
            verify(waitForPolish(win))
            compare(back.mapToItem(wizard.footer, 0, 0), backPlace, "Back keeps its place")
            verify(next.highlighted, "Next or Import is the default button")
            verify(next.x > cancel.x, "The default button is at the right")
            compare(next.icon.name, step < 2 ? "go-next" : "dialog-ok-apply")
            if (step < 2) {
                // Enter goes on from a control that does not use Enter itself.
                tryVerify(() => wizard.contentItem.activeFocus || findChild(wizard.contentItem, "importNotebookList").activeFocus
                    || findChild(wizard.contentItem, "importChangeFile").activeFocus)
                wizard.contentItem.forceActiveFocus()
                keyClick(Qt.Key_Return)
                tryCompare(wizard, "step", step + 1)
            }
        }
        compare(back.icon.name, "go-previous")
        // Screen readers get the button names without the accelerator marks.
        compare([back, cancel, next, wizardControl("importChooseFile")].map(button => button.Accessible.name), ["Back", "Cancel", "Import", "Choose File…"])
        const names = fixture.accessibleChildren(wizard.footer.parent).map(child => child.name)
        for (const name of ["Back", "Cancel", "Import", "Step 3 of 3"])
            verify(names.includes(name), name + " in " + JSON.stringify(names))
        mouseClick(back)
        compare(wizard.step, 1)
        clickWizard("importCancel")
        tryCompare(wizard, "visible", false)
    }

    // JOPL-0169: Alt with the marked letter of Cancel closes the wizard on every step and imports
    // nothing. Whether the style underlines the letter is not checked here.
    function test_cancelAccelerator_data() {
        return [{tag: "file", step: 0}, {tag: "notebook", step: 1}, {tag: "review", step: 2}]
    }

    function test_cancelAccelerator(data) {
        if (!fixture.mnemonicsEnabled)
            skip("Qt turns off Alt accelerators on macOS, which has none")
        openSample()
        const before = JSON.stringify(win.notes.rows())
        openWizardWithKeyboard()
        const wizard = win.importWizard
        wizard.chooseFile(importFile("Keys.md", body))
        verify(wizard.fileReady)
        if (data.step > 0) {
            wizard.next()
            chooseNotebook(win.books.at(0).id)
        }
        if (data.step > 1)
            wizard.next()
        compare(wizard.step, data.step)
        verify(waitForPolish(win))
        keyClick(Qt.Key_C, Qt.AltModifier)
        tryCompare(wizard, "visible", false)
        compare(saves.count, 0)
        compare(JSON.stringify(win.notes.rows()), before)
    }

    // JOPL-0198: Alt with the marked letter of Next, Back and Import moves through the steps and
    // imports the note. Each step can go back and on again, so every footer button keeps its key.
    function test_stepAccelerators() {
        if (!fixture.mnemonicsEnabled)
            skip("Qt turns off Alt accelerators on macOS, which has none")
        openSample()
        const before = win.notes.count
        openWizardWithKeyboard()
        const wizard = win.importWizard
        const press = key => {
            verify(waitForPolish(win))
            keyClick(key, Qt.AltModifier)
        }
        press(Qt.Key_N)
        compare(wizard.step, 0, "Alt+N does nothing before a file is chosen")
        wizard.chooseFile(importFile("Accelerators.md", body))
        verify(wizard.fileReady)
        press(Qt.Key_B)
        compare(wizard.step, 0, "Alt+B does nothing on the first step")
        press(Qt.Key_N)
        tryCompare(wizard, "step", 1)
        press(Qt.Key_B)
        tryCompare(wizard, "step", 0)
        press(Qt.Key_N)
        tryCompare(wizard, "step", 1)
        chooseNotebook(win.books.at(0).id)
        press(Qt.Key_N)
        tryCompare(wizard, "step", 2)
        press(Qt.Key_B)
        tryCompare(wizard, "step", 1)
        press(Qt.Key_N)
        tryCompare(wizard, "step", 2)
        compare(wizardControl("importNext").Accessible.name, "Import")
        press(Qt.Key_I)
        tryCompare(wizard, "visible", false)
        tryCompare(win, "pending", false)
        compare(win.notes.count, before + 1)
        compare(win.current.title, "Trip plan")
    }

    // JOPL-0169: the dialog fits each step's content instead of a fixed size with empty space.
    function test_wizardFitsEachStep() {
        openSample()
        openWizardWithKeyboard()
        const wizard = win.importWizard
        verify(waitForPolish(win))
        const fileHeight = wizard.height
        verify(wizard.height <= wizard.implicitHeight + 1, "The dialog is no taller than step 1 needs")
        verify(wizard.height <= 32 * win.u)
        const step = wizardControl("importFileStep")
        // Below the step's last control, only the dialog's padding remains.
        const footerTop = wizard.footer.mapToItem(wizard.contentItem, 0, 0).y
        verify(footerTop - (step.y + step.height) <= 3 * win.textHeight, "No large empty area below step 1")

        wizard.chooseFile(importFile("Fit.md", body))
        wizard.next()
        verify(waitForPolish(win))
        const list = wizardControl("importNotebookList")
        verify(list.contentHeight > 0)
        verify(list.height >= Math.min(list.contentHeight, wizard.height / 2) - 1, "The notebook list uses the height it needs")
        verify(wizard.height !== fileHeight || list.contentHeight < 6 * win.u, "The dialog resizes for the notebook step")
        clickWizard("importCancel")
        tryCompare(wizard, "visible", false)
    }

    // JOPL-0169: a busy indicator shows while the window saves the note.
    function test_busyIndicatorDuringTheSave() {
        fixture.reset({
            id: serviceNote, parent_id: serviceFolder, title: "Known title", body: "Existing",
            updated_time: 1711972800000, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        }, {}, [], false)
        win = faristol.createObject(test)
        verify(win)
        service.connectLibrary("fixture", fixture.port)
        tryCompare(win, "serviceLibrary", true)
        openWizardWithKeyboard()
        reviewImport(importFile("Busy.md", body), serviceFolder)
        const busy = wizardControl("importBusy")
        verify(!busy.visible)
        tryVerify(() => wizardControl("importTitle").activeFocus)
        keyClick(Qt.Key_Return)
        verify(win.importing, "Enter in the title field starts the import")
        verify(busy.visible)
        verify(busy.running)
        compare(wizardControl("importNext").text, "Importing…")
        verify(!wizardControl("importBack").enabled)
        verify(!wizardControl("importCancel").enabled)
        tryCompare(win.importWizard, "visible", false)
        verify(!busy.running)
    }

    // JOPL-0169: the wizard's icons load again after a colour scheme switch, like the window's.
    function test_iconsFollowTheColourScheme() {
        openSample()
        openWizardWithKeyboard()
        const names = ["importBack", "importCancel", "importNext", "importChooseFile"]
        const before = names.map(name => wizardControl(name).icon.name)
        compare(before, ["go-previous", "dialog-cancel", "go-next", "document-open"])
        // Main.refreshIcons() clears every themed icon for a moment, then sets it again.
        win.refreshingIcons = true
        compare(names.map(name => wizardControl(name).icon.name), ["", "", "", ""])
        win.refreshingIcons = false
        compare(names.map(name => wizardControl(name).icon.name), before)
    }
}
