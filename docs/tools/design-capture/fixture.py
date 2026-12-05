"""Read-only loopback fixtures for the design captures.

Usage:
  fixture.py search   serve the search mockup's notebook tree (the default)
  fixture.py library  serve the notebooks and notes of src/Sample.js
  fixture.py covers   print the src/Sample.js covers as Faristol's NotebookCovers settings

A server prints its random loopback port on the first line of stdout.
"""

import json
import re
import sys
import unicodedata
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

TOKEN = "faristol-capture"
ROOT = Path(__file__).resolve().parents[3]
ATTACHMENTS = ROOT / "tests" / "data" / "attachments"
SAMPLE = ROOT / "src" / "Sample.js"
UPDATED = 1716897780000
DAY = 86400000

# The same resources and IDs that src/Sample.js links (JOPL-0126).
RESOURCES = {
    item["id"]: dict(
        item, size=(ATTACHMENTS / item["filename"]).stat().st_size,
        created_time=UPDATED, updated_time=UPDATED,
        encryption_applied=0, encryption_blob_encrypted=0,
    )
    for item in json.loads((ATTACHMENTS / "attachments.json").read_text(encoding="utf-8"))
}
IMAGE, VIDEO, PDF, DOCUMENT = (
    next(key for key, item in RESOURCES.items() if item["mime"] == mime)
    for mime in ("image/png", "video/webm", "application/pdf", "application/vnd.oasis.opendocument.text")
)

SEARCH_FOLDERS = [
    dict(id="work", parent_id="", title="Work", icon={"emoji": "🦐"}),
    dict(id="bravo", parent_id="work", title="Bravo"),
    dict(id="proc", parent_id="bravo", title="Procedures"),
    dict(id="foss", parent_id="", title="FOSS Dev"),
    dict(id="foss-proc", parent_id="foss", title="Procedures"),
    dict(id="release-gates", parent_id="foss", title="Release gates"),
]

SEARCH_ROWS = [
    ("gate", "proc", "Gate a video", Path(__file__).with_name("gate-a-video.md").read_text(encoding="utf-8").rstrip()),
    ("release", "foss-proc", "Gate a release", "Hold the release until the integration tests pass and a maintainer signs off.\n\nRecord the decision in the release notes."),
    ("checklist", "proc", "Publishing checklist", "Confirm the video gate is active before scheduling the premiere.\n\nCheck playback with a subscriber account."),
    ("smoke", "release-gates", "Smoke tests", "Check the packaged application before publishing a release."),
    ("whiteboard", "work", "Whiteboard photo", f"![Desk layout sketch](:/{IMAGE})\n\nThe sketch from the planning session."),
    ("tour", "work", "Desktop tour recording", f"Watch [desktop-tour.webm](:/{VIDEO}) before changing the panel layout."),
    ("warranty", "work", "Warranty papers", f"Keep these together:\n\n- [warranty.pdf](:/{PDF})\n- [inventory.odt](:/{DOCUMENT})"),
]


def notes(rows):
    """Joplin note rows, dated one day apart as Sample.notes() dates them."""
    return {
        note_id: dict(
            id=note_id, parent_id=parent, title=title, body=body,
            updated_time=UPDATED - i * DAY, markup_language=1,
            encryption_applied=0, is_locked=0, is_todo=0, deleted_time=0, share_id="",
        )
        for i, (note_id, parent, title, body) in enumerate(rows)
    }


def sample_library():
    """Read the books and note entries of src/Sample.js, one object or array per line.

    The tests inject the same rows into Faristol, so the captures and the tests share one source.
    """
    text = SAMPLE.read_text(encoding="utf-8")
    ids = dict(re.findall(r'^\s*(\w+): "([0-9a-f]{32})"', text, re.M))
    books = [
        json.loads(re.sub(r"(?<=[{,])(\w+):", r'"\1":', line))
        for line in re.findall(r"^\s*(\{id:.*\}),?$", text, re.M)
    ]
    rows = [
        json.loads(re.sub(r'"\+attachments\.(\w+)\+"', lambda m: ids[m.group(1)], line))
        for line in re.findall(r'^\s*(\["\w+","\w+",.*\]),?$', text, re.M)
    ]
    known = {book["id"] for book in books}
    if not books or not rows or any(len(row) != 4 or row[1] not in known for row in rows):
        sys.exit(f"Could not read the sample library from {SAMPLE}.")
    return books, rows


def library_folders(books):
    # Joplin stores a folder icon as a JSON string, and an empty string when there is none.
    return [
        dict(id=book["id"], parent_id=book.get("parent_id", ""), title=book["title"],
             icon=json.dumps({"emoji": book["emoji"]}, ensure_ascii=False) if "emoji" in book else "")
        for book in books
    ]


def covers(books):
    """The fixture covers as the per-notebook cover overrides that Faristol stores (JOPL-0069)."""
    lines = [f"{book['id']}={book['cover']}" for book in books if "cover" in book]
    return "\n".join(["[NotebookCovers]", *lines]) + "\n"


def fold(text):
    """Lowercase text without accents, as Joplin's search compares it."""
    return "".join(c for c in unicodedata.normalize("NFD", text.casefold()) if not unicodedata.combining(c))


def search(notes_by_id, query):
    """GET /search for notes: a phrase in quotes, or one word with a trailing * as a prefix (JOPL-0213).

    The notes whose title or body holds the text, in pages of `limit` rows. Tag queries match nothing:
    the fixture notes have no tags.
    """
    text = query.get("query", [""])[0].strip()
    if query.get("type", ["note"])[0] != "note" or not text or text.startswith("tag:"):
        return dict(items=[], has_more=False)
    needle = fold(text.strip('"').rstrip("*"))
    rows = [note for note in notes_by_id.values() if needle in fold(note["title"]) or needle in fold(note["body"])]
    limit = min(max(int(query.get("limit", ["100"])[0]), 1), 100)
    page = max(int(query.get("page", ["1"])[0]), 1)
    names = [name for name in query.get("fields", [""])[0].split(",") if name]
    items = [{name: note.get(name) for name in names} if names else note for note in rows[(page - 1) * limit:page * limit]]
    return dict(items=items, has_more=page * limit < len(rows))


class CaptureFixture(BaseHTTPRequestHandler):
    def do_GET(self):
        parts = urlsplit(self.path)
        if parts.path == "/ping":
            self.send_response(200)
            self.end_headers()
            self.wfile.write(b"JoplinClipperServer")
            return
        if parse_qs(parts.query).get("token") != [TOKEN]:
            self.send_error(403)
            return
        folders, notes_by_id = self.server.folders, self.server.notes
        if parts.path == "/folders":
            data = dict(items=folders, has_more=False)
        elif parts.path == "/notes":
            data = dict(items=list(notes_by_id.values()), has_more=False)
        elif parts.path.startswith("/notes/") and parts.path[7:] in notes_by_id:
            data = notes_by_id[parts.path[7:]]
        elif parts.path == "/search":
            data = search(notes_by_id, parse_qs(parts.query))
        elif parts.path.startswith("/resources/"):
            self.send_resource(parts.path[11:].split("/"), parse_qs(parts.query).get("fields", [""])[0])
            return
        else:
            self.send_error(404)
            return
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.end_headers()
        self.wfile.write(json.dumps(data).encode("utf-8"))

    def send_resource(self, parts, fields):
        """Serve resource metadata, or the file bytes for /resources/<id>/file."""
        resource = RESOURCES.get(parts[0])
        if resource is None or parts[1:] not in ([], ["file"]):
            self.send_error(404)
            return
        if parts[1:] == ["file"]:
            data, kind = (ATTACHMENTS / resource["filename"]).read_bytes(), resource["mime"]
        else:
            names = [name for name in fields.split(",") if name] or list(resource)
            data, kind = json.dumps({name: resource.get(name) for name in names}).encode("utf-8"), "application/json"
        self.send_response(200)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, fmt, *args):
        # Log the endpoint without its credentials.
        print(self.command, urlsplit(self.path).path, file=sys.stderr, flush=True)


def serve(folders, notes_by_id):
    with ThreadingHTTPServer(("127.0.0.1", 0), CaptureFixture) as server:
        server.folders, server.notes = folders, notes_by_id
        print(server.server_port, flush=True)
        server.serve_forever()


def main(argv):
    mode = argv[1] if len(argv) > 1 else "search"
    if len(argv) > 2 or mode not in ("search", "library", "covers"):
        sys.exit(__doc__)
    if mode == "search":
        serve(SEARCH_FOLDERS, notes(SEARCH_ROWS))
        return
    books, rows = sample_library()
    if mode == "covers":
        sys.stdout.write(covers(books))
    else:
        serve(library_folders(books), notes(rows))


if __name__ == "__main__":
    main(sys.argv)
