import QtTest
import "../src/Sample.js" as Sample

// The sample library links image, video and document resources, and the loopback
// fixture serves their metadata and bytes like the Joplin Data API (JOPL-0126).
TestCase {
    id: test
    name: "FixtureAttachments"

    // connectedtest.cpp exposes the harness objects as context properties.
    // Holding them here lets the tests reach them through the TestCase.
    // qmllint disable unqualified
    readonly property var fixture: harnessFixture
    // qmllint enable unqualified

    // The first bytes of each file type that the sample notes attach.
    readonly property var signatures: ({
        "image/png": [0x89, 0x50, 0x4e, 0x47],
        "video/webm": [0x1a, 0x45, 0xdf, 0xa3],
        "application/pdf": [0x25, 0x50, 0x44, 0x46],
        "application/vnd.oasis.opendocument.text": [0x50, 0x4b, 0x03, 0x04]
    })

    function init() {
        fixture.reset({id: "11111111111111111111111111111111", parent_id: "22222222222222222222222222222222",
                       title: "Known title", body: "", updated_time: 1711972800000}, {}, [], false)
    }

    function get(path, binary = false) {
        const request = new XMLHttpRequest()
        let done = false
        request.onreadystatechange = () => {
            if (request.readyState === XMLHttpRequest.DONE)
                done = true
        }
        request.open("GET", "http://127.0.0.1:" + fixture.port + path)
        if (binary)
            request.responseType = "arraybuffer"
        request.send()
        tryVerify(() => done, 5000, "No reply for " + path)
        return request
    }

    function linkedIds(note) {
        const pattern = /\]\(:\/([0-9a-f]{32})\)/g
        const ids = []
        for (let match = pattern.exec(note.body); match; match = pattern.exec(note.body))
            ids.push(match[1])
        return ids
    }

    function mimeOf(id) {
        return fixture.attachmentResources().find(resource => resource.id === id)?.mime ?? ""
    }

    function test_sampleNotesLinkEachKind() {
        const notes = Sample.notes()
        const image = notes.find(note => note.body.includes("![") && linkedIds(note).some(id => mimeOf(id).startsWith("image/")))
        verify(image, "An image note embeds an image resource")
        const video = notes.find(note => linkedIds(note).some(id => mimeOf(id).startsWith("video/")))
        verify(video, "A video note links a video resource")
        const documents = notes.find(note => linkedIds(note).some(id => mimeOf(id) === "application/pdf")
                                     && linkedIds(note).some(id => mimeOf(id).includes("opendocument")))
        verify(documents, "A document note attaches a PDF and an office document")
    }

    function test_everyLinkedResourceIsServed() {
        const linked = new Set([].concat(...Sample.notes().map(linkedIds)))
        compare(Array.from(linked).sort(), Object.values(Sample.attachments).sort())
        compare(fixture.attachmentResources().map(resource => resource.id).sort(), Array.from(linked).sort())
    }

    function test_metadataAndFile_data() {
        return fixture.attachmentResources().map(resource => ({tag: resource.filename, resource: resource}))
    }

    function test_metadataAndFile(data) {
        const id = data.resource.id
        const metadata = get("/resources/" + id + "?token=fixture")
        compare(metadata.status, 200)
        const served = JSON.parse(metadata.responseText)
        for (const field of ["id", "title", "mime", "filename", "file_extension", "size"])
            compare(served[field], data.resource[field], field)
        verify(served.size > 0 && served.size < 16384, "The attachment stays small")

        const selected = JSON.parse(get("/resources/" + id + "?token=fixture&fields=id,mime").responseText)
        compare(Object.keys(selected).sort(), ["id", "mime"])

        const file = get("/resources/" + id + "/file?token=fixture", true)
        compare(file.status, 200)
        compare(file.getResponseHeader("Content-Type"), served.mime)
        const bytes = new Uint8Array(file.response)
        compare(bytes.length, served.size)
        compare(Array.from(bytes.slice(0, 4)), signatures[served.mime], "File signature")
    }

    function test_resourceRoutesCheckTokenAndId() {
        compare(get("/resources/" + Sample.attachments.image + "?token=wrong").status, 403)
        compare(get("/resources/" + Sample.attachments.image + "/file").status, 403)
        compare(get("/resources/ffffffffffffffffffffffffffffffff?token=fixture").status, 404)
        compare(get("/resources/ffffffffffffffffffffffffffffffff/file?token=fixture").status, 404)
        compare(fixture.unexpectedConnections, 0)
    }

    // JOPL-0163: the fixture answers a missing resource at once on every request, also after
    // it has served a file in the same session.
    function test_missingResourceAnswersAtOnce() {
        compare(get("/resources/" + Sample.attachments.image + "/file?token=fixture", true).status, 200)
        for (let round = 0; round < 3; ++round) {
            for (const path of ["/resources/ffffffffffffffffffffffffffffffff", "/resources/ffffffffffffffffffffffffffffffff/file"]) {
                const started = Date.now()
                compare(get(path + "?token=fixture").status, 404, path)
                const elapsed = Date.now() - started
                verify(elapsed < 1000, path + " answered after " + elapsed + " ms in round " + round)
            }
        }
    }
}
