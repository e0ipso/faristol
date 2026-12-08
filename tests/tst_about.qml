import QtQuick
import QtQuick.Controls as C
import QtTest
import "../src" as Faristol

// The About Faristol page, opened from Configure Faristol.
TestCase {
    id: test
    name: "AboutFaristol"
    when: windowShown

    // connectedtest.cpp exposes the harness objects as context properties.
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
    }

    function openWindow() {
        win = faristol.createObject(test, {})
        verify(win)
        verify(waitForPolish(win))
    }

    // Shortcuts and dialogs are window content, outside the content item's children.
    function windowObject(name) {
        for (let i = 0; i < win.contentData.length; ++i) {
            if (win.contentData[i].objectName === name)
                return win.contentData[i]
        }
        return null
    }

    function control(parent, name) {
        const item = findChild(parent, name)
        verify(item, name)
        return item
    }

    function pressButton(button) {
        verify(button.enabled)
        button.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(button, "activeFocus", true)
        keyClick(Qt.Key_Space)
    }

    // Opens Configure Faristol, then About Faristol from the About button in Configure's last card.
    function openAbout() {
        openWindow()
        keyClick(Qt.Key_Comma, Qt.ControlModifier | Qt.ShiftModifier)
        const configure = windowObject("configureDialog")
        tryCompare(configure, "opened", true)
        const button = control(configure.contentItem, "aboutButton")
        compare(button.text, "About Faristol")
        pressButton(button)
        const about = windowObject("aboutDialog")
        tryCompare(about, "opened", true)
        return {configure, about, button}
    }

    // The child of the page's form layout that holds `item`.
    function formChildOf(item, page) {
        let child = item
        while (child && child.parent && child.parent.parent !== page)
            child = child.parent
        return child?.parent ? child : null
    }

    function test_aboutOpensFromConfigure() {
        const {configure, about, button} = openAbout()

        // The About button is in Configure's last visible card.
        const card = formChildOf(button, configure.contentItem)
        verify(card)
        const shown = card.parent.children.filter(child => child.visible)
        compare(shown[shown.length - 1], card)

        verify(about.visible)
        const version = control(about.contentItem, "aboutVersion")
        verify(Qt.application.version !== "")
        compare(version.text, Qt.application.version)

        const libraries = control(about.contentItem, "aboutLibraries")
        const names = ["Qt", "Kirigami", "KSyntaxHighlighting", "Kirigami Addons", "OpenSSL", "Pandoc"]
        compare(libraries.count, names.length)
        for (let i = 0; i < names.length; ++i)
            compare(libraries.itemAt(i).text, names[i])
    }

    function test_licenseText() {
        const {configure, about} = openAbout()
        const licenseButton = control(about.contentItem, "aboutLicenseButton")
        pressButton(licenseButton)
        const licenseDialog = control(about.contentItem, "aboutLicenseDialog")
        tryCompare(licenseDialog, "opened", true)
        verify(licenseDialog.visible)
        const text = control(licenseDialog, "aboutLicenseText").text
        verify(text.includes("GNU GENERAL PUBLIC LICENSE"))
        verify(text.includes("Version 3"))

        // Esc closes only the license dialog.
        keyClick(Qt.Key_Escape)
        tryCompare(licenseDialog, "visible", false)
        verify(about.visible)
        verify(configure.visible)
        tryCompare(licenseButton, "activeFocus", true)
    }

    function test_escReturnsFocus() {
        const {configure, about, button} = openAbout()
        keyClick(Qt.Key_Escape)
        tryCompare(about, "visible", false)
        verify(configure.visible)
        tryCompare(button, "activeFocus", true)
    }

    function test_closeReturnsFocus() {
        const {configure, about, button} = openAbout()
        const close = about.standardButton(C.Dialog.Close)
        verify(close)
        mouseClick(close)
        tryCompare(about, "visible", false)
        verify(configure.visible)
        tryCompare(button, "activeFocus", true)
    }
}
