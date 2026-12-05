import QtQuick
import QtTest

// Sync folder validation (JOPL-0100). Every folder is a disposable folder that the harness
// creates in a temporary directory, never a Joplin profile.
TestCase {
    id: test
    name: "SyncTarget"

    // connectedtest.cpp exposes the harness objects as context properties.
    // qmllint disable unqualified
    readonly property var lib: library
    readonly property var fixture: harnessFixture
    // qmllint enable unqualified

    // Text that must never reach a message: file contents stay out of what Faristol shows.
    readonly property string secret: "SECRET-MARKER-7c1d"
    readonly property string unknownNotebook: "22222222222222222222222222222222"

    SignalSpy { id: failures; target: test.lib; signalName: "failed" }

    function init() {
        failures.clear()
    }

    // A version 3 info.json as Joplin Desktop writes it, with these fields replaced.
    function info(fields) {
        return JSON.stringify(Object.assign({
            version: 3,
            e2ee: {value: false, updatedTime: 0},
            activeMasterKeyId: {value: "", updatedTime: 0},
            masterKeys: [{id: "k", content: secret}],
            appMinVersion: "3.7.0"
        }, fields))
    }

    function open(infoJson, versionText) {
        const path = fixture.makeSyncFolder(infoJson, versionText ?? "")
        return {path: path, problem: lib.openSyncFolder(path)}
    }

    function verifyNoContents(problem) {
        verify(problem.indexOf(secret) < 0, problem)
        verify(problem.indexOf("99.1.0") < 0, problem)
        verify(problem.indexOf("{") < 0, problem)
    }

    function save() {
        lib.saveNote(unknownNotebook, {}, {title: "Title", body: "Body"})
    }

    function test_openSyncFolder_data() {
        return [
            {tag: "version 3", info: info({}), readOnly: false},
            {tag: "version 3 without appMinVersion", info: JSON.stringify({version: 3}), readOnly: false},
            {tag: "appMinVersion equal to the validated Joplin", info: info({appMinVersion: "3.7.24"}), readOnly: false},
            {tag: "end-to-end encryption", info: info({e2ee: {value: true, updatedTime: 1}}), readOnly: true},
            {tag: "older version 2", info: info({version: 2}), problem: "older Joplin sync format"},
            {tag: "newer version 4", info: info({version: 4}), problem: "newer Joplin sync format"},
            {tag: "no sync data", info: "", problem: "has no Joplin sync data"},
            {tag: "version.txt only", info: "", versionText: "1", problem: "older Joplin sync format"},
            {tag: "newer version.txt only", info: "", versionText: "4", problem: "newer Joplin sync format"},
            {tag: "malformed info.json", info: "{" + secret, problem: "is not valid Joplin sync data"},
            {tag: "missing version", info: JSON.stringify({e2ee: {value: false}}), problem: "is not valid Joplin sync data"},
            {tag: "fractional version", info: info({version: 3.5}), problem: "is not valid Joplin sync data"},
            {tag: "string version", info: info({version: "3"}), problem: "is not valid Joplin sync data"},
            {tag: "e2ee is not an object", info: info({e2ee: "yes"}), problem: "is not valid Joplin sync data"},
            {tag: "e2ee value is not a boolean", info: info({e2ee: {value: "yes"}}), problem: "is not valid Joplin sync data"},
            {tag: "appMinVersion is not a string", info: info({appMinVersion: 7}), problem: "is not valid Joplin sync data"},
            {tag: "appMinVersion newer than the validated Joplin", info: info({appMinVersion: "99.1.0"}),
             problem: "needs a Joplin version newer than 3.7.24", hidesPath: false}
        ]
    }

    function test_openSyncFolder(data) {
        const target = open(data.info, data.versionText)
        if (data.problem === undefined) {
            compare(target.problem, "")
            compare(lib.syncFolderReadOnly, data.readOnly)
            return
        }
        verify(target.problem.indexOf(data.problem) >= 0, target.problem)
        verify(target.problem.indexOf(target.path) >= 0, "The message names the folder: " + target.problem)
        verifyNoContents(target.problem)
        compare(lib.syncFolderReadOnly, false, "A refused folder is not the open folder")
    }

    function test_encryptedFolderRefusesSaves() {
        const target = open(info({e2ee: {value: true, updatedTime: 1}}))
        compare(target.problem, "")
        verify(lib.syncFolderReadOnly)
        save()
        compare(failures.count, 1)
        const message = failures.signalArguments[0][0]
        verify(message.indexOf("end-to-end encryption") >= 0, message)
        verify(message.indexOf(target.path) >= 0, message)
        verifyNoContents(message)
    }

    function test_saveChecksTheFolderAgain() {
        const target = open(info({}))
        compare(target.problem, "")
        save()
        compare(failures.count, 1)
        // The folder passes; its library is read only after control returns to the event loop, so no library is open yet.
        verify(failures.signalArguments[0][0].indexOf("No library is open") >= 0, failures.signalArguments[0][0])

        // Joplin syncs a newer format into the open folder: the next save checks it again and stops.
        fixture.writeSyncFile(target.path, "info.json", info({version: 4}))
        save()
        compare(failures.count, 2)
        verify(failures.signalArguments[1][0].indexOf("newer Joplin sync format") >= 0, failures.signalArguments[1][0])

        fixture.writeSyncFile(target.path, "info.json", info({appMinVersion: "99.1.0"}))
        save()
        compare(failures.count, 3)
        verify(failures.signalArguments[2][0].indexOf("3.7.24") >= 0, failures.signalArguments[2][0])
        verifyNoContents(failures.signalArguments[2][0])

        // Encryption turned on after the folder opened also stops the save.
        fixture.writeSyncFile(target.path, "info.json", info({e2ee: {value: true, updatedTime: 2}}))
        save()
        compare(failures.count, 4)
        verify(failures.signalArguments[3][0].indexOf("end-to-end encryption") >= 0, failures.signalArguments[3][0])
    }
}
