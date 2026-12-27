import QtQuick
import QtTest
import com.canpicasoft.faristol.library
import "../src" as Faristol
import "../src/NotebookArtwork.js" as NotebookArtwork
import "../src/Sample.js" as Sample

// Per-notebook cover overrides with Change cover and Reset cover (JOPL-0069). Every library is a
// loopback fixture, a disposable sync folder or the injected fixture library, never a Joplin profile.
TestCase {
    id: test
    name: "CoverOverride"
    when: windowShown

    // connectedtest.cpp exposes the harness objects as context properties.
    // qmllint disable unqualified
    readonly property var service: harnessService
    readonly property var fixture: harnessFixture
    readonly property var backend: harnessScratchpad
    // qmllint enable unqualified

    property var win
    property string syncFolder: ""
    Component { id: faristol; Faristol.Main {} }

    readonly property string folderId: "22222222222222222222222222222222"
    readonly property string archiveId: "33333333333333333333333333333333"
    readonly property string noteId: "11111111111111111111111111111111"
    readonly property string label: "🦊 Fixture notebook"
    readonly property string emojiIcon: '{"emoji":"🦊"}'

    function init() {
        fixture.clearSettings()
        fixture.reset({
            id: noteId, parent_id: folderId, title: "Known title", body: "Cover passage okapi",
            updated_time: 1711972800000, markup_language: 1, encryption_applied: 0,
            is_locked: 0, is_todo: 0, deleted_time: 0, share_id: ""
        }, {}, [], false)
        syncFolder = ""
    }

    function cleanup() {
        if (win)
            win.destroy()
        win = null
        fixture.clearSettings()
    }

    // Sync folder items as Joplin serializes them: title, blank line, body, then properties.
    function item(title, body, props) {
        const lines = [title, ""]
        if (body)
            lines.push(body, "")
        for (const key of Object.keys(props))
            lines.push(key + ": " + props[key])
        return lines.join("\n")
    }

    function folderItem(id, title, parent) {
        return item(title, "", {
            id: id, created_time: "2026-11-01T09:00:00.000Z", updated_time: "2026-11-01T09:00:00.000Z",
            user_created_time: "", user_updated_time: "", encryption_cipher_text: "", encryption_applied: 0,
            parent_id: parent, is_shared: 0, share_id: "", master_key_id: "",
            icon: id === folderId ? emojiIcon : "", deleted_time: 0, type_: 2
        })
    }

    function noteItem() {
        return item("Known title", "Cover passage okapi", {
            id: noteId, parent_id: folderId, created_time: "2026-11-01T09:00:00.000Z",
            updated_time: "2026-11-01T09:00:00.000Z", is_conflict: 0, latitude: "0.00000000", author: "",
            source_url: "", is_todo: 0, todo_due: 0, todo_completed: 0, source: "joplin-desktop",
            markup_language: 1, encryption_cipher_text: "", encryption_applied: 0, is_shared: 0,
            share_id: "", conflict_original_id: "", deleted_time: 0, type_: 1
        })
    }

    // Writes the two notebooks as the source holds them. A rename or move rewrites them.
    function writeNotebooks(source, title, parent) {
        if (source === "service") {
            fixture.setNotebookList([
                {id: folderId, title: title, parent_id: parent, icon: emojiIcon, deleted_time: 0},
                {id: archiveId, title: "Archive", parent_id: "", icon: "", deleted_time: 0}
            ])
            return
        }
        if (!syncFolder) {
            syncFolder = fixture.makeSyncFolder(JSON.stringify({version: 3, e2ee: {value: false, updatedTime: 0}, appMinVersion: "3.7.0"}))
            fixture.writeSyncFile(syncFolder, noteId + ".md", noteItem())
        }
        fixture.writeSyncFile(syncFolder, folderId + ".md", folderItem(folderId, title, parent))
        fixture.writeSyncFile(syncFolder, archiveId + ".md", folderItem(archiveId, "Archive", ""))
    }

    // Opens a new window on the source, as a restart does.
    function openLibrary(source) {
        if (win)
            win.destroy()
        if (source === "folder")
            fixture.setSetting("Connection/syncFolder", syncFolder)
        win = faristol.createObject(test)
        verify(win)
        if (source === "service") {
            service.connectLibrary("fixture", fixture.port)
            tryCompare(win, "serviceLibrary", true)
        }
        const kind = source === "folder" ? LibrarySource.Folder : LibrarySource.Service
        tryVerify(() => win.librarySource === kind && win.byId.has(folderId) && win.byId.has(archiveId))
        tryCompare(win, "searchState", "complete")
    }

    // Reads the notebook list again after a rename or move.
    function reload(source, title, parent) {
        if (source === "service")
            service.connectLibrary("fixture", fixture.port)
        else
            verify(win.openSyncFolder(syncFolder))
        tryVerify(() => win.byId.get(folderId)?.title === title && win.byId.get(folderId)?.parent_id === parent
                  && win.byId.has(archiveId))
        tryCompare(win, "searchState", "complete")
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

    function clickVisibleText(text) {
        let item
        tryVerify(() => !!(item = findVisibleItem(win.contentItem, child => child.text === text)), 5000, text)
        verify(waitForPolish(win), text)
        mouseClick(item)
    }

    function artworkOf(jacket) {
        return [jacket.motif, String(jacket.paper), String(jacket.ink), String(jacket.spot)]
    }

    function expected(artwork) {
        return [artwork.motif, String(artwork.paper), String(artwork.ink), String(artwork.spot)]
    }

    function card(title) {
        let found
        tryVerify(() => !!(found = findVisibleItem(win.contentItem, item =>
            item.Accessible.name === title && item.focusPolicy === Qt.StrongFocus && item.modelData !== undefined)), 5000, title)
        return found
    }

    function cardArtwork(title) {
        const jacket = findVisibleItem(card(title), item => item instanceof Faristol.Jacket)
        verify(jacket, title)
        return artworkOf(jacket)
    }

    function windowObject(name) {
        for (let i = 0; i < win.contentData.length; ++i) {
            if (win.contentData[i].objectName === name)
                return win.contentData[i]
        }
        return null
    }

    // The shelf card, the sidebar header and the search swatch all show `artwork`.
    function checkIdentity(title, artwork) {
        win.home()
        tryVerify(() => win.onShelf && !win.book)
        let parent = win.byId.get(folderId).parent_id
        if (parent) {
            clickVisibleText("Archive")
            tryVerify(() => win.book?.id === archiveId && !win.pending)
        }
        compare(cardArtwork(title), expected(artwork), "shelf card")
        clickVisibleText(title)
        tryVerify(() => win.book?.id === folderId && win.current?.id === noteId && !win.pending)
        const header = findChild(win.contentItem, "sidebarJacket")
        tryVerify(() => header.visible)
        compare(artworkOf(header), expected(artwork), "sidebar header")

        win.startSearch()
        const field = findChild(win.contentItem, "searchField")
        field.text = "okapi"
        tryCompare(win, "query", "okapi")
        keyClick(Qt.Key_Down)
        tryVerify(() => win.previewBook?.id === folderId)
        const swatch = findChild(win.contentItem, "searchPreviewSwatch")
        tryVerify(() => swatch.visible)
        compare(artworkOf(swatch), expected(artwork), "search swatch")
        win.closeSearch()
        win.home()
        tryVerify(() => win.onShelf && !win.book)
        if (parent) {
            clickVisibleText("Archive")
            tryVerify(() => win.book?.id === archiveId && !win.pending)
        }
    }

    // Opens the card's actions with the Menu key and runs one of them with the keyboard.
    function cardAction(title, name) {
        const target = card(title)
        // Let navigation finish moving focus first.
        wait(0)
        target.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(target, "activeFocus", true)
        keyClick(Qt.Key_Menu)
        const menu = windowObject("coverMenu")
        tryVerify(() => menu.opened && menu.activeFocus)
        let item = null
        for (let i = 0; i < menu.count; ++i) {
            if (menu.itemAt(i).objectName === name)
                item = menu.itemAt(i)
        }
        verify(item?.enabled, name)
        for (let step = 0; step <= menu.count && menu.itemAt(menu.currentIndex) !== item; ++step)
            keyClick(Qt.Key_Down)
        compare(menu.itemAt(menu.currentIndex), item, name + " is reachable with the arrow keys")
        keyClick(Qt.Key_Return)
        tryCompare(menu, "visible", false)
    }

    function chooseCover(title, motif) {
        cardAction(title, "changeCover")
        const picker = windowObject("coverPicker")
        tryCompare(picker, "opened", true)
        const choice = findVisibleItem(picker.contentItem, item => item.Accessible.name === win.motifNames[motif])
        verify(choice)
        choice.forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_Return)
        tryCompare(picker, "visible", false)
    }

    // Nothing reaches the source: no Joplin write and no changed sync folder file.
    function sourceState(source) {
        return source === "service"
            ? fixture.requests.filter(request => request.method !== "GET").length
            : JSON.stringify(fixture.syncFolderSnapshot(syncFolder))
    }

    function test_overrideAndReset_data() {
        return [{tag: "Joplin service", source: "service"}, {tag: "sync folder", source: "folder"}]
    }

    function test_overrideAndReset(data) {
        writeNotebooks(data.source, "Fixture notebook", "")
        openLibrary(data.source)
        const derived = NotebookArtwork.forNotebookId(folderId)
        compare(cardArtwork(label), expected(derived))
        const chosen = (derived.motif + 7) % NotebookArtwork.palettes.length
        const before = sourceState(data.source)

        chooseCover(label, chosen)
        compare(win.emoji(win.byId.get(folderId)), "🦊")
        checkIdentity(label, NotebookArtwork.forMotif(chosen))
        compare(sourceState(data.source), before, "Changing a cover writes nothing to the source")

        // Rename and move the notebook, then restart.
        writeNotebooks(data.source, "Zebra notebook", archiveId)
        const moved = "🦊 Zebra notebook"
        reload(data.source, "Zebra notebook", archiveId)
        checkIdentity(moved, NotebookArtwork.forMotif(chosen))
        openLibrary(data.source)
        checkIdentity(moved, NotebookArtwork.forMotif(chosen))
        compare(win.emoji(win.byId.get(folderId)), "🦊")

        const beforeReset = sourceState(data.source)
        cardAction(moved, "resetCover")
        checkIdentity(moved, derived)
        compare(sourceState(data.source), beforeReset, "Resetting a cover writes nothing to the source")
        openLibrary(data.source)
        checkIdentity(moved, derived)
        compare(win.emoji(win.byId.get(folderId)), "🦊")
    }

    function test_invalidOverrideFallsBack_data() {
        return [{tag: "text", value: "banana"}, {tag: "too large", value: 99}, {tag: "negative", value: -1},
                {tag: "fraction", value: 1.5}]
    }

    function test_invalidOverrideFallsBack(data) {
        fixture.setSetting("NotebookCovers/" + folderId, data.value)
        // The sample notebook "work" carries fixture cover 0.
        fixture.setSetting("NotebookCovers/work", data.value)
        writeNotebooks("service", "Fixture notebook", "")
        openLibrary("service")
        compare(cardArtwork(label), expected(NotebookArtwork.forNotebookId(folderId)))
        openFixtureLibrary()
        compare(cardArtwork("🦐 Work"), expected(NotebookArtwork.forMotif(0)))
    }

    // The fixture library opens only when a test injects its rows (JOPL-0105).
    function openFixtureLibrary() {
        if (win)
            win.destroy()
        win = faristol.createObject(test, {fixtureBooks: Sample.books, fixtureNotes: Sample.notes()})
        verify(win)
        tryCompare(win, "librarySource", LibrarySource.Fixture)
    }

    function test_fixtureResetReturnsFixtureCover() {
        openFixtureLibrary()
        compare(cardArtwork("🦐 Work"), expected(NotebookArtwork.forMotif(0)))
        chooseCover("🦐 Work", 9)
        compare(cardArtwork("🦐 Work"), expected(NotebookArtwork.forMotif(9)))
        compare(win.emoji(win.byId.get("work")), "🦐")
        cardAction("🦐 Work", "resetCover")
        compare(cardArtwork("🦐 Work"), expected(NotebookArtwork.forMotif(0)))
        compare(win.emoji(win.byId.get("work")), "🦐")
    }

    function test_importedCoverPersistsAndCanBeReused() {
        openFixtureLibrary()
        cardAction("🦐 Work", "changeCover")
        let picker = windowObject("coverPicker")
        tryCompare(picker, "opened", true)
        const importButton = findChild(picker, "importCoverImage")
        verify(importButton?.visible && importButton.enabled)
        picker.importImage(Qt.resolvedUrl("tst_cover_override.qml"))
        verify(picker.importError.length > 0)
        verify(picker.opened)
        verify(!win.hasCoverOverride(win.byId.get("work")))

        const original = fixture.attachmentFileUrl("whiteboard.png")
        const dialog = findChild(picker, "coverImageFileDialog")
        verify(dialog)
        importButton.forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_Space)
        tryCompare(dialog, "visible", true)
        dialog.reject()
        tryCompare(dialog, "visible", false)
        verify(picker.opened)
        // Feed the picked URL through the same handler the native dialog uses.
        picker.importImage(original)
        compare(picker.importError, "")
        tryCompare(picker, "visible", false)
        let jacket = findVisibleItem(card("🦐 Work"), item => item instanceof Faristol.Jacket)
        tryCompare(jacket, "imageReady", true)
        const imported = jacket.imageSource.toString()
        verify(imported !== original.toString(), "The cover has its own local copy")

        win.destroy()
        win = null
        wait(0)
        verify(backend.restartScratchpadFixture(false))
        openFixtureLibrary()
        jacket = findVisibleItem(card("🦐 Work"), item => item instanceof Faristol.Jacket)
        tryCompare(jacket, "imageReady", true)
        compare(jacket.imageSource.toString(), imported)

        win.openBook(win.byId.get("work"))
        tryVerify(() => win.book?.id === "work" && !win.pending)
        const header = findChild(win.contentItem, "sidebarJacket")
        tryCompare(header, "imageReady", true)
        compare(header.imageSource.toString(), imported)
        win.home()
        tryVerify(() => win.onShelf && !win.book)

        cardAction("Personal", "changeCover")
        picker = windowObject("coverPicker")
        tryCompare(picker, "opened", true)
        const choice = findVisibleItem(picker.contentItem, item => item.Accessible.name === "Imported cover 1")
        verify(choice)
        choice.forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_Return)
        tryCompare(picker, "visible", false)
        const personalJacket = findVisibleItem(card("Personal"), item => item instanceof Faristol.Jacket)
        tryCompare(personalJacket, "imageReady", true)
        compare(personalJacket.imageSource.toString(), imported)

        cardAction("🦐 Work", "resetCover")
        jacket = findVisibleItem(card("🦐 Work"), item => item instanceof Faristol.Jacket)
        tryCompare(jacket, "imageReady", false)
        compare(cardArtwork("🦐 Work"), expected(NotebookArtwork.forMotif(0)))
        compare(personalJacket.imageSource.toString(), imported)
    }

    // Imports a copy of the fixture image as the cover of `title` and returns its "image:" ID.
    function importCover(title, id) {
        cardAction(title, "changeCover")
        const picker = windowObject("coverPicker")
        tryCompare(picker, "opened", true)
        picker.importImage(fixture.attachmentFileUrl("whiteboard.png"))
        compare(picker.importError, "")
        tryCompare(picker, "visible", false)
        const cover = win.coverOverride(id)
        verify(win.coverImageUrl(cover).toString() !== "", title)
        return cover
    }

    function importedChoice(picker, cover) {
        let found
        tryVerify(() => !!(found = findVisibleItem(picker.contentItem, item => item.modelData === cover)), 5000, cover)
        return found
    }

    function test_removeImportedCover() {
        openFixtureLibrary()
        const workCover = importCover("🦐 Work", "work")
        const personalCover = importCover("Personal", "personal")
        verify(workCover !== personalCover)

        cardAction("Personal", "changeCover")
        const picker = windowObject("coverPicker")
        tryCompare(picker, "opened", true)
        verify(picker.imported.includes(workCover) && picker.imported.includes(personalCover))

        // Built-in covers have no remove control, even with keyboard focus.
        const motif = findVisibleItem(picker.contentItem, item => item.Accessible.name === win.motifNames[0])
        verify(motif)
        motif.forceActiveFocus(Qt.TabFocusReason)
        verify(!findChild(motif, "removeCover").visible)
        const imports = picker.imported.length
        keyClick(Qt.Key_Delete)
        verify(picker.opened)
        compare(picker.imported.length, imports)

        // The control shows on hover and on keyboard focus, and has an accessible name.
        let choice = importedChoice(picker, workCover)
        let remove = findChild(choice, "removeCover")
        verify(!remove.visible)
        verify(waitForPolish(win))
        mouseMove(choice)
        tryVerify(() => remove.visible, 5000, "shown on hover")
        mouseMove(remove)
        tryVerify(() => remove.hovered && remove.visible, 5000, "stays shown while the pointer is on it")
        mouseMove(motif)
        tryVerify(() => !remove.visible, 5000, "hidden without hover")
        choice.forceActiveFocus(Qt.TabFocusReason)
        verify(remove.visible)
        const position = picker.imported.indexOf(workCover)
        compare(remove.Accessible.name, "Remove imported cover " + (position + 1))

        // The Delete key removes the focused cover. The notebook that used it gets its default cover.
        const count = picker.imported.length
        keyClick(Qt.Key_Delete)
        verify(picker.opened, "The picker stays open")
        compare(picker.importError, "")
        compare(picker.imported.length, count - 1)
        verify(!picker.imported.includes(workCover))
        compare(win.coverImageUrl(workCover).toString(), "")
        verify(!win.coverOverride("work"))
        compare(cardArtwork("🦐 Work"), expected(NotebookArtwork.forMotif(0)))
        verify(win.activeFocusItem?.modelData !== undefined, "Focus moves to a nearby imported cover")
        compare(win.activeFocusItem.modelData, picker.imported[Math.min(position, picker.imported.length - 1)])

        // A mouse click removes the cover the current notebook uses.
        choice = importedChoice(picker, personalCover)
        remove = findChild(choice, "removeCover")
        choice.forceActiveFocus(Qt.TabFocusReason)
        verify(remove.visible)
        verify(waitForPolish(win))
        mouseClick(remove)
        tryVerify(() => !picker.imported.includes(personalCover))
        verify(picker.opened)
        compare(win.coverImageUrl(personalCover).toString(), "")
        verify(!win.hasCoverOverride(win.byId.get("personal")))
        compare(picker.currentImage, "")

        // Removing every imported cover leaves focus on Import image.
        for (let left = picker.imported.length; left > 0; --left) {
            verify(win.activeFocusItem?.modelData !== undefined)
            keyClick(Qt.Key_Delete)
            compare(picker.imported.length, left - 1)
        }
        compare(win.activeFocusItem, findChild(picker, "importCoverImage"))
        const caption = findVisibleItem(picker.contentItem, item => item.text === "Imported covers")
        verify(!caption)
        picker.close()
        tryCompare(picker, "visible", false)
    }

    function test_sidebarGearChangesAndResetsCurrentCover() {
        fixture.setSetting("Shelf/cardSize", "none")
        openFixtureLibrary()
        win.openBook(win.byId.get("work"))
        tryVerify(() => win.book?.id === "work" && !win.pending)

        const gear = findChild(win.contentItem, "configureNotebook")
        verify(gear, "The notebook title has a configure button")
        tryVerify(() => gear.visible && gear.enabled)
        verify(waitForPolish(win))
        mouseClick(gear)
        const menu = windowObject("coverMenu")
        tryCompare(menu, "opened", true)
        compare(menu.book.id, "work")
        const change = menu.itemAt(0)
        const reset = menu.itemAt(1)
        verify(!reset.enabled)
        mouseClick(change)

        const picker = windowObject("coverPicker")
        tryCompare(picker, "opened", true)
        compare(picker.book.id, "work")
        const choice = findVisibleItem(picker.contentItem, item => item.Accessible.name === win.motifNames[9])
        verify(choice)
        choice.forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_Return)
        tryCompare(picker, "visible", false)
        const header = findChild(win.contentItem, "sidebarJacket")
        tryCompare(header, "motif", 9)

        // Closing the picker queues focus restoration to the sidebar.
        const sidebar = findChild(win.contentItem, "sidebarList")
        tryCompare(sidebar, "activeFocus", true)
        gear.forceActiveFocus(Qt.TabFocusReason)
        compare(win.activeFocusItem, gear)
        keyClick(Qt.Key_Space)
        tryCompare(menu, "opened", true)
        verify(reset.enabled)
        mouseClick(reset)
        tryCompare(menu, "visible", false)
        tryCompare(header, "motif", 0)
    }
    // The picker previews the notebook with the focused cover, names each motif, and offers
    // Reset cover while the notebook has a chosen cover.
    function test_pickerPreviewNamesAndReset() {
        openFixtureLibrary()
        cardAction("🦐 Work", "changeCover")
        let picker = windowObject("coverPicker")
        tryCompare(picker, "opened", true)
        const name = findChild(picker.contentItem, "coverPreviewName")
        const preview = findChild(picker.contentItem, "coverPreview")
        tryCompare(name, "text", win.motifNames[0])
        const reset = findChild(picker.footer, "pickerResetCover")
        verify(!reset.visible, "No Reset cover without a chosen cover")
        const choice = findVisibleItem(picker.contentItem, item => item.Accessible.name === win.motifNames[9])
        verify(choice)
        choice.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(name, "text", win.motifNames[9])
        verify(Qt.colorEqual(preview.color, choice.artwork.paper), "The preview shows the focused cover")
        keyClick(Qt.Key_Return)
        tryCompare(picker, "visible", false)
        compare(cardArtwork("🦐 Work"), expected(NotebookArtwork.forMotif(9)))

        cardAction("🦐 Work", "changeCover")
        tryCompare(picker, "opened", true)
        verify(reset.visible, "Reset cover shows for a chosen cover")
        mouseClick(reset)
        tryCompare(picker, "visible", false)
        compare(cardArtwork("🦐 Work"), expected(NotebookArtwork.forMotif(0)))
    }

    // A card shows its actions button on hover and focus, so its menu needs no right click, and a
    // medium card wraps its title to two lines.
    function test_cardActionsButtonAndTitleLines() {
        openFixtureLibrary()
        const target = card("🦐 Work")
        const actions = findChild(target, "coverActions")
        verify(actions)
        verify(!actions.visible, "Hidden at rest")
        wait(0)
        target.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(actions, "visible", true)
        verify(waitForPolish(win))
        verify(actions.width > 0 && actions.height > 0, "The button has a size")
        mouseClick(actions)
        const menu = windowObject("coverMenu")
        tryCompare(menu, "opened", true)
        compare(menu.book.id, "work")
        menu.close()
        tryCompare(menu, "visible", false)
        compare(findChild(target, "coverTitle").maximumLineCount, 2, "A medium card wraps its title to two lines")
    }
}
